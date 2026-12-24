@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

struct Matrices {
    a: mat2x3<f32>,
    b: mat3x3<f32>,
    c: mat4x3<f32>,
    d: vec3<f32>,
    e: f32,
}

@group(0) @binding(2) var<uniform> u: Matrices;

@compute @workgroup_size(1)
fn main() {
    put(vec4(u.a[1], u.e));
    put(vec4(u.d, u.b[2][2]));
    for (var i = 0; i < 4; i++) {
        put(vec4(u.c[i], u.b[i % 3][i % 3]));
    }
    put(vec4(u.b * u.d, 0.0));
    put(vec4(u.d * u.b, 0.0));
    put(vec4(u.c * vec4(1.0, 2.0, 3.0, 4.0), 0.0));
    put(vec4((u.b * u.b)[1], determinant(u.b)));
    let whole = u.c;
    put(transpose(whole)[2]);
}
