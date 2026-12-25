@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

struct Padded {
    @size(16) a: f32,
    @align(32) b: vec2<f32>,
    @size(24) c: vec3<f32>,
    d: f32,
    @align(16) @size(48) e: vec4<f32>,
    f: vec3<f32>,
}

@group(0) @binding(2) var<uniform> u: Padded;

@compute @workgroup_size(1)
fn main() {
    put(vec4(u.a, u.b, u.d));
    put(vec4(u.c, 0.0));
    put(u.e);
    put(vec4(u.f, 0.0));
}
