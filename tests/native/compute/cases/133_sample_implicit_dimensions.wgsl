// draw: 3
// target: rgba32float
// target: rgba32float
// target: rgba32float
// target: rgba32float
// texture: 0 2d_array rgba8unorm 16x16x3 mips=5
// texture: 1 3d rgba8unorm 8x8x8 mips=4
// texture: 2 cube rgba8unorm 16x16x6 mips=5
// texture: 3 cube_array rgba8unorm 8x8x12 mips=4
// sampler: 4 linear repeat

@vertex
fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
    return vec4(vec2<f32>(vec2(i & 1u, i >> 1u)) * 4.0 - 1.0, 0.0, 1.0);
}

@group(1) @binding(0) var layers: texture_2d_array<f32>;
@group(1) @binding(1) var solid: texture_3d<f32>;
@group(1) @binding(2) var cube: texture_cube<f32>;
@group(1) @binding(3) var cubes: texture_cube_array<f32>;
@group(1) @binding(4) var s: sampler;

struct Targets {
    @location(0) a: vec4<f32>,
    @location(1) b: vec4<f32>,
    @location(2) c: vec4<f32>,
    @location(3) d: vec4<f32>,
}

@fragment
fn fs(@builtin(position) p: vec4<f32>) -> Targets {
    let uv = p.xy * 0.13;
    let layer = i32(p.y) / 6;
    var t: Targets;
    t.a = textureSample(layers, s, uv, layer) + textureSampleBias(layers, s, uv, layer, 1.0, vec2(1, 2));
    t.b = textureSample(solid, s, vec3(uv, p.x * 0.02)) + textureSample(solid, s, vec3(uv, 0.3), vec3(1, -1, 2));
    t.c = textureSample(cube, s, vec3(uv - 1.0, 0.8)) + textureSampleBias(cube, s, vec3(0.7, uv - 1.0), 0.5);
    t.d = textureSample(cubes, s, vec3(uv - 1.0, -0.8), u32(layer) & 1u) + textureSampleBias(cubes, s, vec3(-0.7, uv - 1.0), 1, -0.5);
    return t;
}
