// Bitcast between vec2<f16> and u32, and vec4<f16> and vec2<u32>
// naga 29 gives bitcast the shape of its operand, so it refuses vec2<f16> to u32.
enable f16;

@group(0) @binding(0) var<storage, read> inp: array<u32>;
@group(0) @binding(1) var<storage, read_write> out: array<u32>;

@compute @workgroup_size(1)
fn main() {
    let v2 = vec2<f16>(1.5h, -2.25h);
    let b2: u32 = bitcast<u32>(v2);
    let rt2: vec2<f16> = bitcast<vec2<f16>>(b2);

    let v4 = vec4<f16>(0.5h, -1.0h, 4.0h, -0.25h);
    let b4: vec2<u32> = bitcast<vec2<u32>>(v4);
    let rt4: vec4<f16> = bitcast<vec4<f16>>(b4);

    out[0] = b2;
    out[1] = b4.x;
    out[2] = b4.y;
    out[3] = bitcast<u32>(i32(f32(rt2.x) * 16.0));
    out[4] = bitcast<u32>(i32(f32(rt2.y) * 16.0));
    out[5] = bitcast<u32>(i32(f32(rt4.x) * 16.0));
    out[6] = bitcast<u32>(i32(f32(rt4.w) * 16.0));
    out[7] = inp[0];
}
