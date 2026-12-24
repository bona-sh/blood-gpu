// Core WGSL integer 4x8 pack/unpack built-ins: pack4xI8, pack4xU8, pack4xI8Clamp, pack4xU8Clamp, unpack4xI8, unpack4xU8
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    var k: u32 = 0u;

    let vi0 = vec4<i32>(0, 127, -128, -1);
    let vi1 = vec4<i32>(300, -300, 128, -129);
    let vi2 = vec4<i32>(bitcast<i32>(inp[20]), bitcast<i32>(inp[3]), bitcast<i32>(inp[4]), -42);

    let vu0 = vec4<u32>(0u, 1u, 128u, 255u);
    let vu1 = vec4<u32>(256u, 300u, 0xffffffffu, 0x1234u);

    out[k] = pack4xI8(vi0); k++;
    out[k] = pack4xI8(vi1); k++;
    out[k] = pack4xI8(vi2); k++;
    out[k] = pack4xI8Clamp(vi0); k++;
    out[k] = pack4xI8Clamp(vi1); k++;
    out[k] = pack4xI8Clamp(vi2); k++;

    out[k] = pack4xU8(vu0); k++;
    out[k] = pack4xU8(vu1); k++;
    out[k] = pack4xU8Clamp(vu0); k++;
    out[k] = pack4xU8Clamp(vu1); k++;

    let raw = array<u32, 4>(0x007f80ffu, inp[20], inp[21], inp[28]);
    for (var i = 0u; i < 4u; i++) {
        let ui = unpack4xI8(raw[i]);
        let uu = unpack4xU8(raw[i]);
        out[k] = bitcast<u32>(ui.x); k++; out[k] = bitcast<u32>(ui.y); k++;
        out[k] = bitcast<u32>(ui.z); k++; out[k] = bitcast<u32>(ui.w); k++;
        out[k] = uu.x; k++; out[k] = uu.y; k++; out[k] = uu.z; k++; out[k] = uu.w; k++;
    }
}
