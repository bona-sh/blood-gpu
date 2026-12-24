// draw: 3
// target: rgba32float
// texture: 0 2d depth16unorm 16x16x1 mips=5
// texture: 1 2d_array depth16unorm 16x16x3 mips=5
// texture: 2 cube depth16unorm 8x8x6 mips=4
// texture: 3 cube_array depth16unorm 8x8x12 mips=4
// sampler: 4 linear repeat compare=less
// sampler: 5 repeat

@vertex
fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
    return vec4(vec2<f32>(vec2(i & 1u, i >> 1u)) * 4.0 - 1.0, 0.0, 1.0);
}

@group(1) @binding(0) var map: texture_depth_2d;
@group(1) @binding(1) var layers: texture_depth_2d_array;
@group(1) @binding(2) var cube: texture_depth_cube;
@group(1) @binding(3) var cubes: texture_depth_cube_array;
@group(1) @binding(4) var s: sampler_comparison;
@group(1) @binding(5) var plain: sampler;

@fragment
fn fs(@builtin(position) p: vec4<f32>) -> @location(0) vec4<f32> {
    let uv = p.xy * 0.11;
    return vec4(
        textureSampleCompare(map, s, uv, 0.5) + 2.0 * textureSampleCompare(map, s, uv, 0.3, vec2(1, 2)),
        textureSampleCompare(layers, s, uv, 1, 0.5) + 2.0 * textureSampleCompare(layers, s, uv, 2u, 0.6, vec2(0, 3)),
        textureSampleCompare(cube, s, vec3(uv, 1.0), 0.5) + 2.0 * textureSampleCompare(cubes, s, vec3(1.0, uv), 1, 0.5),
        textureSample(map, plain, uv) + 2.0 * textureSample(layers, plain, uv, 1) + 4.0 * textureSample(cube, plain, vec3(uv, 1.0)),
    );
}
