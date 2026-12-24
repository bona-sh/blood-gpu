// texture: 0 2d rgba8unorm 16x8x1 mips=4
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

@group(1) @binding(0) var t: texture_2d<f32>;

@compute @workgroup_size(1)
fn main() {
    for (var level = 0; level < 4; level++) {
        let size = textureDimensions(t, level);
        put(vec4<f32>(vec2<f32>(size), 0.0, 1.0));
        put(textureLoad(t, vec2<i32>(0, 0), level));
        put(textureLoad(t, vec2<u32>(size - 1u), level));
        put(textureLoad(t, vec2<i32>(size / 2u), u32(level)));
    }
}
