// Unsigned u32 division and remainder including division/remainder by 0 (WGSL spec: a/0=a, a%0=0)
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let nums = array<u32, 8>(inp[0], inp[1], inp[2], inp[3], inp[4], inp[8], inp[20], inp[21]);
    let divs = array<u32, 6>(inp[0], inp[1], inp[5], inp[6], inp[8], inp[2]);
    var k: u32 = 0u;

    for (var i = 0u; i < 8u; i++) {
        for (var j = 0u; j < 6u; j++) {
            out[k] = nums[i] / divs[j]; k++;
            out[k] = nums[i] % divs[j]; k++;
        }
    }

    // Vector u32 / and % with lane-wise zero divisors
    let va = vec4<u32>(inp[20], inp[2], inp[3], 42u);
    let vb = vec4<u32>(inp[0], inp[8], inp[0], inp[6]);
    let vq = va / vb;
    let vr = va % vb;
    out[k] = vq.x; k++; out[k] = vq.y; k++; out[k] = vq.z; k++; out[k] = vq.w; k++;
    out[k] = vr.x; k++; out[k] = vr.y; k++; out[k] = vr.z; k++; out[k] = vr.w; k++;
}
