// texture: 0 2d rgba8uint 8x8x1
// texture: 1 2d_array rgba16sint 8x8x3
// texture: 2 cube r32uint 4x4x6
// sampler: 3 repeat
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<u32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = v[i]; }
    next += 4u;
}

@group(1) @binding(0) var t: texture_2d<u32>;
@group(1) @binding(1) var layers: texture_2d_array<i32>;
@group(1) @binding(2) var cube: texture_cube<u32>;
@group(1) @binding(3) var s: sampler;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 6u; i++) {
        let uv = vec2<f32>(f32(i) - 1.5, 2.25 - f32(i)) * 0.23;
        put(textureGather(0, t, s, uv));
        put(textureGather(3, t, s, uv, vec2(2, -1)));
        put(bitcast<vec4<u32>>(textureGather(1, layers, s, uv, i % 3u)));
        put(textureGather(0, cube, s, vec3(uv, 0.6)));
    }
}
