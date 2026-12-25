// texture: 0 3d rgba8unorm 8x4x6 mips=3
// texture: 1 3d r32float 4x4x4
// texture: 2 3d rgba16uint 4x4x4
// sampler: 3 linear mirror
// sampler: 4
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn number(i: u32) -> f32 { return bitcast<f32>(input[i]); }

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

@group(1) @binding(0) var color: texture_3d<f32>;
@group(1) @binding(1) var field: texture_3d<f32>;
@group(1) @binding(2) var whole: texture_3d<u32>;
@group(1) @binding(3) var smooth_mirror: sampler;
@group(1) @binding(4) var nearest: sampler;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 6u; i++) {
        let p = vec3<f32>(number(159u + i), number(163u - i), number(165u + i)) * 0.27;
        put(textureSampleLevel(color, smooth_mirror, p, f32(i) * 0.3));
        put(textureSampleLevel(field, nearest, p, 0.0));
        put(textureLoad(color, vec3<u32>(i % 4u, i % 2u, i % 3u), 1));
        put(vec4<f32>(textureLoad(whole, vec3<i32>(vec3<u32>(i, i * 2u, i * 3u) % 4u), 0)));
    }
}
