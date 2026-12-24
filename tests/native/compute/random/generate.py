"""Writes random integer programs whose result the WGSL specification defines to the bit.
  generate.py OUT COUNT SEED"""
import os, random, sys

SCALARS = ['i32', 'u32']
TYPES = SCALARS + [f'vec{n}<{s}>' for n in (2, 3, 4) for s in SCALARS]
NUMBERS = [0, 1, 2, 3, 5, 7, 8, 15, 31, 32, 33, 100, 255, 65535, 0x7fffffff]
UNARY = ['countOneBits', 'reverseBits', 'firstLeadingBit', 'firstTrailingBit', 'countLeadingZeros', 'countTrailingZeros', 'abs', '~']


def scalar(t): return t if t in SCALARS else t[5:8]


def width(t): return 1 if t in SCALARS else int(t[3])


# `scope` maps a name to its type and whether it can be assigned.
class Program:
    def __init__(self, r):
        self.r, self.names, self.functions = r, 0, []

    def name(self, prefix='v'):
        self.names += 1
        return f'{prefix}{self.names}'

    def literal(self, s):
        r = self.r
        v = r.choice(NUMBERS) if r.random() < .8 else r.getrandbits(31)
        if s == 'i32': return str(v) if r.random() < .5 else f'(-{v})' if v else '0i'
        return f'{v if r.random() < .8 else v | 0x80000000}u'

    def leaf(self, t, scope):
        r = self.r
        fit = [n for n, (ty, _) in scope.items() if ty == t]
        if fit and r.random() < .75: return r.choice(fit)
        if t not in SCALARS:
            count = width(t) if r.random() < .8 else 1
            return f'{t}({", ".join(self.leaf(scalar(t), scope) for _ in range(count))})'
        vectors = [(n, ty) for n, (ty, _) in scope.items() if ty not in SCALARS and scalar(ty) == t]
        if vectors and r.random() < .6:
            n, ty = r.choice(vectors)
            if r.random() < .6: return f'{n}.{"xyzw"[r.randrange(width(ty))]}'
            return f'{n}[{self.leaf("u32", {k: x for k, x in scope.items() if x[0] == "u32"})} & 1u]'
        if r.random() < .35: return self.input(t)
        return self.literal(t) if t == 'u32' else f'i32({self.literal(t)})'

    def input(self, s):
        word = f'inp[{self.r.randrange(256)}]'
        return word if s == 'u32' else f'bitcast<i32>({word})'

    def condition(self, scope, depth):
        r, k = self.r, self.r.random()
        if k < .7 or depth <= 0:
            t = r.choice(SCALARS)
            left = self.expression(t, scope, depth - 1)
            return f'({left} {r.choice(["<", ">", "<=", ">=", "==", "!="])} {self.expression(t, scope, depth - 1)})'
        if k < .9:
            left = self.condition(scope, depth - 1)
            return f'({left} {r.choice(["&&", "||", "&", "|"])} {self.condition(scope, depth - 1)})'
        if k < .95: return f'!{self.condition(scope, depth - 1)}'
        t = r.choice(TYPES[2:])
        name = r.choice(['any', 'all'])
        return f'{name}({self.expression(t, scope, depth - 1)} < {self.expression(t, scope, depth - 1)})'

    def expression(self, t, scope, depth):
        r = self.r
        if depth <= 0: return self.leaf(t, scope)
        s, w, k = scalar(t), width(t), r.random()
        inner = lambda ty=t: self.expression(ty, scope, depth - 1)
        # A divisor, a shift or a bit count the compiler could compute may break a rule for constants.
        unknown = lambda ty=t: self.unknown(ty, scope, depth)
        if k < .30: return f'({inner()} {r.choice("+-*^&|")} {inner()})'
        if k < .38: return f'({inner()} {r.choice("/%")} {unknown()})'
        if k < .46:
            u = 'u32' if w == 1 else f'vec{w}<u32>'
            return f'({inner()} {r.choice(["<<", ">>"])} ({unknown(u)} & {"31u" if w == 1 else f"vec{w}(31u)"}))'
        if k < .54: return f'{r.choice(["min", "max"])}({inner()}, {inner()})'
        if k < .58: return f'clamp({inner()}, {unknown()}, {unknown()})'
        if k < .64: return f'select({inner()}, {inner()}, {self.condition(scope, depth - 1)})'
        if k < .72: return f'{r.choice(UNARY + (["sign", "-"] if s == "i32" else []))}({inner()})'
        if k < .76: return f'extractBits({inner()}, {unknown("u32")}, {unknown("u32")})'
        if k < .80: return f'insertBits({inner()}, {inner()}, {unknown("u32")}, {unknown("u32")})'
        if k < .87: return f'{r.choice([t, f"bitcast<{t}>"])}({inner(t.replace(s, "u32" if s == "i32" else "i32"))})'
        if k < .92:
            v = f'vec{r.randrange(2, 5)}<{s}>'
            if w == 1: return f'dot({inner(v)}, {inner(v)})'
            return f'({inner(v)}).{"".join(r.choice("xyzw"[:width(v)]) for _ in range(w))}'
        fit = [f for f in self.functions if f[1] == t]
        if fit:
            name, _, parameters, pointee = r.choice(fit)
            targets = [n for n, (ty, assignable) in scope.items() if assignable and ty == pointee]
            if targets: return f'{name}({", ".join([inner(p) for p in parameters] + ["&" + r.choice(targets)])})'
        return self.leaf(t, scope)

    def unknown(self, t, scope, depth):
        x = self.input(scalar(t))
        if width(t) > 1: x = f'{t}({x})'
        return f'({x} ^ {self.expression(t, scope, depth - 2)})' if self.r.random() < .5 else x

    def block(self, scope, depth, indent, in_for, result):
        """`in_for` allows break and continue; `result` is the type a return needs, or None in main."""
        r, scope, lines, p = self.r, dict(scope), [], '    ' * indent
        nested = lambda names=scope, deeper=1, loop=in_for: self.block(names, depth - 1, indent + deeper, loop, result)
        for _ in range(r.randrange(2, 6)):
            k = r.random()
            assignable = [(n, ty) for n, (ty, yes) in scope.items() if yes]
            if k < .38:
                t, keyword = r.choice(TYPES), 'var' if k < .27 else 'let'
                n = self.name(keyword[0])
                lines.append(f'{p}{keyword} {n}: {t}' + ('' if .22 <= k < .27 else f' = {self.expression(t, scope, 2)}') + ';')
                scope[n] = (t, keyword == 'var')
            elif k < .62 and assignable:
                n, t = r.choice(assignable)
                if t not in SCALARS and r.random() < .4:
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
        t, pointee = r.choice(TYPES), r.choice(TYPES)
        parameters = [r.choice(TYPES) for _ in range(r.randrange(0, 3))]
        name = self.name('f')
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
        lines = ['@group(0) @binding(0) var<storage, read> inp: array<u32>;',
                 '@group(0) @binding(1) var<storage, read_write> out: array<u32>;', '', 'var<private> arr: array<u32, 8>;']
        for _ in range(r.randrange(1, 4)): lines += self.function()
        lines += ['', '@compute @workgroup_size(1)', 'fn main() {', f'    let id = inp[{r.randrange(64, 128)}];']
        scope = {'id': ('u32', False)}
        for i, t in enumerate(TYPES):
            words = ', '.join(f'{scalar(t)}(inp[{r.randrange(256)}])' for _ in range(width(t)))
            lines.append(f'    var m{i} = {t}({words});')
            scope[f'm{i}'] = (t, True)
        for _ in range(4): lines += self.block(scope, 3, 1, False, None)
        places = [n if t in SCALARS else f'{n}.{c}' for n, (t, _) in scope.items() for c in 'xyzw'[:width(t)]]
        lines += [f'    out[{i}] = bitcast<u32>({place});' for i, place in enumerate(places)]
        lines += [f'    for (var i = 0u; i < 8u; i++) {{ out[{len(places)}u + i] = arr[i]; }}', '}']
        return '\n'.join(lines) + '\n'


def main():
    out, count, seed = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
    os.makedirs(out, exist_ok=True)
    for k in range(count):
        with open(f'{out}/random_{seed}_{k:03d}.wgsl', 'w') as f: f.write(Program(random.Random(seed * 100003 + k)).text())


if __name__ == '__main__': main()
