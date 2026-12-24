// texture: 0 cube rgba8unorm 8x8x6 mips=4
// texture: 1 cube_array rgba16float 8x8x12 mips=2
// sampler: 2 linear
// sampler: 3
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

@group(1) @binding(0) var cube: texture_cube<f32>;
@group(1) @binding(1) var cubes: texture_cube_array<f32>;
@group(1) @binding(2) var smooth_clamp: sampler;
@group(1) @binding(3) var nearest: sampler;

@compute @workgroup_size(1)
fn main() {
    for (var z = -1; z <= 1; z++) {
        for (var y = -1; y <= 1; y++) {
            for (var x = -1; x <= 1; x += 2) {
                let d = vec3<f32>(vec3(x, y, z)) + vec3(0.11, 0.23, -0.17);
                put(textureSampleLevel(cube, smooth_clamp, d, 0.0));
                put(textureSampleLevel(cube, nearest, d * 7.0, 2.0));
                put(textureSampleLevel(cubes, smooth_clamp, d, u32(x + 1), 0.6));
            }
        }
    }
}
