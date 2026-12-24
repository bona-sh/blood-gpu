enable f16;
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

struct Small {
    a: mat2x2<f16>,
    b: mat3x3<f16>,
    c: mat4x2<f16>,
    d: f16,
    e: vec3<f16>,
}

@group(0) @binding(2) var<uniform> u: Small;

fn finite(v: vec3<f16>) -> vec4<f32> {
    // The words are 32-bit numbers, so half of them are not useful as f16; the bits are what matters.
    return vec4(vec3<f32>(clamp(v, vec3(-100.0h), vec3(100.0h))), 1.0);
}

@compute @workgroup_size(1)
fn main() {
    put(finite(vec3(u.a[0], u.a[1].y)));
    put(finite(u.b[0]));
    put(finite(u.b[input[66]]));
    put(finite(vec3(u.c[3], u.d)));
    put(finite(vec3(u.c[input[65]], 0.0h)));
    put(finite(u.e));
}
