// draw: 3
// target: rgba32float
// target: rgba32float
// texture: 0 2d_array rgba8unorm 8x8x4
// texture: 1 cube_array rgba8unorm 8x8x12
// texture: 2 2d_array depth16unorm 8x8x3
// sampler: 3 linear repeat
// sampler: 4 compare=less
// naga 29 lets layers below 0 become the last one; they are clamped to 0.

@vertex
fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
    return vec4(vec2<f32>(vec2(i & 1u, i >> 1u)) * 4.0 - 1.0, 0.0, 1.0);
}

@group(1) @binding(0) var layers: texture_2d_array<f32>;
@group(1) @binding(1) var cubes: texture_cube_array<f32>;
@group(1) @binding(2) var maps: texture_depth_2d_array;
@group(1) @binding(3) var s: sampler;
@group(1) @binding(4) var c: sampler_comparison;

struct Targets {
    @location(0) a: vec4<f32>,
    @location(1) b: vec4<f32>,
}

@fragment
fn fs(@builtin(position) p: vec4<f32>) -> Targets {
    // Layers are clamped to those there are, also below zero.
    let layer = i32(p.y) - 8;
    let uv = p.xy * 0.07;
    return Targets(
        textureSample(layers, s, uv, layer) + textureSampleLevel(layers, s, uv, u32(p.x), 0.0) * 2.0,
        vec4(
            textureSampleLevel(cubes, s, vec3(uv, 0.5), layer, 0.0).xy + textureGather(1, layers, s, uv, layer).zw,
            textureSampleCompareLevel(maps, c, uv, layer, 0.5),
            textureSampleCompare(maps, c, uv, u32(p.y), 0.5),
        ),
    );
}
