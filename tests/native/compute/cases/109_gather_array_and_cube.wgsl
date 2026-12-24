// texture: 0 2d_array rgba8unorm 8x8x4
// texture: 1 cube rgba8unorm 8x8x6
// texture: 2 cube_array rgba8unorm 4x4x12
// sampler: 3 linear repeat
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

@group(1) @binding(0) var layers: texture_2d_array<f32>;
@group(1) @binding(1) var cube: texture_cube<f32>;
@group(1) @binding(2) var cubes: texture_cube_array<f32>;
@group(1) @binding(3) var s: sampler;

@compute @workgroup_size(1)
fn main() {
    var directions = array<vec3<f32>, 6>(
        vec3(1.0, 0.3, -0.2), vec3(-1.0, 0.1, 0.4), vec3(0.2, 1.0, 0.3),
        vec3(0.3, -1.0, -0.2), vec3(-0.4, 0.3, 1.0), vec3(0.1, 0.6, -1.0),
    );
    for (var i = 0; i < 6; i++) {
        put(textureGather(0, layers, s, directions[i].xy, i));
        put(textureGather(1, cube, s, directions[i]));
        put(textureGather(2, cubes, s, directions[i], i % 2));
        put(textureGather(3, cubes, s, directions[i].zxy, u32(i) % 3u));
    }
}
