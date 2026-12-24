@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn number(i: u32) -> f32 { return bitcast<f32>(input[i]); }

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

struct Basis {
    m: mat4x3<f32>,
    list: array<mat2x2<f32>, 2>,
}

fn scale(c: ptr<function, vec3<f32>>, by: f32) { *c *= by; }

fn turn(m: ptr<function, mat2x2<f32>>) { *m = mat2x2((*m)[1], -(*m)[0]); }

@compute @workgroup_size(1)
fn main() {
    var b: Basis;
    for (var i = 0u; i < 4u; i++) {
        b.m[i] = vec3(f32(i), 1.0, 2.0);
        scale(&b.m[i], number(66u) * 0.0 + f32(i + 1u));
    }
    b.list[1] = mat2x2(1.0, 2.0, 3.0, 4.0);
    turn(&b.list[input[65]]);
    let column = &b.m[2];
    (*column).y = -9.0;
    for (var i = 0; i < 4; i++) { put(vec4(b.m[i], 0.0)); }
    put(vec4(b.list[1][0], b.list[1][1]));
}
