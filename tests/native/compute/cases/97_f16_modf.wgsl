// modf on f16 scalar and vector
// naga 29 writes modf of f16 with float, which Metal refuses.
enable f16;

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let x = f16(bitcast<f32>(inp[51])); // -3.75h
    let m0 = modf(x);
    let mv = modf(vec2<f16>(1.5h, -2.25h));
    out[0] = bitcast<u32>(i32(f32(m0.fract) * 16.0));
    out[1] = bitcast<u32>(i32(f32(m0.whole) * 16.0));
    out[2] = bitcast<u32>(i32(f32(mv.fract.x) * 16.0));
    out[3] = bitcast<u32>(i32(f32(mv.whole.x) * 16.0));
    out[4] = bitcast<u32>(i32(f32(mv.fract.y) * 16.0));
    out[5] = bitcast<u32>(i32(f32(mv.whole.y) * 16.0));
}
