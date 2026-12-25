@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
struct mainInput { a: u32 }
struct mainOutput { b: u32 }
fn unpackFloat32(x: u32) -> u32 { return x + 1u; }

@compute @workgroup_size(1)
fn main() {
    let reinterpreted_packed_char4_e0 = input[1];
    let reinterpreted_packed_uchar4_e1 = input[5];
    let varyings = mainInput(reinterpreted_packed_char4_e0);
    let member = mainOutput(reinterpreted_packed_uchar4_e1);
    let d = dot4I8Packed(input[20], input[21]);
    output[0] = unpackFloat32(varyings.a + member.b) + bitcast<u32>(d);
}
