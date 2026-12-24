// texture: 0 2d depth16unorm 16x16x1 mips=3
// texture: 1 2d_array depth16unorm 8x8x3
// texture: 2 cube depth16unorm 8x8x6 mips=2
// texture: 3 cube_array depth16unorm 4x4x12
// sampler: 4 repeat
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn number(i: u32) -> f32 { return bitcast<f32>(input[i]); }

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

@group(1) @binding(0) var map: texture_depth_2d;
@group(1) @binding(1) var layers: texture_depth_2d_array;
@group(1) @binding(2) var cube: texture_depth_cube;
@group(1) @binding(3) var cubes: texture_depth_cube_array;
@group(1) @binding(4) var s: sampler;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0; i < 6; i++) {
        let uv = vec2<f32>(number(160u + u32(i)), number(168u - u32(i))) * 0.23;
        put(vec4(
            textureLoad(map, vec2(i, i) % 4, i % 3),
            textureLoad(layers, vec2(i, 7 - i), i % 3, 0),
            textureSampleLevel(map, s, uv, i % 3),
            textureSampleLevel(map, s, uv, 0, vec2(-2, 3)),
        ));
        put(vec4(
            textureSampleLevel(layers, s, uv, 2, 0),
            textureSampleLevel(cube, s, vec3(uv, 1.0), u32(i) & 1u),
            textureSampleLevel(cubes, s, vec3(1.0, uv), i % 2, 0),
            0.0,
        ));
        put(textureGather(map, s, uv));
        put(textureGather(map, s, uv, vec2(1, 0)));
        put(textureGather(layers, s, uv, 1u));
        put(textureGather(cube, s, vec3(uv, 1.0)));
        put(textureGather(cubes, s, vec3(1.0, uv), 1));
    }
}
