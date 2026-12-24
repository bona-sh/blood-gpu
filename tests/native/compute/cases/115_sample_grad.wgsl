// texture: 0 2d rgba8unorm 16x16x1 mips=5
// texture: 1 2d_array rgba8unorm 16x16x3 mips=5
// sampler: 2 linear repeat
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn number(i: u32) -> f32 { return bitcast<f32>(input[i]); }

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

@group(1) @binding(0) var t: texture_2d<f32>;
@group(1) @binding(1) var layers: texture_2d_array<f32>;
@group(1) @binding(2) var s: sampler;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 6u; i++) {
        let uv = vec2<f32>(number(160u + i), number(166u - i)) * 0.31;
        let step = f32(1u << i) / 32.0;
        put(textureSampleGrad(t, s, uv, vec2(step, 0.0), vec2(0.0, step)));
        put(textureSampleGrad(t, s, uv, vec2(step * 0.5, 0.01), vec2(0.0, step), vec2(2, -5)));
        put(textureSampleGrad(layers, s, uv, i, vec2(0.0, step), vec2(step, 0.0)));
        put(textureSampleGrad(layers, s, uv, 1, vec2(step), vec2(-step), vec2(1, 1)));
    }
}
