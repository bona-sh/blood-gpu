// firstLeadingBit and firstTrailingBit on u32, i32 (signed negative values!), and vectors
// naga 29 gives -1 for firstLeadingBit(0xffffffffu), which is 31.
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let vals = array<u32, 12>(
        inp[0],  // 0
        inp[1],  // 1
        inp[2],  // -1 / 0xffffffff
        inp[3],  // INT_MIN / 0x80000000
        inp[4],  // INT_MAX / 0x7fffffff
        inp[16], // -2 / 0xfffffffe
        inp[17], // -3 / 0xfffffffd
        inp[19], // -16 / 0xfffffff0
        inp[20], // 0x12345678
        inp[21], // 0xdeadbeef
        inp[29], // INT_MIN + 1 / 0x80000001
        inp[31], // 0x00010000
    );

    var k: u32 = 0u;
    for (var i = 0u; i < 12u; i++) {
        let u = vals[i];
        let s = bitcast<i32>(u);
        out[k] = firstLeadingBit(u); k++;
        out[k] = firstTrailingBit(u); k++;
        out[k] = bitcast<u32>(firstLeadingBit(s)); k++;
        out[k] = bitcast<u32>(firstTrailingBit(s)); k++;
    }

    let vu = vec4<u32>(inp[0], inp[1], inp[3], inp[20]);
    let vi = vec4<i32>(bitcast<i32>(inp[0]), bitcast<i32>(inp[2]), bitcast<i32>(inp[16]), bitcast<i32>(inp[3]));
    let flu = firstLeadingBit(vu);
    let ftu = firstTrailingBit(vu);
    let fli = firstLeadingBit(vi);
    let fti = firstTrailingBit(vi);
    out[k] = flu.x; k++; out[k] = flu.y; k++; out[k] = flu.z; k++; out[k] = flu.w; k++;
    out[k] = ftu.x; k++; out[k] = ftu.y; k++; out[k] = ftu.z; k++; out[k] = ftu.w; k++;
    out[k] = bitcast<u32>(fli.x); k++; out[k] = bitcast<u32>(fli.y); k++;
    out[k] = bitcast<u32>(fli.z); k++; out[k] = bitcast<u32>(fli.w); k++;
    out[k] = bitcast<u32>(fti.x); k++; out[k] = bitcast<u32>(fti.y); k++;
    out[k] = bitcast<u32>(fti.z); k++; out[k] = bitcast<u32>(fti.w); k++;
}
