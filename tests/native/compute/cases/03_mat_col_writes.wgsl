@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

var<private> pm3: mat3x3<f32>;

fn set_col(m: ptr<function, mat3x3<f32>>, col: u32, v: vec3<f32>) {
    (*m)[col] = v;
}

fn add_elem(m: ptr<function, mat4x3<f32>>, c: u32, r: u32, d: f32) {
    (*m)[c][r] += d;
}

@compute @workgroup_size(1)
fn main() {
    var m3 = mat3x3<f32>(
        vec3<f32>(1.0, 2.0, 3.0),
        vec3<f32>(4.0, 5.0, 6.0),
        vec3<f32>(7.0, 8.0, 9.0),
    );
    let cidx = inp[65u]; // 1
    let ridx = inp[66u]; // 2

    // Direct column write, element write, compound ops, swizzle component write on column
    m3[0] = vec3<f32>(-1.0, -2.0, -3.0);
    m3[cidx] += vec3<f32>(10.0, 20.0, 30.0);
    m3[2][0] = 77.0;
    m3[2].y *= 2.0;
    m3[cidx][ridx] -= 5.0;
    set_col(&m3, 0u, m3[0] + vec3<f32>(0.5, 1.5, 2.5));

    // Private matrix column writes
    pm3 = m3;
    pm3[1] = pm3[0] * 2.0;
    pm3[2].z = -9.5;

    // Non-square matrix column & element writes via pointer
    var m43 = mat4x3<f32>(
        vec3<f32>(1.0, 0.0, -1.0),
        vec3<f32>(2.0, 0.5, -2.0),
        vec3<f32>(3.0, 1.0, -3.0),
        vec3<f32>(4.0, 1.5, -4.0),
    );
    m43[1] = vec3<f32>(11.0, 12.0, 13.0);
    m43[3].x += 0.5;
    add_elem(&m43, 2u, 1u, 6.5);
    add_elem(&m43, inp[67u], inp[64u], -1.5); // c=3, r=0

    // mat2x3 scalar arithmetic and column mutation
    var m23 = mat2x3<f32>(vec3<f32>(2.0, 4.0, 6.0), vec3<f32>(8.0, 10.0, 12.0));
    m23 = m23 * 0.5;
    m23[1] -= m23[0];
    m23[0].z = 99.0;

    var k: u32 = 0u;
    for (var c = 0u; c < 3u; c++) {
        for (var r = 0u; r < 3u; r++) {
            out[k] = bitcast<u32>(i32(m3[c][r] * 4.0)); k++;
            out[k] = bitcast<u32>(i32(pm3[c][r] * 4.0)); k++;
        }
    }
    for (var c = 0u; c < 4u; c++) {
        for (var r = 0u; r < 3u; r++) {
            out[k] = bitcast<u32>(i32(m43[c][r] * 4.0)); k++;
        }
    }
    for (var c = 0u; c < 2u; c++) {
        for (var r = 0u; r < 3u; r++) {
            out[k] = bitcast<u32>(i32(m23[c][r] * 4.0)); k++;
        }
    }
    out[k] = k;
}
