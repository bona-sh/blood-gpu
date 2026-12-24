// select(f, t, cond) for scalar bool and component-wise vecN<bool> across u32, i32, f32, bool
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let c_false = inp[0] != 0u;
    let c_true = inp[1] != 0u;
    var k: u32 = 0u;

    // Scalar condition on scalars
    out[k] = select(111u, 222u, c_false); k++;
    out[k] = select(111u, 222u, c_true); k++;
    out[k] = bitcast<u32>(select(-10, 20, c_false)); k++;
    out[k] = bitcast<u32>(select(-10, 20, c_true)); k++;
    out[k] = bitcast<u32>(i32(select(-2.5, 7.5, c_false) * 4.0)); k++;
    out[k] = bitcast<u32>(i32(select(-2.5, 7.5, c_true) * 4.0)); k++;
    out[k] = select(0u, 1u, select(true, false, c_true)); k++;
    out[k] = select(0u, 1u, select(true, false, c_false)); k++;

    // Scalar condition on vectors
    let u0 = vec4<u32>(1u, 2u, 3u, 4u);
    let u1 = vec4<u32>(10u, 20u, 30u, 40u);
    let su_f = select(u0, u1, c_false);
    let su_t = select(u0, u1, c_true);
    out[k] = su_f.x + su_f.y * 10u + su_f.z * 100u + su_f.w * 1000u; k++;
    out[k] = su_t.x + su_t.y * 10u + su_t.z * 100u + su_t.w * 1000u; k++;

    // Vector condition on vec2/vec3/vec4 of u32, i32, f32, bool
    let cv4 = vec4<bool>(c_true, c_false, c_true, c_false);
    let vu = select(u0, u1, cv4);
    out[k] = vu.x; k++; out[k] = vu.y; k++; out[k] = vu.z; k++; out[k] = vu.w; k++;

    let cv3 = vec3<bool>(c_false, c_true, c_true);
    let vi = select(vec3<i32>(-1, -2, -3), vec3<i32>(10, 20, 30), cv3);
    out[k] = bitcast<u32>(vi.x); k++; out[k] = bitcast<u32>(vi.y); k++; out[k] = bitcast<u32>(vi.z); k++;

    let cv2 = vec2<bool>(c_true, c_false);
    let vf = select(vec2<f32>(-1.5, 3.25), vec2<f32>(9.5, -4.75), cv2);
    out[k] = bitcast<u32>(i32(vf.x * 4.0)); k++;
    out[k] = bitcast<u32>(i32(vf.y * 4.0)); k++;

    let vb = select(vec4<bool>(true, true, false, false), vec4<bool>(false, true, true, false), cv4);
    out[k] = select(0u, 1u, vb.x) | select(0u, 2u, vb.y) | select(0u, 4u, vb.z) | select(0u, 8u, vb.w); k++;
}
