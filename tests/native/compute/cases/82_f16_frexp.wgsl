// frexp on f16 scalar and vector
// naga 29 gives the exponent of an f16 the type i16, which nothing accepts.
enable f16;

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let x = f16(bitcast<f32>(inp[50])); // 12.5h
    let fr = frexp(x);
    let frv = frexp(vec2<f16>(4.0h, -0.5h));
    out[0] = bitcast<u32>(i32(f32(fr.fract) * 64.0));
    out[1] = bitcast<u32>(fr.exp);
    out[2] = bitcast<u32>(i32(f32(frv.fract.x) * 64.0));
    out[3] = bitcast<u32>(frv.exp.x);
    out[4] = bitcast<u32>(i32(f32(frv.fract.y) * 64.0));
    out[5] = bitcast<u32>(frv.exp.y);
}
