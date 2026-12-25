// Signed i32 division and remainder with 0 and INT_MIN / -1 (WGSL spec: a/0=a, a%0=0, INT_MIN/-1=INT_MIN, INT_MIN%-1=0)
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let nums = array<i32, 8>(
        bitcast<i32>(inp[0]),  // 0
        bitcast<i32>(inp[1]),  // 1
        bitcast<i32>(inp[2]),  // -1
        bitcast<i32>(inp[3]),  // INT_MIN
        bitcast<i32>(inp[4]),  // INT_MAX
        bitcast<i32>(inp[8]),  // 7
        bitcast<i32>(inp[18]), // -7
        bitcast<i32>(inp[29]), // INT_MIN + 1
    );
    let divs = array<i32, 6>(
        bitcast<i32>(inp[0]),  // 0
        bitcast<i32>(inp[1]),  // 1
        bitcast<i32>(inp[2]),  // -1
        bitcast<i32>(inp[6]),  // 3
        bitcast<i32>(inp[17]), // -3
        bitcast<i32>(inp[3]),  // INT_MIN
    );

    var k: u32 = 0u;
    for (var i = 0u; i < 8u; i++) {
        for (var j = 0u; j < 6u; j++) {
            out[k] = bitcast<u32>(nums[i] / divs[j]); k++;
            out[k] = bitcast<u32>(nums[i] % divs[j]); k++;
        }
    }

    // Vector i32 / and % with 0 and INT_MIN / -1 lanes
    let va = vec4<i32>(bitcast<i32>(inp[3]), bitcast<i32>(inp[18]), 17, bitcast<i32>(inp[3]));
    let vb = vec4<i32>(bitcast<i32>(inp[2]), bitcast<i32>(inp[0]), bitcast<i32>(inp[17]), bitcast<i32>(inp[0]));
    let vq = va / vb;
    let vr = va % vb;
    out[k] = bitcast<u32>(vq.x); k++; out[k] = bitcast<u32>(vq.y); k++;
    out[k] = bitcast<u32>(vq.z); k++; out[k] = bitcast<u32>(vq.w); k++;
    out[k] = bitcast<u32>(vr.x); k++; out[k] = bitcast<u32>(vr.y); k++;
    out[k] = bitcast<u32>(vr.z); k++; out[k] = bitcast<u32>(vr.w); k++;
}
