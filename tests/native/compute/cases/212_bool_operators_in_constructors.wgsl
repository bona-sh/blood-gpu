// naga 29 writes a constructor in which Metal refuses an int for a bool.
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: u32) {
    output[next] = v;
    next++;
}

struct Flags {
    a: bool,
    b: bool,
    c: vec2<bool>,
    d: array<bool, 3>,
}

fn flags(p: bool, q: bool) -> Flags {
    return Flags(p & q, p | q, vec2(p & q, p | q), array<bool, 3>(p & q, !p, p != q));
}

fn bits(f: Flags) -> u32 {
    return select(0u, 1u, f.a) | select(0u, 2u, f.b) | select(0u, 4u, f.c.x) | select(0u, 8u, f.c.y)
        | select(0u, 16u, f.d[0]) | select(0u, 32u, f.d[1]) | select(0u, 64u, f.d[2]);
}

@compute @workgroup_size(1)
fn main() {
    let yes = input[65] == 1u;
    let no = input[64] == 1u;
    put(bits(flags(yes, yes)));
    put(bits(flags(yes, no)));
    put(bits(flags(no, yes)));
    put(bits(flags(no, no)));
}
