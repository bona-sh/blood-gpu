// texture: 0 2d rgba8unorm 16x16x1 mips=3
// sampler: 1 repeat
// sampler: 2 linear
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn number(i: u32) -> f32 { return bitcast<f32>(input[i]); }

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

@group(1) @binding(0) var t: texture_2d<f32>;
@group(1) @binding(1) var wrap: sampler;
@group(1) @binding(2) var clamped: sampler;

@compute @workgroup_size(1)
fn main() {
    const last = 3;
    for (var i = 0u; i < 6u; i++) {
        let uv = vec2<f32>(number(150u + i), number(170u - i)) * 0.43;
        put(textureGather(0, t, wrap, uv));
        put(textureGather(1u, t, wrap, uv));
        put(textureGather(2, t, clamped, uv));
        put(textureGather(last, t, clamped, uv));
    }
}
