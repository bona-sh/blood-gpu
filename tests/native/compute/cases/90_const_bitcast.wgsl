// Compile-time const bitcast
// naga 29 has no bitcast in constants.
@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

const C_BC_U = bitcast<u32>(1.5f);
const C_BC_F = bitcast<f32>(0x40400000u);

@compute @workgroup_size(1)
fn main() {
    out[0] = C_BC_U + inp[0];
    out[1] = bitcast<u32>(i32(C_BC_F * 16.0));
}
