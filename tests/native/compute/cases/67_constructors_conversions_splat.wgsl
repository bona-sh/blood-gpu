// Composite vector constructors, splats, zero constructors, vector conversions, scalar-built matrices
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;

    let s = inp[67u]; // 3
    // Composite vector constructors
    let v4a = vec4<u32>(s, vec2<u32>(s + 1u, s + 2u), s + 3u);
    let v4b = vec4<u32>(vec2<u32>(10u, 20u), vec2<u32>(30u, 40u));
    let v4c = vec4<u32>(vec3<u32>(1u, 2u, 3u), 4u);
    let v4d = vec4<u32>(5u, vec3<u32>(6u, 7u, 8u));
    let v3_splat = vec3<i32>(-7);
    let v4_zero = vec4<u32>();

    // Type conversions across vector element types
    let vf = vec4<f32>(v4a);
    let vi = vec4<i32>(vf * -2.0);
    let vb = vec4<bool>(vec4<u32>(inp[0], inp[1], inp[0], inp[5]));
    let vu_from_b = vec4<u32>(vb);

    // Matrix constructed from flat scalars vs column vectors + zero matrix
    let mf_flat = mat3x2<f32>(1.0, 2.0, 3.0, 4.0, 5.0, 6.0);
    let mf_cols = mat3x2<f32>(vec2<f32>(1.0, 2.0), vec2<f32>(3.0, 4.0), vec2<f32>(5.0, 6.0));
    let mf_diff = mf_flat - mf_cols;
    let mf_zero = mat2x2<f32>();

    out[k] = v4a.x + v4a.y * 10u + v4a.z * 100u + v4a.w * 1000u; k++;
    out[k] = v4b.x + v4b.y * 10u + v4b.z * 100u + v4b.w * 1000u; k++;
    out[k] = v4c.x + v4c.y * 10u + v4c.z * 100u + v4c.w * 1000u; k++;
    out[k] = v4d.x + v4d.y * 10u + v4d.z * 100u + v4d.w * 1000u; k++;
    out[k] = bitcast<u32>(v3_splat.x + v3_splat.y + v3_splat.z); k++;
    out[k] = v4_zero.x + v4_zero.y + v4_zero.z + v4_zero.w; k++;
    out[k] = bitcast<u32>(vi.x); k++; out[k] = bitcast<u32>(vi.y); k++;
    out[k] = bitcast<u32>(vi.z); k++; out[k] = bitcast<u32>(vi.w); k++;
    out[k] = vu_from_b.x + vu_from_b.y * 2u + vu_from_b.z * 4u + vu_from_b.w * 8u; k++;
    out[k] = bitcast<u32>(i32(mf_flat[2][1] * 4.0)); k++;
    out[k] = bitcast<u32>(i32((mf_diff[0][0] + mf_diff[1][1] + mf_diff[2][0]) * 4.0)); k++;
    out[k] = bitcast<u32>(i32(mf_zero[1][1] * 4.0)); k++;
}
