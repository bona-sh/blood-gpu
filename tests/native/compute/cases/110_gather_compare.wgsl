// texture: 0 2d depth16unorm 16x16x1
// texture: 1 2d_array depth16unorm 8x8x3
// texture: 2 cube depth16unorm 8x8x6
// texture: 3 cube_array depth16unorm 4x4x12
// sampler: 4 compare=less
// sampler: 5 repeat compare=greater-equal
// naga 29 lets a layer below 0 become the last one; it is clamped to 0.
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn number(i: u32) -> f32 { return bitcast<f32>(input[i]); }

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

@group(1) @binding(0) var flat_map: texture_depth_2d;
@group(1) @binding(1) var layers: texture_depth_2d_array;
@group(1) @binding(2) var cube: texture_depth_cube;
@group(1) @binding(3) var cubes: texture_depth_cube_array;
@group(1) @binding(4) var less: sampler_comparison;
@group(1) @binding(5) var above: sampler_comparison;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 6u; i++) {
        let uv = vec2<f32>(number(161u + i), number(168u - i)) * 0.17;
        let depth = f32(i) * 0.15 + 0.1;
        put(textureGatherCompare(flat_map, less, uv, depth));
        put(textureGatherCompare(flat_map, above, uv, depth, vec2(-3, 2)));
        put(textureGatherCompare(layers, less, uv, i, depth));
        put(textureGatherCompare(layers, above, uv, i32(i) - 2, depth, vec2(1, 1)));
        put(textureGatherCompare(cube, less, vec3(uv, 0.5), depth));
        put(textureGatherCompare(cubes, above, vec3(-0.4, uv), i & 1u, depth));
    }
}
