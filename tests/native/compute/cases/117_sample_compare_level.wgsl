// texture: 0 2d depth16unorm 16x16x1
// texture: 1 2d_array depth16unorm 8x8x3
// texture: 2 cube depth16unorm 8x8x6
// texture: 3 cube_array depth16unorm 4x4x12
// sampler: 4 linear compare=less-equal
// sampler: 5 repeat compare=greater
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn number(i: u32) -> f32 { return bitcast<f32>(input[i]); }

fn put(v: f32) {
    output[next] = bitcast<u32>(v);
    next++;
}

@group(1) @binding(0) var flat_map: texture_depth_2d;
@group(1) @binding(1) var layers: texture_depth_2d_array;
@group(1) @binding(2) var cube: texture_depth_cube;
@group(1) @binding(3) var cubes: texture_depth_cube_array;
@group(1) @binding(4) var soft: sampler_comparison;
@group(1) @binding(5) var hard: sampler_comparison;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 8u; i++) {
        let uv = vec2<f32>(number(161u + i), number(168u - i)) * 0.17;
        let depth = f32(i) * 0.1 + 0.15;
        put(textureSampleCompareLevel(flat_map, soft, uv, depth));
        put(textureSampleCompareLevel(flat_map, hard, uv, depth, vec2(-3, 2)));
        put(textureSampleCompareLevel(layers, soft, uv, i % 3u, depth));
        put(textureSampleCompareLevel(layers, hard, uv, 1, depth, vec2(1, 1)));
        put(textureSampleCompareLevel(cube, soft, vec3(uv, 0.5), depth));
        put(textureSampleCompareLevel(cubes, hard, vec3(-0.4, uv), i & 1u, depth));
    }
}
