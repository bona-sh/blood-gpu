"""Random WGSL compute shaders full of loops that all end, with the same programs in C++ to work out what they write.
  gen.py DIR SEED COUNT   writes DIR/K.wgsl for K < COUNT, and DIR/answers.cpp, which prints 32 * 64 words per program

An even program runs on 32 threads that see different data, an odd one on a single thread, where every value is the same
for the whole dispatch. K / 2 % 8 is the kind of loop: see KINDS. Half of the programs also read a second buffer that is
the same for all threads, and half write to the words they read."""
import os
import random
import re
import sys

KINDS = ["plain", "break", "continue", "return", "nested", "switch", "break if", "mix"]


class Program:
    def __init__(self, seed, k):
        self.r = random.Random(seed * 100003 + k)
        self.kind = KINDS[k // 2 % 8]
        self.own = "o" if k % 2 else "o[t]"
        self.shares = k // 16 % 2 == 1
        self.overlaps = k // 32 % 2 == 1
        self.loops = 0

    def source(self):
        return "u" if self.shares and self.r.random() < 0.6 else self.own

    def value(self, i, depth=1):
        r = self.r
        if depth == 0 or r.random() < 0.35:
            word = f"{self.source()}[{r.randrange(8)}]"
            return r.choice([i, i, "s", "a", "b", word, f"{r.choice([1, 2, 3, 7, 13, 255, 2654435769])}u"])
        x, y, k = self.value(i, depth - 1), self.value(i, depth - 1), r.random()
        if k < 0.15:
            return f"min({x}, {y})"
        if k < 0.3:
            return f"({x} >> ({y} & 7u))"
        if k < 0.4:
            return f"select({x}, {y}, {self.condition(i)})"
        return f"({x} {r.choice('++-*^&|')} {y})"

    def condition(self, i):
        r, k = self.r, self.r.random()
        if k < 0.45:
            return f"({i} {r.choice(['==', '==', '!=', '<', '>', '>='])} {r.randint(0, 9)}u)"
        if k < 0.65:
            return f"({self.source()}[{i} & 63u] {r.choice(['==', '<', '>'])} {r.randint(1, 14)}u)"
        if k < 0.85:
            return f"(({r.choice('sab')} & 7u) {r.choice(['==', '<', '>'])} {r.randint(0, 7)}u)"
        return f"(({i} + t) % {r.choice([2, 3, 4])}u == 0u)"

    def assignment(self, i, depth=1):
        return f"{self.r.choice('sab')} = {self.value(i, depth)};"

    def statement(self, i, depth):
        r, k = self.r, self.r.random()
        if k < 0.25:
            return f"s += {self.source()}[{i} & 63u];"
        if k < 0.55:
            return self.assignment(i, 2)
        if k < 0.7:
            first = "" if self.overlaps else "8u + "
            return f"{self.own}[{first}({self.value(i, 0)} & 15u)] = {self.value(i)};"
        if k < 0.85 and depth > 0:
            return self.loop(depth - 1)
        if k < 0.93:
            return f"if {self.condition(i)} {{ {self.assignment(i)} }} else {{ {self.assignment(i)} }}"
        return f"if {self.condition(i)} {{ {self.assignment(i)} }}"

    def part(self, i, depth):
        r, kind = self.r, self.kind
        if kind == "mix":
            kind = r.choice(["break", "continue", "return", "plain", "plain", "deep"])
        if kind in ("break", "continue") and r.random() < 0.5:
            return f"if {self.condition(i)} {{ {r.choice(['', '', 's += 5u; '])}{kind}; }}"
        if kind == "return" and r.random() < 0.35:
            return f"if {self.condition(i)} {{ {self.own}[0] = s + 77u; return; }}"
        if kind == "deep":
            jump = r.choice(["break", "continue"])
            return f"if {self.condition(i)} {{ {self.statement(i, 0)} if {self.condition(i)} {{ {jump}; }} }}"
        return self.statement(i, depth)

    def switch(self, i):
        r = self.r
        first = r.choice(["continue;", "s += 9u;", "s += 9u; continue;", "a = s;", f"{self.own}[0] = s; return;"])
        rest = r.choice(["", "s ^= 3u;", "b += 1u;"])
        return (
            f"switch {r.choice([i, '(s & 7u)'])} {{ case {r.randint(0, 4)}u: {{ {first} }} "
            f"case {r.randint(5, 6)}u, {r.randint(7, 9)}u: {{ {self.statement(i, 0)} }} default: {{ {rest} }} }}"
        )

    def loop(self, depth):
        r = self.r
        i = f"i{self.loops}"
        self.loops += 1
        n = f"u32({i})"
        parts = [self.part(n, depth) for _ in range(r.randint(1, 4))]
        if self.kind == "switch" or self.kind == "mix" and r.random() < 0.2:
            parts.insert(r.randint(0, len(parts)), self.switch(n))
        body = " ".join(parts)
        ty, suffix = r.choice([("u32", "u"), ("u32", "u"), ("i32", "i")])
        k = r.random()
        if k < 0.55:
            limit = f"{r.choice([1, 2, 3, 4, 5, 6, 8, 8, 12, 16, 20])}{suffix}"
        elif k < 0.8:
            limit = f"{ty}(({self.source()}[{r.randint(0, 7)}] & 7u) + {r.randint(0, 6)}u)"
        else:
            limit = f"{ty}(t & 7u)" if k < 0.9 else f"{ty}(min({self.own}[2], 9u))"
        if self.kind == "break if" or self.kind == "mix" and r.random() < 0.2:
            return f"var {i} = 0{suffix}; loop {{ {body} continuing {{ {i} += 1{suffix}; break if {i} >= {limit}; }} }}"
        k = r.random()
        if k < 0.5:
            head = f"for (var {i} = 0{suffix}; {i} < {limit}; {r.choice([f'{i}++', f'{i} += 1{suffix}'])})"
        elif k < 0.58:
            head = f"for (var {i} = 0u; {i} <= {r.randint(1, 20)}u; {i} += {r.choice([1, 2, 3])}u)"
        elif k < 0.66:
            head = f"for (var {i} = -{r.randint(1, 4)}i; {i} <= {r.randint(0, 4)}i; {i}++)"
        elif k < 0.74:
            head = f"for (var {i} = {limit}; {i} > 0{suffix}; {i}--)"
        elif k < 0.8:
            head = f"for (var {i} = {r.choice([8, 16, 32, 100])}u; {i} > 0u; {i} >>= {r.choice([1, 1, 2])}u)"
        elif k < 0.86:
            head = f"for (var {i} = 0{suffix}; {i} < {limit} && {self.condition(n)}; {i}++)"
        else:
            return f"var {i} = 0{suffix}; while {i} < {limit} {{ {i} += 1{suffix}; {body} }}"
        return f"{head} {{ {body} }}"

    def text(self):
        r, o = self.r, self.own
        depth = r.choice({"nested": [1, 2], "mix": [0, 1, 1, 2]}.get(self.kind, [0, 0, 1]))
        lines = [f"var s = {r.choice(['0u', self.source() + '[4]'])};", f"var a = {self.source()}[3];", f"var b = {self.source()}[5];"]
        for _ in range(r.choice([1, 1, 2, 3])):
            if r.random() < 0.4:
                lines.append(self.statement("t", 0))
            lines.append(self.loop(depth))
        return " ".join(lines + [f"{o}[0] = s; {o}[1] ^= a; {o}[2] ^= b;"])


def cpp(text):
    """The statements of Program.text() in C++."""
    while "continuing" in text:  # the innermost of these loops first
        end = text.index("continuing")
        start, depth = end - 1, 0
        while depth or text[start] != "{":
            depth += {"}": 1, "{": -1}.get(text[start], 0)
            start -= 1
        tail = re.match(r"continuing \{ (\w+) \+= (\w+); break if \w+ >= ([^;]+); \} \}", text[end:])
        again = f"while (({tail[1]} += {tail[2]}) < {tail[3]});"
        text = text[: start - len("loop ")] + "do {" + text[start + 1 : end] + "} " + again + text[end + tail.end() :]
    text = re.sub(r"\bvar (\w+ = (?:-?\d+i\b|i32\())", r"int \1", text).replace("var ", "uint ")
    text = re.sub(r"\b(if|while) ([^;{]*?) \{", r"\1 (\2) {", text)
    text = re.sub(
        r"switch (.*?) \{ case (\d+u): \{(.*?)\} case (\d+u), (\d+u): \{",
        r"switch (\1) { case \2: {\3 break; } case \4: case \5: {",
        text,
    )
    return re.sub(r"(\d)i\b", r"\1", text.replace("} default: {", " break; } default: {"))


def main():
    out, seed, count = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
    os.makedirs(out, exist_ok=True)
    functions, calls = [], []
    for k in range(count):
        text, single = Program(seed, k).text(), k % 2 == 1
        with open(f"{out}/{k}.wgsl", "w") as f:
            f.write(
                f"@group(0) @binding(0) var<storage, read_write> o: array<{'u32, 64' if single else 'array<u32, 64>, 32'}>;\n"
                "@group(0) @binding(1) var<storage, read> u: array<u32, 64>;\n"
                f"@compute @workgroup_size({1 if single else 32}) fn main(@builtin(global_invocation_id) id: vec3u) {{\n"
                f"let t = id.x; _ = u[0];\n{text.replace('; ', ';' + chr(10))}\n}}\n"
            )
        functions.append(f"static void k{k}(uint {'*o' if single else '(*o)[64]'}, uint t) {{ {cpp(text)} }}")
        run = f"k{k}(o[0], 0);" if single else f"for (uint t = 0; t < 32; t++) k{k}(o, t);"
        calls.append(f"clear(); {run} fwrite(o, 4, 2048, stdout);")
    with open(f"{out}/answers.cpp", "w") as f:
        f.write(
            "#include <cstdio>\ntypedef unsigned u32, uint;\ntypedef int i32;\nstatic uint o[32][64], u[64];\n"
            "static uint min(uint a, uint b) { return a < b ? a : b; }\n"
            "static uint select(uint a, uint b, bool c) { return c ? b : a; }\n"
            "static void clear() { for (uint t = 0; t < 32; t++) for (uint i = 0; i < 64; i++) "
            "o[t][i] = i + 1 + (i > 2) * (t * 5 & 15); }\n"
            + "\n".join(functions)
            + "\nint main() {\nfor (uint i = 0; i < 64; i++) u[i] = i + 1;\n"
            + "\n".join(calls)
            + "\n}\n"
        )


main()
