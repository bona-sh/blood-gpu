"""Writes random integer programs whose result the WGSL specification defines to the bit.
  generate.py OUT COUNT SEED [KIND]
KIND is one of
  plain   i32 and u32 (the default)
  wide    also i64, u64 and f16, whose values are integers small enough to be exact
  beyond  wide, and what naga 29 refuses or gets wrong: constant expressions of 64 bits, a bitcast between a 64-bit
          integer and two of 32 bits, and dividing 64-bit scalars
  short   beyond, and i16 and u16"""
import os, random, re, sys

INTEGERS = {'plain': ['i32', 'u32'], 'wide': ['i32', 'u32', 'i64', 'u64']}
INTEGERS |= {'beyond': INTEGERS['wide'], 'short': INTEGERS['wide'] + ['i16', 'u16']}
EXTENSIONS = {'plain': [], 'wide': ['f16'], 'beyond': ['f16'], 'short': ['f16', 'wgpu_int16']}
HALF_LIMIT = 16  # of the f16 a variable holds
HALF_EXACT = 2048  # up to here every integer is a f16
NUMBERS = [0, 1, 2, 3, 5, 7, 8, 15, 31, 32, 33, 100, 255, 65535, 0x7fffffff]
UNARY = ['countOneBits', 'reverseBits', 'firstLeadingBit', 'firstTrailingBit', 'countLeadingZeros', 'countTrailingZeros', 'abs', '~']


def scalar(t): return t if t[:3] != 'vec' else t[5:8]


def width(t): return 1 if t[:3] != 'vec' else int(t[3])


def vector(n, s): return s if n == 1 else f'vec{n}<{s}>'


def bits(s): return int(s[1:])


def twin(s): return ('u' if s[0] == 'i' else 'i') + s[1:]


def is_constant(text): return re.search(r'\b(inp|arr|id|local|[almnv]\d+)\b', text) is None


# `scope` maps a name to its type and whether it can be assigned.
class Program:
    def __init__(self, r, kind='plain'):
        self.r, self.kind, self.names, self.functions = r, kind, 0, []
        self.integers = INTEGERS[kind]
        self.scalars = self.integers + ([] if kind == 'plain' else ['f16'])
        self.types = self.scalars + [f'vec{n}<{s}>' for n in (2, 3, 4) for s in self.scalars]
        self.beyond = kind in ('beyond', 'short')

    def name(self, prefix='v'):
        self.names += 1
        return f'{prefix}{self.names}'

    def literal(self, s):
        r = self.r
        if s == 'f16': return r.choice(['{}h', '(-{}h)']).format(r.randrange(1, HALF_LIMIT + 1))
        if s not in ('i32', 'u32'):
            v = r.choice(NUMBERS) if r.random() < .5 else r.getrandbits(bits(s) - 1)
            if bits(s) == 16: return f'{s}({"-" if s == "i16" and r.random() < .5 else ""}{v & 0x7fff})'
            if s == 'u64': return f'{v if r.random() < .7 else v | 1 << 63}lu'
            return f'{v}li' if r.random() < .5 else f'(-{v}li)'
        v = r.choice(NUMBERS) if r.random() < .8 else r.getrandbits(31)
        if s == 'i32': return str(v) if r.random() < .5 else f'(-{v})' if v else '0i'
        return f'{v if r.random() < .8 else v | 0x80000000}u'

    def leaf(self, t, scope):
        r = self.r
        fit = [n for n, (ty, _) in scope.items() if ty == t]
        if fit and r.random() < .75: return r.choice(fit)
        if t not in self.scalars:
            count = width(t) if r.random() < .8 else 1
            return f'{t}({", ".join(self.leaf(scalar(t), scope) for _ in range(count))})'
        vectors = [(n, ty) for n, (ty, _) in scope.items() if ty not in self.scalars and scalar(ty) == t]
        if vectors and r.random() < .6:
            n, ty = r.choice(vectors)
            if r.random() < .6: return f'{n}.{"xyzw"[r.randrange(width(ty))]}'
            return f'{n}[{self.leaf("u32", {k: x for k, x in scope.items() if x[0] == "u32"})} & 1u]'
        if r.random() < .35: return self.input(t)
        return f'i32({self.literal(t)})' if t == 'i32' else self.literal(t)

    def input(self, s):
        word = f'inp[{self.r.randrange(256)}]'
        if s == 'u32': return word
        if s == 'i32': return f'bitcast<i32>({word})'
        if s == 'f16': return self.r.choice(['f16({} & 15u)', 'f16(bitcast<i32>({} & 31u) - 16)']).format(word)
        if s == 'u16': return f'u16({word})'
        if s == 'i16': return f'bitcast<i16>(u16({word}))'
        if self.r.random() < .3: return f'{s}({word})' if s == 'u64' else f'i64(bitcast<i32>({word}))'
        both = f'((u64({word}) << 32u) | u64(inp[{self.r.randrange(256)}]))'
        return both if s == 'u64' else f'bitcast<i64>{both}'

    # naga doesn't evaluate the bit functions of 64-bit constants, nor convert them.
    def varying(self, text, t):
        if self.kind == 'plain' or bits(scalar(t)) != 64 or not is_constant(text): return text
        return self.input(t) if width(t) == 1 else f'{t}({self.input(scalar(t))})'

    def half(self, t, scope, depth):
        """An expression of f16, and the largest magnitude it can have."""
        r, w, k = self.r, width(t), self.r.random()
        inner = lambda ty=t: self.half(ty, scope, depth - 1)
        number = lambda x: f'{x}h' if w == 1 else f'{t}({x}h)'
        found = None
        if depth > 0 and k < .3:
            (a, m), (b, n), op = inner(), inner(), r.choice('+-*')
            found = f'({a} {op} {b})', m * n if op == '*' else m + n
        elif depth > 0 and k < .38:
            (a, m), (b, n) = inner(), inner()
            found = f'{r.choice(["min", "max"])}({a}, {b})', max(m, n)
        elif depth > 0 and k < .46:
            (a, m), (b, n) = inner(), inner()
            found = f'select({a}, {b}, {self.condition(scope, depth - 1)})', max(m, n)
        elif depth > 0 and k < .54:
            a, m = inner()
            found = f'{r.choice(["-", "abs", "sign"])}({a})', m
        elif depth > 0 and k < .62:
            a, m = inner()
            found = f'{r.choice(["floor", "ceil", "trunc", "round"])}({a} * {number(0.5)})', m // 2 + 1
        elif depth > 0 and k < .74:
            s = r.choice(self.integers)
            mask = f'{s}(15)' if w == 1 else f'{vector(w, s)}(15)'
            found = f'{t}({self.varying(self.expression(vector(w, s), scope, depth - 1), vector(w, s))} & {mask})', 15
        elif depth > 0 and k < .8:
            (a, m), (b, n), (c, o) = inner(), inner(), inner()
            found = f'fma({a}, {b}, {c})', m * n + o
        elif depth > 0 and k < .9:
            v = vector(r.randrange(2, 5), 'f16')
            a, m = inner(v)
            if w == 1:
                b, n = inner(v)
                found = f'dot({a}, {b})', m * n * width(v)
            else: found = f'({a}).{"".join(r.choice("xyzw"[:width(v)]) for _ in range(w))}', m
        if found and found[1] <= HALF_EXACT: return found
        return self.leaf(t, scope), HALF_LIMIT

    def constant(self, s, depth):
        """A constant expression that breaks no rule for them, and its value."""
        r, k = self.r, self.r.random()
        lowest, highest = (0, (1 << bits(s)) - 1) if s[0] == 'u' else (-1 << bits(s) - 1, (1 << bits(s) - 1) - 1)
        suffix = {'i32': 'i', 'u32': 'u', 'i64': 'li', 'u64': 'lu'}.get(s)
        def literal():
            v = r.choice(NUMBERS) if r.random() < .6 else r.getrandbits(bits(s) - 1)
            v &= highest
            if s[0] == 'i' and r.random() < .5: v = -v
            return (f'({v}{suffix})' if v < 0 else f'{v}{suffix}') if suffix else f'{s}({v})', v
        if depth <= 0 or k < .15: return literal()
        (a, x), (b, y) = self.constant(s, depth - 1), self.constant(s, depth - 1)
        count = r.randrange(bits(s))
        ones, twos = abs(x).bit_length(), (1 << bits(s)) - 1
        choices = [(f'({a} + {b})', x + y), (f'({a} - {b})', x - y), (f'({a} * {b})', x * y), (f'({a} & {b})', x & y),
                   (f'({a} | {b})', x | y), (f'({a} ^ {b})', x ^ y), (f'min({a}, {b})', min(x, y)), (f'max({a}, {b})', max(x, y)),
                   (f'select({a}, {b}, {a} < {b})', y if x < y else x), (f'abs({a})', abs(x)), (f'~({a})', ~x if s[0] == 'i' else twos - x),
                   (f'({a} << {count}u)', x << count), (f'({a} >> {count}u)', x >> count), (f'countOneBits({a})', bin(x & twos).count('1')),
                   (f'countLeadingZeros({a})', bits(s) - (x & twos).bit_length()), (f'({a} * 3)', x * 3)]
        if y: choices += [(f'({a} / {b})', abs(x) // abs(y) * (1 if (x < 0) == (y < 0) else -1)), (f'({a} % {b})', abs(x) % abs(y) * (-1 if x < 0 else 1))]
        if s[0] == 'i': choices += [(f'-({a})', -x), (f'sign({a})', (x > 0) - (x < 0))]
        other = r.choice([o for o in self.integers if o != s])
        c, z = self.constant(other, depth - 1)
        choices += [(f'{s}({c})', z)] * 3
        fit = [(text, v) for text, v in choices if lowest <= v <= highest]
        return r.choice(fit) if fit else literal()

    def constant_line(self, scope):
        t = self.r.choice([t for t in self.types if scalar(t) != 'f16'])
        n = self.name('k')
        parts = [self.constant(scalar(t), 2)[0] for _ in range(width(t))]
        value = parts[0] if width(t) == 1 else f'{t}({", ".join(parts)})'
        scope[n] = (t, False)
        return f'const {n}{self.r.choice(["", f": {t}"])} = {value};'

    def condition(self, scope, depth):
        r, k = self.r, self.r.random()
        if k < .7 or depth <= 0:
            t = r.choice(self.scalars)
            left = self.expression(t, scope, depth - 1)
            return f'({left} {r.choice(["<", ">", "<=", ">=", "==", "!="])} {self.expression(t, scope, depth - 1)})'
        if k < .9:
            left = self.condition(scope, depth - 1)
            return f'({left} {r.choice(["&&", "||", "&", "|"])} {self.condition(scope, depth - 1)})'
        if k < .95: return f'!{self.condition(scope, depth - 1)}'
        t = r.choice(self.types[len(self.scalars):])
        name = r.choice(['any', 'all'])
        return f'{name}({self.expression(t, scope, depth - 1)} < {self.expression(t, scope, depth - 1)})'

    def expression(self, t, scope, depth):
        r = self.r
        if depth <= 0: return self.leaf(t, scope)
        if scalar(t) == 'f16':
            text, most = self.half(t, scope, depth)
            limit = lambda x: x if width(t) == 1 else f'{t}({x})'
            return text if most <= HALF_LIMIT else f'clamp({text}, {limit(f"-{HALF_LIMIT}h")}, {limit(f"{HALF_LIMIT}h")})'
        s, w, k = scalar(t), width(t), r.random()
        inner = lambda ty=t: self.expression(ty, scope, depth - 1)
        # A divisor, a shift or a bit count the compiler could compute may break a rule for constants.
        unknown = lambda ty=t: self.unknown(ty, scope, depth)
        if k < .30: return f'({inner()} {r.choice("+-*^&|")} {inner()})'
        if k < .38:
            if w == 1 and bits(s) == 64 and not self.beyond: return f'(vec2({inner()}) {r.choice("/%")} vec2({unknown()})).x'
            return f'({inner()} {r.choice("/%")} {unknown()})'
        if k < .46:
            left = inner()
            return f'({left} {r.choice(["<<", ">>"])} {self.count(t, scope, depth, is_constant(left))})'
        if k < .54: return f'{r.choice(["min", "max"])}({inner()}, {inner()})'
        if k < .58: return f'clamp({inner()}, {unknown()}, {unknown()})'
        if k < .64: return f'select({inner()}, {inner()}, {self.condition(scope, depth - 1)})'
        if k < .72: return f'{r.choice(UNARY + (["sign", "-"] if s[0] == "i" else []))}({self.varying(inner(), t)})'
        if k < .76: return f'extractBits({inner()}, {unknown("u32")}, {unknown("u32")})'
        if k < .80: return f'insertBits({inner()}, {inner()}, {unknown("u32")}, {unknown("u32")})'
        if k < .87: return self.conversion(t, scope, depth)
        if k < .92:
            v = f'vec{r.randrange(2, 5)}<{s}>'
            if w == 1: return f'dot({self.varying(inner(v), v)}, {inner(v)})'
            return f'({inner(v)}).{"".join(r.choice("xyzw"[:width(v)]) for _ in range(w))}'
        fit = [f for f in self.functions if f[1] == t]
        if fit:
            name, _, parameters, pointee = r.choice(fit)
            targets = [n for n, (ty, assignable) in scope.items() if assignable and ty == pointee]
            if targets: return f'{name}({", ".join([inner(p) for p in parameters] + ["&" + r.choice(targets)])})'
        return self.leaf(t, scope)

    def count(self, t, scope, depth, of_constant=False):
        """What to shift a value of type `t` by. A constant one must not lose bits."""
        w, most = width(t), bits(scalar(t)) - 1
        splat = lambda x: x if w == 1 else f'vec{w}({x})'
        if self.kind != 'plain' and not of_constant and self.r.random() < .4: return splat(f'{self.r.randrange(most + 1)}u')
        return f'({self.unknown(vector(w, "u32"), scope, depth)} & {splat(f"{most}u")})'

    def conversion(self, t, scope, depth):
        r, s, w = self.r, scalar(t), width(t)
        inner = lambda ty: self.varying(self.expression(ty, scope, depth - 1), ty)
        if self.kind == 'plain' or r.random() < .25: return f'{r.choice([t, f"bitcast<{t}>"])}({inner(vector(w, twin(s)))})'
        k = r.random()
        if self.beyond and k < .25:
            if bits(s) == 64 and w <= 2: return f'bitcast<{t}>({inner(vector(2 * w, r.choice(["i32", "u32"])))})'
            pair = f'bitcast<vec2<{s}>>({inner(r.choice(["i64", "u64"]))})'
            if bits(s) == 32 and w <= 2: return pair if w == 2 else pair + r.choice(['.x', '.y'])
        if k < .35 and w == 1: return f'{t}({self.condition(scope, depth - 1)})'
        if k < .5: return f'{t}({self.half(vector(w, "f16"), scope, depth - 1)[0]})'
        if k < .65:
            f = vector(w, 'f32')
            return f'{t}({r.choice(["", "-"])}({f}({inner(vector(w, "u32"))} & {vector(w, "u32")}(255u)) * {2 ** r.choice([0, 1, 7, 8, 23, 24, 40, 55, 56, 60])}f))'
        return f'{t}({inner(vector(w, r.choice([o for o in self.integers if o != s])))})'

    def unknown(self, t, scope, depth):
        x = self.input(scalar(t))
        if width(t) > 1: x = f'{t}({x})'
        return f'({x} ^ {self.expression(t, scope, depth - 2)})' if self.r.random() < .5 else x

    def block(self, scope, depth, indent, in_for, result):
        """`in_for` allows break and continue; `result` is the type a return needs, or None in main."""
        r, scope, lines, p = self.r, dict(scope), [], '    ' * indent
        if self.beyond and r.random() < .3: lines.append(p + self.constant_line(scope))
        nested = lambda names=scope, deeper=1, loop=in_for: self.block(names, depth - 1, indent + deeper, loop, result)
        for _ in range(r.randrange(2, 6)):
            k = r.random()
            assignable = [(n, ty) for n, (ty, yes) in scope.items() if yes]
            if k < .38:
                t, keyword = r.choice(self.types), 'var' if k < .27 else 'let'
                n = self.name(keyword[0])
                lines.append(f'{p}{keyword} {n}: {t}' + ('' if .22 <= k < .27 else f' = {self.expression(t, scope, 2)}') + ';')
                scope[n] = (t, keyword == 'var')
            elif k < .62 and assignable:
                n, t = r.choice(assignable)
                if self.kind != 'plain' and (scalar(t) == 'f16' or r.random() < .2):
                    if t not in self.scalars and r.random() < .4: n, t = f'{n}.{"xyzw"[r.randrange(width(t))]}', scalar(t)
                    if scalar(t) == 'f16': lines.append(f'{p}{n} = {self.expression(t, scope, 3)};')
                    else: lines.append(f'{p}{n} {r.choice(["<<=", ">>="])} {self.count(t, scope, 2)};')
                elif t not in self.scalars and r.random() < .4:
                    place = f'{n}.{"xyzw"[r.randrange(width(t))]}'
                    lines.append(f'{p}{place} {r.choice(["=", "+=", "^=", "*="])} {self.expression(scalar(t), scope, 2)};')
                else:
                    lines.append(f'{p}{n} {r.choice(["=", "+=", "-=", "^=", "|=", "&="])} {self.expression(t, scope, 3)};')
            elif k < .70:
                index = self.expression('u32', scope, 1)
                lines.append(f'{p}arr[{index} & 7u] {r.choice(["=", "+=", "^="])} {self.expression("u32", scope, 2)};')
            elif k < .82 and depth > 0:
                lines += [f'{p}if {self.condition(scope, 2)} {{', *nested()]
                if r.random() < .5: lines += [p + '} else {', *nested()]
                lines.append(p + '}')
            elif k < .92 and depth > 0:
                n, count = self.name('n'), r.randrange(1, 6)
                inside = {**scope, n: ('u32', False)}
                if r.random() < .6:
                    lines += [f'{p}for (var {n} = 0u; {n} < {count}u; {n}++) {{', *nested(inside, loop=True), p + '}']
                else:
                    lines += [f'{p}var {n} = 0u;', p + 'loop {', *nested(inside, loop=False), p + '    continuing {',
                              f'{p}        {n}++;', f'{p}        break if {n} >= {count}u;', p + '    }', p + '}']
            elif k < .97 and depth > 0:
                lines.append(f'{p}switch {self.expression("u32", scope, 1)} % 4u {{')
                for label in ('case 0u', 'case 1u, 3u', 'default'):
                    lines += [f'{p}    {label}: {{', *nested(deeper=2), p + '    }']
                lines.append(p + '}')
            elif in_for: lines.append(f'{p}if {self.condition(scope, 1)} {{ {r.choice(["continue", "break"])}; }}')
            elif result: lines.append(f'{p}if {self.condition(scope, 1)} {{ return {self.expression(result, scope, 1)}; }}')
        return lines

    def function(self):
        r = self.r
        t, pointee = r.choice(self.types), r.choice(self.types)
        parameters = [r.choice(self.types) for _ in range(r.randrange(0, 3))]
        name = self.name('f' if self.kind == 'plain' else 'g')  # f16 is a type
        scope = {f'a{i}': (ty, False) for i, ty in enumerate(parameters)}
        listed = ', '.join([f'{n}: {ty}' for n, (ty, _) in scope.items()] + [f'p: ptr<function, {pointee}>'])
        scope['local'] = (pointee, True)
        body = self.block(scope, 2, 1, False, t)
        lines = ['', f'fn {name}({listed}) -> {t} {{', '    var local = *p;', *body, '    *p = local;',
                 f'    return {self.expression(t, scope, 2)};', '}']
        self.functions.append((name, t, parameters, pointee))
        return lines

    def text(self):
        r = self.r
        lines = [f'enable {name};' for name in EXTENSIONS[self.kind]]
        lines += ['@group(0) @binding(0) var<storage, read> inp: array<u32>;',
                  '@group(0) @binding(1) var<storage, read_write> out: array<u32>;', '', 'var<private> arr: array<u32, 8>;']
        for _ in range(r.randrange(1, 4)): lines += self.function()
        lines += ['', '@compute @workgroup_size(1)', 'fn main() {', f'    let id = inp[{r.randrange(64, 128)}];']
        scope = {'id': ('u32', False)}
        for i, t in enumerate(self.types):
            plain = scalar(t) in ('i32', 'u32')
            words = ', '.join(f'{scalar(t)}(inp[{r.randrange(256)}])' if plain else self.input(scalar(t)) for _ in range(width(t)))
            lines.append(f'    var m{i} = {t}({words});')
            scope[f'm{i}'] = (t, True)
        for _ in range(4): lines += self.block(scope, 3, 1, False, None)
        words = []
        for n, (t, _) in scope.items():
            s = scalar(t)
            for place in [n] if t in self.scalars else [f'{n}.{c}' for c in 'xyzw'[:width(t)]]:
                if bits(s) == 32: words.append(f'bitcast<u32>({place})')
                elif bits(s) == 64: words += [f'u32({place})', f'u32({place} >> 32u)']
                else: words.append(f'u32({place})' if s == 'u16' else f'bitcast<u32>(i32({place}))')
        lines += [f'    out[{i}] = {word};' for i, word in enumerate(words)]
        lines += [f'    for (var i = 0u; i < 8u; i++) {{ out[{len(words)}u + i] = arr[i]; }}', '}']
        return '\n'.join(lines) + '\n'


def main():
    out, count, seed = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
    kind = sys.argv[4] if len(sys.argv) > 4 else 'plain'
    os.makedirs(out, exist_ok=True)
    for k in range(count):
        with open(f'{out}/random_{seed}_{k:03d}.wgsl', 'w') as f: f.write(Program(random.Random(seed * 100003 + k), kind).text())


if __name__ == '__main__': main()
