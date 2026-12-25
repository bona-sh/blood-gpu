// Scalar/vector conversions across u32, i32, f32, bool including -0.0 and signed/unsigned wrap
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;
    let u_zero = inp[0];
    let u_one = inp[1];
    let u_max = inp[2];   // 0xffffffff
    let u_msb = inp[3];   // 0x80000000
    let i_min = bitcast<i32>(inp[3]);
    let i_max = bitcast<i32>(inp[4]);
    let i_m1 = bitcast<i32>(inp[2]);

    // i32 <-> u32 reinterpretation conversions
    out[k] = bitcast<u32>(i32(u_max)); k++;
    out[k] = bitcast<u32>(i32(u_msb)); k++;
    out[k] = u32(i_min); k++;
    out[k] = u32(i_m1); k++;

    // Exact int -> f32 bit patterns
    out[k] = bitcast<u32>(f32(u_zero)); k++;
    out[k] = bitcast<u32>(f32(u_msb)); k++;
    out[k] = bitcast<u32>(f32(i_min)); k++;
    out[k] = bitcast<u32>(f32(i_m1)); k++;
    out[k] = bitcast<u32>(f32(0x00ffffffu)); k++;

    // bool conversions including -0.0f -> false
    out[k] = u32(bool(u_zero)); k++;
    out[k] = u32(bool(u_max)); k++;
    out[k] = u32(bool(i_min)); k++;
    out[k] = u32(bool(bitcast<f32>(inp[32]))); k++; // +0.0 -> 0
    out[k] = u32(bool(bitcast<f32>(inp[33]))); k++; // -0.0 -> 0
    out[k] = u32(bool(bitcast<f32>(inp[39]))); k++; // -0.5 -> 1
    out[k] = bitcast<u32>(i32(bool(u_one))); k++;
    out[k] = bitcast<u32>(f32(bool(u_one))); k++;
    out[k] = bitcast<u32>(f32(bool(u_zero))); k++;
    out[k] = bitcast<u32>(f32(i_max - 127)); k++;
}
