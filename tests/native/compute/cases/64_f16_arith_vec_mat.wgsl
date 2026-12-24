// f16 scalar, vector, matrix arithmetic and conversions
enable f16;

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

fn rh(i: u32) -> f16 {
    return f16(bitcast<f32>(inp[128u + (i & 63u)]));
}

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;

    let a: f16 = rh(36u); // 1.0h
    let b: f16 = rh(38u); // 1.5h
    let c: f16 = rh(28u); // -1.0h
    let d: f16 = 2.25h;

    let v2 = vec2<f16>(a + b, c * d);
    let v3 = vec3<f16>(a, b, d) * 2.0h - vec3<f16>(0.5h);
    let v4 = vec4<f16>(v2, v3.xy);

    let m2 = mat2x2<f16>(vec2<f16>(1.0h, 2.0h), vec2<f16>(-0.5h, 1.5h));
    let m23 = mat2x3<f16>(vec3<f16>(1.0h, -1.0h, 0.5h), vec3<f16>(2.0h, 0.25h, -0.5h));
    let mv3 = m23 * v2;
    let m2sq = m2 * m2;
    let t23 = transpose(m23);

    out[k] = bitcast<u32>(i32(f32(v4.x) * 16.0)); k++;
    out[k] = bitcast<u32>(i32(f32(v4.y) * 16.0)); k++;
    out[k] = bitcast<u32>(i32(f32(v4.z) * 16.0)); k++;
    out[k] = bitcast<u32>(i32(f32(v4.w) * 16.0)); k++;
    out[k] = bitcast<u32>(i32(f32(v3.z) * 16.0)); k++;

    out[k] = bitcast<u32>(i32(f32(mv3.x) * 16.0)); k++;
    out[k] = bitcast<u32>(i32(f32(mv3.y) * 16.0)); k++;
    out[k] = bitcast<u32>(i32(f32(mv3.z) * 16.0)); k++;
    for (var col = 0u; col < 2u; col++) {
        for (var row = 0u; row < 2u; row++) {
            out[k] = bitcast<u32>(i32(f32(m2sq[col][row]) * 16.0)); k++;
        }
    }
    for (var col = 0u; col < 3u; col++) {
        for (var row = 0u; row < 2u; row++) {
            out[k] = bitcast<u32>(i32(f32(t23[col][row]) * 16.0)); k++;
        }
    }
    out[k] = bitcast<u32>(i32(f32(determinant(m2)) * 16.0)); k++;
    out[k] = u32(f16(42.0h)); k++;
    out[k] = bitcast<u32>(i32(f16(-17.0h))); k++;
}
