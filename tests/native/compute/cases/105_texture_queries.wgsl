// texture: 0 1d rgba8unorm 16x1x1
// texture: 1 2d rgba8unorm 16x8x1 mips=4
// texture: 2 2d_array rgba8unorm 8x4x5 mips=2
// texture: 3 cube rgba8unorm 8x8x6 mips=3
// texture: 4 cube_array rgba8unorm 4x4x12 mips=2
// texture: 5 3d rgba8unorm 8x4x6 mips=2
// texture: 6 2d rgba8unorm 8x4x1 samples=4
// texture: 7 2d_array depth16unorm 8x8x3 mips=2
// texture: 8 3d rgba16float 5x6x7 write
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<u32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = v[i]; }
    next += 4u;
}

@group(1) @binding(0) var t1d: texture_1d<f32>;
@group(1) @binding(1) var t2d: texture_2d<f32>;
@group(1) @binding(2) var t2da: texture_2d_array<f32>;
@group(1) @binding(3) var tcube: texture_cube<f32>;
@group(1) @binding(4) var tcubea: texture_cube_array<f32>;
@group(1) @binding(5) var t3d: texture_3d<f32>;
@group(1) @binding(6) var tms: texture_multisampled_2d<f32>;
@group(1) @binding(7) var tdepth: texture_depth_2d_array;
@group(1) @binding(8) var tstore: texture_storage_3d<rgba16float, write>;

@compute @workgroup_size(1)
fn main() {
    let level = input[65];
    put(vec4<u32>(textureDimensions(t1d), textureNumLevels(t1d), 0u, 1u));
    put(vec4<u32>(textureDimensions(t2d), textureDimensions(t2d, level)));
    put(vec4<u32>(textureDimensions(t2d, 3), textureNumLevels(t2d), 0u));
    put(vec4<u32>(textureDimensions(t2da), textureNumLayers(t2da), textureNumLevels(t2da)));
    put(vec4<u32>(textureDimensions(t2da, level), 0u, 1u));
    put(vec4<u32>(textureDimensions(tcube), textureDimensions(tcube, 2)));
    put(vec4<u32>(textureNumLevels(tcube), textureNumLayers(tcubea), textureNumLevels(tcubea), 0u));
    put(vec4<u32>(textureDimensions(tcubea), textureDimensions(tcubea, level)));
    put(vec4<u32>(textureDimensions(t3d), textureNumLevels(t3d)));
    put(vec4<u32>(textureDimensions(t3d, 1), 0u));
    put(vec4<u32>(textureDimensions(tms), textureNumSamples(tms), 0u));
    put(vec4<u32>(textureDimensions(tdepth, 1), textureNumLayers(tdepth), textureNumLevels(tdepth)));
    put(vec4<u32>(textureDimensions(tstore), 0u));
}
