@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

struct Inner {
    a: f32,
    b: vec3<f32>,
}

struct Middle {
    first: Inner,
    c: vec2<f32>,
    @align(16) pair: array<vec4<f32>, 2>,
}

struct Outer {
    head: vec2<f32>,
    @align(16) middle: array<Middle, 2>,
    tail: f32,
}

@group(0) @binding(2) var<uniform> u: Outer;

@compute @workgroup_size(1)
fn main() {
    put(vec4(u.head, u.tail, 1.0));
    for (var i = 0; i < 2; i++) {
        put(vec4(u.middle[i].first.a, u.middle[i].first.b));
        put(vec4(u.middle[i].c, 0.0, 1.0));
        put(u.middle[i].pair[0]);
        put(u.middle[i].pair[1 - i]);
    }
    let copy = u.middle[1];
    put(copy.pair[1] + vec4(copy.first.b, copy.c.y));
}
