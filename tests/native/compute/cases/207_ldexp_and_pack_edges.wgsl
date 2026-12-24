@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn number(i: u32) -> f32 { return bitcast<f32>(input[i]); }

fn put(v: u32) {
    output[next] = v;
    next++;
}

@compute @workgroup_size(1)
fn main() {
    let one = number(34u);
    put(bitcast<u32>(ldexp(one, 127)));
    put(bitcast<u32>(ldexp(one, -126)));
    put(bitcast<u32>(ldexp(one * 1.5, i32(input[70]))));
    put(pack4x8unorm(vec4(-1.0, 0.5, 2.0, 0.2) * one));
    put(pack4x8snorm(vec4(-2.0, 0.5, 2.0, -0.2) * one));
    put(pack2x16unorm(vec2(0.5, 3.0) * one));
    put(pack2x16snorm(vec2(-0.5, -3.0) * one));
    put(pack2x16float(vec2(0.1, -65504.0) * one));
    put(pack4xU8Clamp(vec4(300u, 1u, 255u, 256u) * input[65]));
    put(pack4xI8Clamp(vec4(-300, 1, 127, 128) * i32(input[65])));
    put(pack4xU8(vec4(300u, 1u, 255u, 256u) * input[65]));
    put(bitcast<u32>(unpack4xI8(input[21])[1]));
}
