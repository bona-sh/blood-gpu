// texture: 0 2d rgba8unorm 8x8x1 samples=4
// texture: 1 2d rgba8uint 8x8x1 samples=4
// texture: 2 2d rgba16sint 8x8x1 samples=4
// texture: 3 2d depth32float 8x8x1 samples=4
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

@group(1) @binding(0) var color: texture_multisampled_2d<f32>;
@group(1) @binding(1) var ids: texture_multisampled_2d<u32>;
@group(1) @binding(2) var signed_ids: texture_multisampled_2d<i32>;
@group(1) @binding(3) var depth: texture_depth_multisampled_2d;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 4u; i++) {
        let at = vec2(i + 1u, 7u - i);
        for (var s = 0; s < 4; s++) {
            put(textureLoad(color, at, s));
            put(vec4<f32>(textureLoad(ids, vec2<i32>(at), s)));
            put(vec4<f32>(textureLoad(signed_ids, at, u32(s))));
            put(vec4<f32>(textureLoad(depth, at, s), f32(textureNumSamples(depth)), 0.0, 1.0));
        }
    }
}
