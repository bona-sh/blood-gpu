// draw: 3
// target: rgba32float
// texture: 0 2d depth16unorm 16x16x1 mips=5
// texture: 1 2d_array depth16unorm 16x16x3 mips=5
// texture: 2 cube depth16unorm 16x16x6 mips=5
// sampler: 3 linear repeat compare=less
// naga 29 leaves the level to the derivatives; it is always 0.

@vertex
fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
    return vec4(vec2<f32>(vec2(i & 1u, i >> 1u)) * 4.0 - 1.0, 0.0, 1.0);
}

@group(1) @binding(0) var map: texture_depth_2d;
@group(1) @binding(1) var layers: texture_depth_2d_array;
@group(1) @binding(2) var cube: texture_depth_cube;
@group(1) @binding(3) var s: sampler_comparison;

@fragment
fn fs(@builtin(position) p: vec4<f32>) -> @location(0) vec4<f32> {
    // The coordinates change by several texels from pixel to pixel; still only level 0 may be read.
    let uv = p.xy * vec2(0.4, 0.55);
    return vec4(
        textureSampleCompareLevel(map, s, uv, 0.5),
        textureSampleCompareLevel(map, s, uv, 0.5, vec2(1, 1)),
        textureSampleCompareLevel(layers, s, uv, 1, 0.4),
        textureSampleCompareLevel(cube, s, vec3(fract(uv) - 0.5, 0.6), 0.5),
    );
}
