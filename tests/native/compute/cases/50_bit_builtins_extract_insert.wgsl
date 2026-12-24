// extractBits and insertBits (u32, i32 sign-extending, vectors, and edge counts/offsets)
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let src_u = inp[21];             // 0xdeadbeef
    let src_i = bitcast<i32>(inp[21]);
    let new_u = inp[20];             // 0x12345678
    let new_i = bitcast<i32>(inp[20]);

    // (offset, count) pairs including 0, full 32, boundary 31/1, and offset+count clamped
    let offs = array<u32, 10>(0u, 0u, 0u, 4u, 8u, 16u, 24u, 31u, 32u, 28u);
    let cnts = array<u32, 10>(0u, 32u, 1u, 8u, 12u, 16u, 8u, 1u, 0u, 4u);

    var k: u32 = 0u;
    for (var i = 0u; i < 10u; i++) {
        let o = offs[i] + inp[0]; // prevent constant folding
        let c = cnts[i] + inp[0];
        out[k] = extractBits(src_u, o, c); k++;
        out[k] = bitcast<u32>(extractBits(src_i, o, c)); k++;
        out[k] = insertBits(src_u, new_u, o, c); k++;
        out[k] = bitcast<u32>(insertBits(src_i, new_i, o, c)); k++;
    }

    // Vector forms with runtime offset/count
    let vu = vec3<u32>(inp[20], inp[21], inp[22]);
    let vi = vec3<i32>(bitcast<i32>(inp[20]), bitcast<i32>(inp[21]), bitcast<i32>(inp[3]));
    let eu = extractBits(vu, inp[7], inp[9]);  // off=4, cnt=8
    let ei = extractBits(vi, inp[7], inp[9]);
    let iu = insertBits(vu, vec3<u32>(0xffffffffu, 0u, 0x55u), inp[9], inp[9]); // off=8, cnt=8
    let ii = insertBits(vi, vec3<i32>(-1, 0, 127), inp[11], inp[11]); // off=16, cnt=16

    out[k] = eu.x; k++; out[k] = eu.y; k++; out[k] = eu.z; k++;
    out[k] = bitcast<u32>(ei.x); k++; out[k] = bitcast<u32>(ei.y); k++; out[k] = bitcast<u32>(ei.z); k++;
    out[k] = iu.x; k++; out[k] = iu.y; k++; out[k] = iu.z; k++;
    out[k] = bitcast<u32>(ii.x); k++; out[k] = bitcast<u32>(ii.y); k++; out[k] = bitcast<u32>(ii.z); k++;
}
