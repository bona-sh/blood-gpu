@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

struct Matrices {
    a: mat2x2<f32>,
    b: mat3x2<f32>,
    c: mat4x2<f32>,
    d: f32,
}

@group(0) @binding(2) var<uniform> u: Matrices;

@compute @workgroup_size(1)
fn main() {
    put(vec4(u.a[0], u.a[1]));
    put(vec4(u.b[0], u.b[1]));
    put(vec4(u.b[2], u.d, 0.0));
    put(vec4(u.c[0], u.c[3]));
    for (var i = 0u; i < 4u; i++) {
        put(vec4(u.c[i], u.a[i % 2u][1], u.b[i % 3u].x));
    }
    put(vec4(u.a * vec2(1.0, 2.0), u.c * vec4(1.0, 0.0, -1.0, 2.0)));
    put(vec4(vec2(1.0, 2.0) * u.b, 0.0));
    let whole = u.b;
    put(vec4(transpose(whole)[1], whole[1].y));
}
