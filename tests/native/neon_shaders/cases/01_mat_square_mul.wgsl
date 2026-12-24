@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

fn rf(idx: u32) -> f32 {
    return bitcast<f32>(inp[128u + (idx & 63u)]);
}

fn store_f(slot: u32, v: f32) {
    let clean = select(v, 0.0, v == 0.0);
    out[slot] = bitcast<u32>(i32(clean * 16.0));
}

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;

    // 2x2 matrix products, mat*vec, vec*mat, transpose, determinant
    let a2 = mat2x2<f32>(
        vec2<f32>(rf(36u), rf(33u)),
        vec2<f32>(rf(29u), rf(40u)),
    );
    let b2 = mat2x2<f32>(
        vec2<f32>(rf(34u), rf(28u)),
        vec2<f32>(rf(38u), rf(35u)),
    );
    let p2 = a2 * b2;
    let t2 = transpose(p2);
    let v2 = vec2<f32>(rf(37u), rf(27u));
    let mv2 = a2 * v2;
    let vm2 = v2 * a2;
    for (var c = 0u; c < 2u; c++) {
        for (var r = 0u; r < 2u; r++) {
            store_f(k, p2[c][r]); k++;
            store_f(k, t2[c][r]); k++;
        }
    }
    store_f(k, mv2.x); k++; store_f(k, mv2.y); k++;
    store_f(k, vm2.x); k++; store_f(k, vm2.y); k++;
    store_f(k, determinant(a2)); k++;
    store_f(k, determinant(p2)); k++;

    // 3x3 matrix products, mat*vec, vec*mat, transpose, determinant
    let a3 = mat3x3<f32>(
        vec3<f32>(rf(36u), rf(30u), rf(34u)),
        vec3<f32>(rf(28u), rf(38u), rf(31u)),
        vec3<f32>(rf(33u), rf(26u), rf(40u)),
    );
    let b3 = mat3x3<f32>(
        vec3<f32>(rf(35u), rf(32u), rf(29u)),
        vec3<f32>(rf(37u), rf(34u), rf(30u)),
        vec3<f32>(rf(27u), rf(36u), rf(38u)),
    );
    let p3 = a3 * b3;
    let t3 = transpose(a3);
    let v3 = vec3<f32>(rf(36u), rf(28u), rf(34u));
    let mv3 = p3 * v3;
    let vm3 = v3 * p3;
    for (var c = 0u; c < 3u; c++) {
        for (var r = 0u; r < 3u; r++) {
            store_f(k, p3[c][r]); k++;
            store_f(k, t3[c][r]); k++;
        }
    }
    store_f(k, mv3.x); k++; store_f(k, mv3.y); k++; store_f(k, mv3.z); k++;
    store_f(k, vm3.x); k++; store_f(k, vm3.y); k++; store_f(k, vm3.z); k++;
    store_f(k, determinant(a3)); k++;

    // 4x4 matrix products, mat*vec, vec*mat, transpose, determinant
    let a4 = mat4x4<f32>(
        vec4<f32>(1.0, 0.5, -0.5, 0.25),
        vec4<f32>(-1.0, 2.0, 0.0, 1.0),
        vec4<f32>(0.5, -0.25, 1.5, -0.5),
        vec4<f32>(2.0, 0.0, -1.0, 1.0),
    );
    let b4 = mat4x4<f32>(
        vec4<f32>(rf(36u), rf(32u), rf(34u), rf(30u)),
        vec4<f32>(rf(28u), rf(36u), rf(32u), rf(34u)),
        vec4<f32>(rf(34u), rf(28u), rf(36u), rf(32u)),
        vec4<f32>(rf(30u), rf(34u), rf(28u), rf(36u)),
    );
    let p4 = a4 * b4;
    let t4 = transpose(p4);
    let v4 = vec4<f32>(1.0, -2.0, 3.0, -0.5);
    let mv4 = p4 * v4;
    let vm4 = v4 * p4;
    for (var c = 0u; c < 4u; c++) {
        for (var r = 0u; r < 4u; r++) {
            store_f(k, p4[c][r]); k++;
        }
    }
    store_f(k, t4[0][3]); k++; store_f(k, t4[3][0]); k++;
    store_f(k, mv4.x); k++; store_f(k, mv4.y); k++; store_f(k, mv4.z); k++; store_f(k, mv4.w); k++;
    store_f(k, vm4.x); k++; store_f(k, vm4.y); k++; store_f(k, vm4.z); k++; store_f(k, vm4.w); k++;
    store_f(k, determinant(a4)); k++;
    out[k] = k;
}
