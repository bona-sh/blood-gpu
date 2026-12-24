@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: u32) {
    output[next] = v;
    next++;
}

struct State {
    depth: u32,
    trace: u32,
}

fn f0(s: ptr<function, State>, x: u32) -> u32 {
    s.depth++;
    if x < 2u { return x; }
    return x * 3u;
}

fn f1(s: ptr<function, State>, x: u32) -> u32 {
    s.trace = s.trace * 2u + 1u;
    for (var i = 0u; i < 4u; i++) { if i == x { return f0(s, i); } }
    return f0(s, x) + f0(s, x + 1u);
}

fn f2(s: ptr<function, State>, x: u32) -> u32 { return f1(s, x) ^ f1(s, x / 2u); }

fn f3(s: ptr<function, State>, x: u32) -> u32 {
    switch x & 3u {
        case 0u: { return f2(s, x); }
        case 1u: { return f2(s, x + 1u) + f1(s, x); }
        default: {}
    }
    return f2(s, f2(s, x) % 9u);
}

@compute @workgroup_size(1)
fn main() {
    for (var x = 0u; x < 8u; x++) {
        var s = State();
        put(f3(&s, x));
        put(s.depth);
        put(s.trace);
    }
}
