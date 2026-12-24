// Float-to-int conversions: in-range truncation, exact boundaries, and out-of-range saturation
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    // Test floats from inp[32..62]:
    // 32: +0.0, 33: -0.0, 34: 1.0, 35: -1.0, 38: 0.5, 39: -0.5, 42: 1.5, 43: -1.5,
    // 50: 12.5, 51: -3.75, 55: 65536.0, 56: 2^31, 57: -2^31, 58: 2^32,
    // 59: 1e20, 60: -1e20, 61: +inf, 62: -inf
    let indices = array<u32, 18>(
        32u, 33u, 34u, 35u, 38u, 39u, 42u, 43u, 50u,
        51u, 55u, 56u, 57u, 58u, 59u, 60u, 61u, 62u,
    );
    var k: u32 = 0u;
    for (var i = 0u; i < 18u; i++) {
        let f = bitcast<f32>(inp[indices[i]]);
        out[k] = bitcast<u32>(i32(f)); k++;
        out[k] = u32(f); k++;
    }

    // Vector f32 -> vec4<i32> and vec4<u32> with out-of-range lanes
    let vf = vec4<f32>(
        bitcast<f32>(inp[59]), // 1e20
        bitcast<f32>(inp[60]), // -1e20
        bitcast<f32>(inp[56]), // 2^31
        bitcast<f32>(inp[51]), // -3.75
    );
    let vi = vec4<i32>(vf);
    let vu = vec4<u32>(vf);
    out[k] = bitcast<u32>(vi.x); k++; out[k] = bitcast<u32>(vi.y); k++;
    out[k] = bitcast<u32>(vi.z); k++; out[k] = bitcast<u32>(vi.w); k++;
    out[k] = vu.x; k++; out[k] = vu.y; k++; out[k] = vu.z; k++; out[k] = vu.w; k++;
}
