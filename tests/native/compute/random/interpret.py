"""Computes what a program of generate.py writes to its buffer by reading the WGSL specification literally, without a
compiler, and prints the line compute/run.c prints.
  interpret.py CASE.wgsl...
Only integers and bools are covered, whose results the specification defines to the bit, and floats that need no rounding.
Integers of 64 and 16 bits aren't in the specification: they follow what it says about those of 32."""
import math, os, re, struct, sys

INTEGERS = ('i32', 'u32', 'i64', 'u64', 'i16', 'u16')
FLOATS = {'f16': '<e', 'f32': '<f'}
MASK = 0xffffffff
WORDS = 1024
sys.setrecursionlimit(10000)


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

TOKEN = re.compile(r'\s+|//[^\n]*|([A-Za-z_]\w*|0x[0-9a-fA-F]+(?:l?[iu])?|\d+(?:\.\d+)?(?:l?[iu]|[hf])?|->|<<|>>|<=|>=|==|!=|&&|\|\||\+\+|--|[-+*/%&|^]=|.)')
LEVELS = [['||'], ['&&'], ['|'], ['^'], ['&'], ['==', '!=', '<', '>', '<=', '>='], ['<<', '>>'], ['+', '-'], ['*', '/', '%']]


# A value is (kind, components, is_scalar); the kind is a scalar type, or `abstract` for an integer literal without one.
def value(kind, components, scalar): return (kind, tuple(wrap(kind, x) for x in components), scalar)


def bits(kind): return int(kind[1:])


def wrap(kind, x):
    if kind in FLOATS:
        if struct.unpack(FLOATS[kind], struct.pack(FLOATS[kind], x))[0] != x: raise ValueError(f'{x} is no {kind}')
        return float(x)
    if kind not in INTEGERS: return x
    x &= (1 << bits(kind)) - 1
    return x - (1 << bits(kind)) if kind[0] == 'i' and x >> bits(kind) - 1 else x


def pattern(kind, x):
    """The bits of a number, and `number` what they are."""
    return int.from_bytes(struct.pack(FLOATS[kind], x), 'little') if kind in FLOATS else x & (1 << bits(kind)) - 1


def number(kind, x): return struct.unpack(FLOATS[kind], x.to_bytes(bits(kind) // 8, 'little'))[0] if kind in FLOATS else x


def convert(kind, source, x):
    """What `kind(x)` gives; a float outside of an integer type becomes its closest value that is such a float too."""
    if kind == 'bool': return x != 0
    if source not in FLOATS or kind in FLOATS: return wrap(kind, x)
    lowest, highest = (-1 << bits(kind) - 1, (1 << bits(kind) - 1) - 1) if kind[0] == 'i' else (0, (1 << bits(kind)) - 1)
    digits = {'f16': 11, 'f32': 24}[source]
    spare = max(highest.bit_length() - digits, 0)
    return int(min(max(x, lowest), highest >> spare << spare))


class Parser:
    def __init__(self, source):
        source = re.sub(r'(vec[234]<\w+)>>', r'\1> >', source)
        self.tokens = [m.group(1) for m in TOKEN.finditer(source) if m.group(1)]
        self.at = 0
        self.functions, self.constants = {}, []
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
        if self.accept('enable'): return self.skip_past(';')
        if self.accept('var'): return self.skip_past(';')
        if self.peek() == 'const':
            self.constants.append(self.simple())
            return self.expect(';')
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
        if name[:3] != 'vec': return (name, None)
        self.expect('<')
        kind = self.next()
        self.expect('>')
        return (kind, int(name[3]))

    def block(self):
        self.expect('{')
        statements = []
        while not self.accept('}'): statements.append(self.statement())
        return statements

    def simple(self):
        if self.peek() in ('var', 'let', 'const'):
            self.next()
            name = self.next()
            ty = self.type() if self.accept(':') else None
            return ('declare', name, ty, self.expression() if self.accept('=') else None)
        target = self.unary()
        if target[0] == 'call': return ('evaluate', target)
        op = self.next()
        if op in ('<<', '>>', '>='): op += self.next()
        if op in ('++', '--'): return ('assign', target, op[0], ('literal', value('abstract', [1], True)))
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
                e = ('literal', literal(word))
            elif word == 'bitcast':
                self.expect('<')
                kind = self.type()[0]
                self.expect('>')
                e = ('bitcast', kind, self.arguments()[0])
            elif (word in INTEGERS or word in FLOATS or word == 'bool' or re.fullmatch('vec[234]', word)) and word not in self.functions:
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


def literal(word):
    if word[-1] in 'hf' and word[:2] != '0x': return value('f16' if word[-1] == 'h' else 'f32', [float(word[:-1])], True)
    if '.' in word: return value('f32', [float(word)], True)
    number = word.rstrip('iul')
    suffix = word[len(number):]
    return value(suffix[-1] + ('64' if suffix[0] == 'l' else '32') if suffix else 'abstract', [int(number, 0)], True)


# Operators ------------------------------------------------------------------------------------------------------------

def typed(kind, v): return value(kind, v[1], v[2]) if v[0] == 'abstract' and kind != 'abstract' else v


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
SHIFT = {'<<': lambda p, q: p << q, '>>': lambda p, q: p >> q}


def binary(op, a, b):
    if op in SHIFT: return each(a, (a[0], [q % bits(a[0]) for q in b[1]], b[2]), SHIFT[op])
    if op in COMPARE: return each(a, b, COMPARE[op], 'bool')
    return each(a, b, ARITHMETIC[op])


def trailing(p): return (p & -p).bit_length() - 1


def round_to_even(p): return math.floor(p) + (p % 1 > .5 or p % 1 == .5 and math.floor(p) % 2)


SINGLE = {'abs': abs, 'sign': lambda p: (p > 0) - (p < 0), 'floor': math.floor, 'ceil': math.ceil, 'trunc': math.trunc,
          'round': round_to_even}
# With the number of bits, and the value without a sign except for the last.
BITS = {'countOneBits': lambda p, n: bin(p).count('1'), 'reverseBits': lambda p, n: int(f'{p:0{n}b}'[::-1], 2),
        'countLeadingZeros': lambda p, n: n - p.bit_length(), 'countTrailingZeros': lambda p, n: trailing(p) if p else n,
        'firstTrailingBit': lambda p, n: trailing(p)}


def builtin(name, a):
    kind, x, scalar = a[0]
    if name in SINGLE: return value(kind, [SINGLE[name](p) for p in x], scalar)
    if name in BITS: return value(kind, [BITS[name](p & (1 << bits(kind)) - 1, bits(kind)) for p in x], scalar)
    if name == 'firstLeadingBit': return value(kind, [(p if p >= 0 else ~p).bit_length() - 1 for p in x], scalar)
    if name == 'fma': return each(each(a[0], a[1], ARITHMETIC['*']), a[2], ARITHMETIC['+'])
    if name in ('min', 'max'): return each(a[0], a[1], min if name == 'min' else max)
    if name == 'clamp': return each(each(a[0], a[1], max), a[2], min)
    if name in ('any', 'all'): return ('bool', (any(x) if name == 'any' else all(x),), True)
    if name == 'dot': return value(kind, [sum(p * q for p, q in zip(x, a[1][1]))], True)
    if name == 'select':
        reject, accept, condition = typed(a[1][0], a[0]), typed(a[0][0], a[1]), a[2]
        if condition[2]: return accept if condition[1][0] else reject
        return (reject[0], tuple(q if c else p for p, q, c in zip(reject[1], accept[1], condition[1])), False)
    if name not in ('extractBits', 'insertBits'): raise NameError(name)
    size = bits(kind)
    offset = min(a[-2][1][0], size)
    count = min(a[-1][1][0], size - offset)
    ones = (1 << count) - 1
    if name == 'insertBits':
        return value(kind, [p & ~(ones << offset) | (q & ones) << offset for p, q in zip(x, a[1][1])], scalar)
    fields = [(p & (1 << size) - 1) >> offset & ones for p in x]
    if kind[0] == 'i' and count: fields = [p - (1 << count) if p >> count - 1 else p for p in fields]
    return value(kind, fields, scalar)


# Execution ------------------------------------------------------------------------------------------------------------

class Break(Exception): pass


class Continue(Exception): pass


class Return(Exception): pass


class Program:
    def __init__(self, source):
        parser = Parser(source)
        self.functions, self.constants = parser.functions, {}
        for c in parser.constants: self.step(c, [self.constants])
        self.arrays = {'inp': INPUT, 'arr': [0] * 8, 'out': [0] * WORDS}
        try: self.run(self.functions['main'][1], [{}])
        except Return: pass

    def variable(self, scopes, name):
        for scope in reversed(scopes):
            if name in scope: return scope[name]
        return self.constants[name]

    def evaluate(self, e, scopes):
        what = e[0]
        if what == 'literal': return e[1]
        if what == 'name' and e[1] in ('true', 'false'): return ('bool', (e[1] == 'true',), True)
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
            return ('u32', (array[i],), True) if array else (v[0], (v[1][i],), True)
        if what == 'bitcast':
            v = self.evaluate(e[2], scopes)
            # The first component is the lowest part.
            size, whole = bits(e[1]), sum(pattern(v[0], x) << bits(v[0]) * i for i, x in enumerate(v[1]))
            count = bits(v[0]) * len(v[1]) // size
            return value(e[1], [number(e[1], whole >> size * i & (1 << size) - 1) for i in range(count)], count == 1)
        arguments = [self.evaluate(a, scopes) for a in e[2]]
        if what == 'construct':
            kind, size = e[1]
            if kind: arguments = [(kind, [convert(kind, a[0], c) for c in a[1]]) for a in arguments]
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
            self.arrays[target[1][1]][i] = typed('u32', v)[1][0]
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
            scopes[-1][s[1]] = [typed(zero[0] if zero else 'i32', v)]
        elif what == 'assign':
            target = s[1]
            # The place is found, and its old value read, before the right side runs.
            if target[0] == 'index': target = ('index', target[1], ('literal', self.evaluate(target[2], scopes)))
            old = self.evaluate(target, scopes) if s[2] else None
            v = self.evaluate(s[3], scopes)
            self.store(target, binary(s[2], old, v) if s[2] else v, scopes)
        elif what == 'evaluate': self.evaluate(s[1], scopes)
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
