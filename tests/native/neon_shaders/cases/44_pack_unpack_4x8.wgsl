// pack4x8snorm, pack4x8unorm, unpack4x8snorm, unpack4x8unorm
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

fn rf(i: u32) -> f32 {
    return bitcast<f32>(inp[i]);
}

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;

    // Exact endpoints and out-of-range clamping for pack4x8snorm / pack4x8unorm
    let v0 = vec4<f32>(rf(32u), rf(34u), rf(35u), rf(38u)); // 0, 1, -1, 0.5
    let v1 = vec4<f32>(rf(36u), rf(37u), rf(40u), rf(41u)); // 2, -2, 0.25, -0.25
    let v2 = vec4<f32>(rf(33u), rf(39u), rf(42u), rf(43u)); // -0, -0.5, 1.5, -1.5

    let ps0 = pack4x8snorm(v0);
    let ps1 = pack4x8snorm(v1);
    let ps2 = pack4x8snorm(v2);
    let pu0 = pack4x8unorm(v0);
    let pu1 = pack4x8unorm(v1);
    let pu2 = pack4x8unorm(v2);

    out[k] = ps0; k++; out[k] = ps1; k++; out[k] = ps2; k++;
    out[k] = pu0; k++; out[k] = pu1; k++; out[k] = pu2; k++;

    // Unpack exact boundary bytes (0x00, 0x7f, 0x80, 0x81, 0xff)
    let raw_s = array<u32, 3>(0x80817f00u, 0xff40c020u, ps0);
    for (var i = 0u; i < 3u; i++) {
        let us = unpack4x8snorm(raw_s[i]);
        let uu = unpack4x8unorm(raw_s[i]);
        out[k] = bitcast<u32>(i32(round(us.x * 1000.0))); k++;
        out[k] = bitcast<u32>(i32(round(us.y * 1000.0))); k++;
        out[k] = bitcast<u32>(i32(round(us.z * 1000.0))); k++;
        out[k] = bitcast<u32>(i32(round(us.w * 1000.0))); k++;
        out[k] = bitcast<u32>(i32(round(uu.x * 1000.0))); k++;
        out[k] = bitcast<u32>(i32(round(uu.y * 1000.0))); k++;
        out[k] = bitcast<u32>(i32(round(uu.z * 1000.0))); k++;
        out[k] = bitcast<u32>(i32(round(uu.w * 1000.0))); k++;
    }
}
