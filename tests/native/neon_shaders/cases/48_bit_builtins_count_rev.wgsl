// Bit built-ins: countLeadingZeros, countTrailingZeros, countOneBits, reverseBits (scalar & vector, u32 & i32)
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let vals = array<u32, 10>(
        inp[0],  // 0
        inp[1],  // 1
        inp[2],  // 0xffffffff
        inp[3],  // 0x80000000
        inp[4],  // 0x7fffffff
        inp[20], // 0x12345678
        inp[21], // 0xdeadbeef
        inp[22], // 0x55555555
        inp[24], // 0x0000ffff
        inp[31], // 0x00010000
    );

    var k: u32 = 0u;
    for (var i = 0u; i < 10u; i++) {
        let u = vals[i];
        let s = bitcast<i32>(u);
        out[k] = countLeadingZeros(u); k++;
        out[k] = countTrailingZeros(u); k++;
        out[k] = countOneBits(u); k++;
        out[k] = reverseBits(u); k++;
        out[k] = bitcast<u32>(countLeadingZeros(s)); k++;
        out[k] = bitcast<u32>(countTrailingZeros(s)); k++;
        out[k] = bitcast<u32>(countOneBits(s)); k++;
        out[k] = bitcast<u32>(reverseBits(s)); k++;
    }

    // Vector forms
    let vu = vec4<u32>(inp[0], inp[1], inp[3], inp[20]);
    let vi = vec3<i32>(bitcast<i32>(inp[0]), bitcast<i32>(inp[2]), bitcast<i32>(inp[31]));
    let clz_v = countLeadingZeros(vu);
    let ctz_v = countTrailingZeros(vu);
    let cob_v = countOneBits(vi);
    let rev_v = reverseBits(vi);
    out[k] = clz_v.x; k++; out[k] = clz_v.y; k++; out[k] = clz_v.z; k++; out[k] = clz_v.w; k++;
    out[k] = ctz_v.x; k++; out[k] = ctz_v.y; k++; out[k] = ctz_v.z; k++; out[k] = ctz_v.w; k++;
    out[k] = bitcast<u32>(cob_v.x); k++; out[k] = bitcast<u32>(cob_v.y); k++; out[k] = bitcast<u32>(cob_v.z); k++;
    out[k] = bitcast<u32>(rev_v.x); k++; out[k] = bitcast<u32>(rev_v.y); k++; out[k] = bitcast<u32>(rev_v.z); k++;
}
