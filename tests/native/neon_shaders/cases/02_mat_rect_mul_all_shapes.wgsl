@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

fn rf(i: u32) -> f32 {
    return bitcast<f32>(inp[128u + (i & 63u)]);
}

fn push_f(k: ptr<function, u32>, v: f32) {
    let c = select(v, 0.0, v == 0.0);
    out[*k] = bitcast<u32>(i32(c * 16.0));
    *k += 1u;
}

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;

    let m23 = mat2x3<f32>(
        vec3<f32>(rf(36u), rf(28u), rf(34u)),
        vec3<f32>(rf(30u), rf(38u), rf(26u)),
    );
    let m32 = mat3x2<f32>(
        vec2<f32>(rf(34u), rf(29u)),
        vec2<f32>(rf(37u), rf(31u)),
        vec2<f32>(rf(27u), rf(35u)),
    );
    let m24 = mat2x4<f32>(
        vec4<f32>(rf(36u), rf(32u), rf(28u), rf(40u)),
        vec4<f32>(rf(30u), rf(34u), rf(38u), rf(26u)),
    );
    let m42 = mat4x2<f32>(
        vec2<f32>(rf(36u), rf(30u)),
        vec2<f32>(rf(34u), rf(38u)),
        vec2<f32>(rf(28u), rf(32u)),
        vec2<f32>(rf(40u), rf(26u)),
    );
    let m34 = mat3x4<f32>(
        vec4<f32>(1.0, -0.5, 0.25, 2.0),
        vec4<f32>(-1.0, 1.5, 0.5, -0.25),
        vec4<f32>(0.5, 0.0, -1.0, 1.0),
    );
    let m43 = mat4x3<f32>(
        vec3<f32>(rf(36u), rf(30u), rf(34u)),
        vec3<f32>(rf(28u), rf(38u), rf(32u)),
        vec3<f32>(rf(40u), rf(26u), rf(36u)),
        vec3<f32>(rf(31u), rf(35u), rf(29u)),
    );

    // Every rectangular matrix-matrix product shape
    let p_23_42: mat4x3<f32> = m23 * m42;
    let p_32_23: mat2x2<f32> = m32 * m23;
    let p_23_32: mat3x3<f32> = m23 * m32;
    let p_24_42: mat4x4<f32> = m24 * m42;
    let p_42_24: mat2x2<f32> = m42 * m24;
    let p_34_43: mat4x4<f32> = m34 * m43;
    let p_43_34: mat3x3<f32> = m43 * m34;
    let p_34_23: mat2x4<f32> = m34 * m23;
    let p_42_34: mat3x2<f32> = m42 * m34;

    for (var c = 0u; c < 4u; c++) { for (var r = 0u; r < 3u; r++) { push_f(&k, p_23_42[c][r]); } }
    for (var c = 0u; c < 2u; c++) { for (var r = 0u; r < 2u; r++) { push_f(&k, p_32_23[c][r]); } }
    for (var c = 0u; c < 3u; c++) { for (var r = 0u; r < 3u; r++) { push_f(&k, p_23_32[c][r]); } }
    for (var c = 0u; c < 4u; c++) { for (var r = 0u; r < 4u; r++) { push_f(&k, p_24_42[c][r]); } }
    for (var c = 0u; c < 2u; c++) { for (var r = 0u; r < 2u; r++) { push_f(&k, p_42_24[c][r]); } }
    for (var c = 0u; c < 4u; c++) { for (var r = 0u; r < 4u; r++) { push_f(&k, p_34_43[c][r]); } }
    for (var c = 0u; c < 3u; c++) { for (var r = 0u; r < 3u; r++) { push_f(&k, p_43_34[c][r]); } }
    for (var c = 0u; c < 2u; c++) { for (var r = 0u; r < 4u; r++) { push_f(&k, p_34_23[c][r]); } }
    for (var c = 0u; c < 3u; c++) { for (var r = 0u; r < 2u; r++) { push_f(&k, p_42_34[c][r]); } }

    // Vector-matrix and matrix-vector products on non-square matrices + transpose
    let v2 = vec2<f32>(1.5, -2.0);
    let v3 = vec3<f32>(-1.0, 2.5, 0.5);
    let v4 = vec4<f32>(0.5, -1.0, 2.0, -0.25);

    let r1: vec3<f32> = m23 * v2;
    let r2: vec2<f32> = v3 * m23;
    let r3: vec4<f32> = m34 * v3;
    let r4: vec3<f32> = v4 * m34;
    let r5: vec2<f32> = m42 * v4;
    let r6: vec4<f32> = v2 * m42;
    let tm = transpose(m23); // mat3x2

    push_f(&k, r1.x); push_f(&k, r1.y); push_f(&k, r1.z);
    push_f(&k, r2.x); push_f(&k, r2.y);
    push_f(&k, r3.x); push_f(&k, r3.y); push_f(&k, r3.z); push_f(&k, r3.w);
    push_f(&k, r4.x); push_f(&k, r4.y); push_f(&k, r4.z);
    push_f(&k, r5.x); push_f(&k, r5.y);
    push_f(&k, r6.x); push_f(&k, r6.y); push_f(&k, r6.z); push_f(&k, r6.w);
    for (var c = 0u; c < 3u; c++) { for (var r = 0u; r < 2u; r++) { push_f(&k, tm[c][r]); } }
    out[k] = k;
}
