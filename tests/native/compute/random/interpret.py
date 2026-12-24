"""Computes what a program of generate.py writes to its buffer by reading the WGSL specification literally, without a
compiler, and prints the line compute/run.c prints.
  interpret.py CASE.wgsl...
Only integers and bools are covered, whose results the specification defines to the bit."""
import os, re, struct, sys

MASK = 0xffffffff
WORDS = 1024
sys.setrecursionlimit(10000)


def signed(x): return x - (1 << 32) if x & 0x80000000 else x


def float_bits(x): return struct.unpack('<I', struct.pack('<f', x))[0]


def input_words():
    """The buffer fill_input of run.c makes; the edge values are read from there."""
    source = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'run.c')).read()
    edges = re.sub(r'/\*.*?\*/', '', source.split('int_edges[32] = {')[1].split('};')[0])
    words = [int(x, 16) for x in re.findall(r'0x[0-9a-f]+', edges)]
    words += [float_bits(x) for x in (0.0, -0.0, 1, -1, 2, -2, .5, -.5, .25, -.25, 1.5, -1.5, 3, -3, 4, 8, 16, .125, 12.5,
              -3.75, 100, -100, 1000, 65536, 2147483648, -2147483648, 4294967296, 1e20, -1e20)]
    words += [0x7f800000, 0xff800000, 0x7fc00000, *range(64)]
    words += [float_bits((i - 32) * .25) for i in range(64)]
    state = 0x9e3779b9
    for _ in range(64):
        state = (state ^ state << 13) & MASK
        state ^= state >> 17
        state = (state ^ state << 5) & MASK
        words.append(state)
    return words


INPUT = input_words()

# Parser ---------------------------------------------------------------------------------------------------------------

TOKEN = re.compile(r'\s+|//[^\n]*|([A-Za-z_]\w*|0x[0-9a-fA-F]+[iu]?|\d+[iu]?|->|<<|>>|<=|>=|==|!=|&&|\|\||\+\+|--|[-+*/%&|^]=|.)')
LEVELS = [['||'], ['&&'], ['|'], ['^'], ['&'], ['==', '!=', '<', '>', '<=', '>='], ['<<', '>>'], ['+', '-'], ['*', '/', '%']]


# A value is (kind, components, is_scalar); the kind is i, u, b, or a for an integer literal without a type.
def value(kind, components, scalar):
    if kind == 'u': components = [x & MASK for x in components]
    elif kind == 'i': components = [signed(x & MASK) for x in components]
    return (kind, tuple(components), scalar)


class Parser:
    def __init__(self, source):
        source = re.sub(r'(vec[234]<\w+)>>', r'\1> >', source)
        self.tokens = [m.group(1) for m in TOKEN.finditer(source) if m.group(1)]
        self.at = 0
        self.functions = {}
        while self.at < len(self.tokens): self.declaration()

    def peek(self): return self.tokens[self.at]

    def next(self):
        self.at += 1
        return self.tokens[self.at - 1]

    def expect(self, token):
        got = self.next()
        if got != token: raise SyntaxError(f'{got} where {token} belongs')

    def accept(self, token):
        if self.peek() != token: return False
        self.at += 1
        return True

    def skip_past(self, token):
        while self.next() != token: pass

    def declaration(self):
        while self.accept('@'):
            self.next()
            if self.accept('('): self.skip_past(')')
        if self.accept('var'): return self.skip_past(';')
        self.expect('fn')
        name, parameters = self.next(), []
        self.expect('(')
        while not self.accept(')'):
            parameters.append(self.next())
            self.expect(':')
            depth = 0
            while depth > 0 or self.peek() not in (',', ')'):
                token = self.next()
                depth += (token == '<') - (token == '>')
            self.accept(',')
        if self.accept('->'): self.type()
        self.functions[name] = (parameters, self.block())

    def type(self):
        """(kind, None) for a scalar, (kind, size) for a vector."""
        name = self.next()
        if name[:3] != 'vec': return (name[0], None)
        self.expect('<')
        kind = self.next()[0]
        self.expect('>')
        return (kind, int(name[3]))

    def block(self):
        self.expect('{')
        statements = []
        while not self.accept('}'): statements.append(self.statement())
        return statements

    def simple(self):
        if self.peek() in ('var', 'let'):
            self.next()
            name = self.next()
            ty = self.type() if self.accept(':') else None
            return ('declare', name, ty, self.expression() if self.accept('=') else None)
        target, op = self.unary(), self.next()
        if op in ('++', '--'): return ('assign', target, op[0], ('literal', value('a', [1], True)))
        return ('assign', target, op[:-1], self.expression())

    def statement(self):
        word = self.peek()
        if word == '{': return ('block', self.block())
        if word not in ('if', 'for', 'loop', 'continuing', 'switch', 'break', 'continue', 'return'):
            s = self.simple()
            self.expect(';')
            return s
        self.next()
        if word == 'if':
            condition, accept, reject = self.expression(), self.block(), []
            if self.accept('else'): reject = self.block()
            return ('if', condition, accept, reject)
        if word == 'for':
            self.expect('(')
            init = self.simple()
            self.expect(';')
            condition = self.expression()
            self.expect(';')
            update = self.simple()
            self.expect(')')
            return ('for', init, condition, update, self.block())
        if word == 'loop':
            body = self.block()
            last = body.pop() if body and body[-1][0] == 'continuing' else ('continuing', [], None)
            return ('loop', body, last[1], last[2])
        if word == 'continuing':
            self.expect('{')
            statements, break_if = [], None
            while not self.accept('}'):
                if self.accept('break'):
                    self.expect('if')
                    break_if = self.expression()
                    self.expect(';')
                else: statements.append(self.statement())
            return ('continuing', statements, break_if)
        if word == 'switch':
            selector, cases = self.expression(), []
            self.expect('{')
            while not self.accept('}'):
                values = None
                if self.next() == 'case':
                    values = []
                    while self.peek() != ':':
                        values.append(self.expression())
                        self.accept(',')
                self.expect(':')
                cases.append((values, self.block()))
            return ('switch', selector, cases)
        result = self.expression() if word == 'return' and self.peek() != ';' else None
        self.expect(';')
        return (word, result)

    def expression(self, level=0):
        if level == len(LEVELS): return self.unary()
        left = self.expression(level + 1)
        while self.peek() in LEVELS[level]: left = ('binary', self.next(), left, self.expression(level + 1))
        return left

    def arguments(self):
        self.expect('(')
        found = []
        while not self.accept(')'):
            found.append(self.expression())
            self.accept(',')
        return found

    def unary(self):
        if self.peek() in ('-', '!', '~', '&', '*'): return ('unary', self.next(), self.unary())
        if self.accept('('):
            e = self.expression()
            self.expect(')')
        else:
            word = self.next()
            if word[0].isdigit():
                e = ('literal', value(word[-1] if word[-1] in 'iu' else 'a', [int(word.rstrip('iu'), 0)], True))
            elif word == 'bitcast':
                self.expect('<')
                kind = self.type()[0]
                self.expect('>')
                e = ('bitcast', kind, self.arguments()[0])
            elif re.fullmatch(r'vec[234]|[iu]32', word):
                self.at -= 1
                ty = self.type() if word[:3] != 'vec' or self.tokens[self.at + 1] == '<' else (None, int(self.next()[3]))
                e = ('construct', ty, self.arguments())
            elif self.peek() == '(': e = ('call', word, self.arguments())
            else: e = ('name', word)
        while True:
            if self.accept('.'): e = ('swizzle', e, ['xyzw'.index(c) for c in self.next()])
            elif self.accept('['):
                e = ('index', e, self.expression())
                self.expect(']')
            else: return e


# Operators ------------------------------------------------------------------------------------------------------------

def typed(kind, v): return value(kind, v[1], v[2]) if v[0] == 'a' and kind != 'a' else v


def each(a, b, f, kind=None):
    a, b = typed(b[0], a), typed(a[0], b)
    if a[0] != b[0]: raise TypeError(f'{a} and {b}')
    n = max(len(a[1]), len(b[1]))
    x, y = (v[1] * n if v[2] else v[1] for v in (a, b))
    if len(x) != len(y): raise TypeError(f'{a} and {b}')
    return value(kind or a[0], [f(p, q) for p, q in zip(x, y)], a[2] and b[2])


def quotient(p, q):
    if q == 0: return p
    return abs(p) // abs(q) * (1 if (p < 0) == (q < 0) else -1)


COMPARE = {'==': lambda p, q: p == q, '!=': lambda p, q: p != q, '<': lambda p, q: p < q, '>': lambda p, q: p > q,
           '<=': lambda p, q: p <= q, '>=': lambda p, q: p >= q}
ARITHMETIC = {'+': lambda p, q: p + q, '-': lambda p, q: p - q, '*': lambda p, q: p * q, '/': quotient,
              '%': lambda p, q: p - quotient(p, q) * q if q else 0,
              '&': lambda p, q: p & q, '|': lambda p, q: p | q, '^': lambda p, q: p ^ q}
SHIFT = {'<<': lambda p, q: p << (q & 31), '>>': lambda p, q: p >> (q & 31)}


def binary(op, a, b):
    if op in SHIFT: return each(a, (a[0], b[1], b[2]), SHIFT[op])
    if op in COMPARE: return each(a, b, COMPARE[op], 'b')
    return each(a, b, ARITHMETIC[op])


def trailing(p): return ((p & MASK) & -(p & MASK)).bit_length() - 1


BITS = {'abs': abs, 'sign': lambda p: (p > 0) - (p < 0), 'countOneBits': lambda p: bin(p & MASK).count('1'),
        'reverseBits': lambda p: int(f'{p & MASK:032b}'[::-1], 2), 'countLeadingZeros': lambda p: 32 - (p & MASK).bit_length(),
        'countTrailingZeros': lambda p: trailing(p) if p else 32, 'firstTrailingBit': trailing,
        'firstLeadingBit': lambda p: (p if p >= 0 else ~p).bit_length() - 1}


def builtin(name, a):
    kind, x, scalar = a[0]
    if name in BITS: return value(kind, [BITS[name](p) for p in x], scalar)
    if name in ('min', 'max'): return each(a[0], a[1], min if name == 'min' else max)
    if name == 'clamp': return each(each(a[0], a[1], max), a[2], min)
    if name in ('any', 'all'): return ('b', (any(x) if name == 'any' else all(x),), True)
    if name == 'dot': return value(kind, [sum(p * q for p, q in zip(x, a[1][1]))], True)
    if name == 'select':
        reject, accept, condition = typed(a[1][0], a[0]), typed(a[0][0], a[1]), a[2]
        if condition[2]: return accept if condition[1][0] else reject
        return (reject[0], tuple(q if c else p for p, q, c in zip(reject[1], accept[1], condition[1])), False)
    if name not in ('extractBits', 'insertBits'): raise NameError(name)
    offset = min(a[-2][1][0], 32)
    count = min(a[-1][1][0], 32 - offset)
    ones = (1 << count) - 1
    if name == 'insertBits':
        return value(kind, [p & ~(ones << offset) | (q & ones) << offset for p, q in zip(x, a[1][1])], scalar)
    fields = [(p & MASK) >> offset & ones for p in x]
    if kind == 'i' and count: fields = [p - (1 << count) if p >> count - 1 else p for p in fields]
    return value(kind, fields, scalar)


# Execution ------------------------------------------------------------------------------------------------------------

class Break(Exception): pass


class Continue(Exception): pass


class Return(Exception): pass


class Program:
    def __init__(self, source):
        self.functions = Parser(source).functions
        self.arrays = {'inp': INPUT, 'arr': [0] * 8, 'out': [0] * WORDS}
        try: self.run(self.functions['main'][1], [{}])
        except Return: pass

    def variable(self, scopes, name):
        for scope in reversed(scopes):
            if name in scope: return scope[name]
        raise NameError(name)

    def evaluate(self, e, scopes):
        what = e[0]
        if what == 'literal': return e[1]
        if what == 'name': return self.variable(scopes, e[1])[0]
        if what == 'binary':
            left = self.evaluate(e[2], scopes)
            if e[1] in ('&&', '||') and left[1][0] == (e[1] == '||'): return left
            right = self.evaluate(e[3], scopes)
            return right if e[1] in ('&&', '||') else binary(e[1], left, right)
        if what == 'unary':
            if e[1] == '&': return ('pointer', self.variable(scopes, e[2][1]))
            v = self.evaluate(e[2], scopes)
            if e[1] == '*': return v[1][0]
            return value(v[0], [-p if e[1] == '-' else not p if e[1] == '!' else ~p for p in v[1]], v[2])
        if what == 'swizzle':
            v = self.evaluate(e[1], scopes)
            return (v[0], tuple(v[1][c] for c in e[2]), len(e[2]) == 1)
        if what == 'index':
            array = self.arrays.get(e[1][1]) if e[1][0] == 'name' else None
            v = None if array else self.evaluate(e[1], scopes)
            i = self.evaluate(e[2], scopes)[1][0]
            return ('u', (array[i],), True) if array else (v[0], (v[1][i],), True)
        if what == 'bitcast':
            v = self.evaluate(e[2], scopes)
            return value(e[1], v[1], v[2])
        arguments = [self.evaluate(a, scopes) for a in e[2]]
        if what == 'construct':
            kind, size = e[1]
            parts = [c for a in arguments for c in a[1]]
            if size is None: return value(kind, parts, True)
            if len(parts) == 1: parts *= size
            if len(parts) != size: raise TypeError(f'{len(parts)} components for a vec{size}')
            return value(kind or arguments[0][0], parts, False)
        if e[1] not in self.functions: return builtin(e[1], arguments)
        names, body = self.functions[e[1]]
        try: self.run(body, [{n: [a] for n, a in zip(names, arguments)}])
        except Return as r: return r.args[0]

    def store(self, target, v, scopes):
        what = target[0]
        if what == 'name' or what == 'unary':
            slot = self.variable(scopes, target[1]) if what == 'name' else self.evaluate(target[2], scopes)[1]
            slot[0] = typed(slot[0][0], v)
            return
        i = target[2][0] if what == 'swizzle' else self.evaluate(target[2], scopes)[1][0]
        if target[1][1] in self.arrays:
            self.arrays[target[1][1]][i] = typed('u', v)[1][0]
            return
        old = self.evaluate(target[1], scopes)
        parts = list(old[1])
        parts[i] = typed(old[0], v)[1][0]
        self.store(target[1], (old[0], tuple(parts), False), scopes)

    def run(self, statements, scopes):
        scopes = scopes + [{}]
        for s in statements: self.step(s, scopes)

    def step(self, s, scopes):
        what = s[0]
        holds = lambda e, inside: self.evaluate(e, inside)[1][0]
        if what == 'declare':
            zero = value(s[2][0], [0] * (s[2][1] or 1), s[2][1] is None) if s[2] else None
            v = self.evaluate(s[3], scopes) if s[3] else zero
            scopes[-1][s[1]] = [typed(zero[0] if zero else 'i', v)]
        elif what == 'assign':
            target = s[1]
            # The place is found, and its old value read, before the right side runs.
            if target[0] == 'index': target = ('index', target[1], ('literal', self.evaluate(target[2], scopes)))
            old = self.evaluate(target, scopes) if s[2] else None
            v = self.evaluate(s[3], scopes)
            self.store(target, binary(s[2], old, v) if s[2] else v, scopes)
        elif what == 'block': self.run(s[1], scopes)
        elif what == 'if': self.run(s[2] if holds(s[1], scopes) else s[3], scopes)
        elif what == 'switch':
            selector = self.evaluate(s[1], scopes)[1][0]
            for values, body in s[2]:
                if values is None or selector in [self.evaluate(e, scopes)[1][0] for e in values]:
                    try: self.run(body, scopes)
                    except Break: pass
                    break
        elif what == 'for':
            inside = scopes + [{}]
            self.step(s[1], inside)
            while holds(s[2], inside):
                try: self.run(s[4], inside)
                except Break: break
                except Continue: pass
                self.step(s[3], inside)
        elif what == 'loop':
            while True:
                inside = scopes + [{}]
                try:
                    for inner in s[1]: self.step(inner, inside)
                except Break: break
                except Continue: pass
                for inner in s[2]: self.step(inner, inside)
                if s[3] and holds(s[3], inside): break
        elif what == 'break': raise Break
        elif what == 'continue': raise Continue
        else: raise Return(self.evaluate(s[1], scopes) if s[1] else None)


def main():
    for path in sys.argv[1:]:
        words = Program(open(path).read()).arrays['out']
        digest = 14695981039346656037
        for word in words:
            for shift in range(0, 32, 8): digest = (digest ^ word >> shift & 255) * 1099511628211 & 0xffffffffffffffff
        name = os.path.basename(path).removesuffix('.wgsl')
        print(f'{name} ok hash={digest:016x} nz={sum(w != 0 for w in words)}',
              *(f'{i}={w:08x}' for i, w in enumerate(words) if w))


if __name__ == '__main__': main()
