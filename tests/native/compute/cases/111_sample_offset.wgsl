// texture: 0 2d rgba8unorm 16x16x1 mips=2
// texture: 1 2d_array rgba8unorm 8x8x4
// texture: 2 3d rgba8unorm 8x8x8
// sampler: 3 linear repeat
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
@group(1) @binding(2) var solid: texture_3d<f32>;
@group(1) @binding(3) var s: sampler;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 6u; i++) {
        let uv = vec2<f32>(number(160u + i), number(166u - i)) * 0.31;
        put(textureSampleLevel(t, s, uv, 0.5, vec2(4, -3)));
        put(textureSampleLevel(layers, s, uv, i, 0.0, vec2(-8, 7)));
        put(textureSampleLevel(solid, s, vec3(uv, 0.4), 0.0, vec3(1, -2, 3)));
    }
}
