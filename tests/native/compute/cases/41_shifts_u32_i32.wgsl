// Left and right shifts on u32, i32 (arithmetic right shift), vectors, and counts >= 32 (masked mod 32)
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let counts = array<u32, 9>(
        inp[0],  // 0
        inp[1],  // 1
        inp[8],  // 7
        inp[11], // 16
        inp[12], // 31
        inp[13], // 32 (mod 32 -> 0)
        inp[14], // 33 (mod 32 -> 1)
        inp[15], // 63 (mod 32 -> 31)
        inp[2],  // 0xffffffff (mod 32 -> 31)
    );
    let uval = inp[21];             // 0xdeadbeef
    let ival = bitcast<i32>(inp[3]); // 0x80000000 (negative)
    let ival2 = bitcast<i32>(inp[20]); // 0x12345678 (positive)

    var k: u32 = 0u;
    for (var i = 0u; i < 9u; i++) {
        let s = counts[i];
        out[k] = uval << s; k++;
        out[k] = uval >> s; k++;
        out[k] = bitcast<u32>(ival << s); k++;
        out[k] = bitcast<u32>(ival >> s); k++;
        out[k] = bitcast<u32>(ival2 >> s); k++;
    }

    // Vector shifts including >= 32 counts
    let vu = vec4<u32>(inp[20], inp[21], inp[3], inp[2]);
    let vi = vec4<i32>(bitcast<i32>(inp[3]), -17, 17, bitcast<i32>(inp[4]));
    let vs = vec4<u32>(inp[0], inp[8], inp[13], inp[14]); // 0, 7, 32, 33
    let vul = vu << vs;
    let vur = vu >> vs;
    let vir = vi >> vs;
    out[k] = vul.x; k++; out[k] = vul.y; k++; out[k] = vul.z; k++; out[k] = vul.w; k++;
    out[k] = vur.x; k++; out[k] = vur.y; k++; out[k] = vur.z; k++; out[k] = vur.w; k++;
    out[k] = bitcast<u32>(vir.x); k++; out[k] = bitcast<u32>(vir.y); k++;
    out[k] = bitcast<u32>(vir.z); k++; out[k] = bitcast<u32>(vir.w); k++;

    // Compound <<= and >>=
    var cu = inp[20];
    cu <<= inp[14]; // 33 -> 1
    var ci = bitcast<i32>(inp[3]);
    ci >>= inp[15]; // 63 -> 31 -> -1
    out[k] = cu; k++;
    out[k] = bitcast<u32>(ci); k++;
}
