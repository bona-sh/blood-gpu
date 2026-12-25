// texture: 0 2d r8unorm 4x4x1
// texture: 1 2d rgba8snorm 4x4x1
// texture: 2 2d rgba16float 4x4x1
// texture: 3 2d rg32float 4x4x1
// texture: 4 2d rgb10a2unorm 4x4x1
// texture: 5 2d rgba8unorm-srgb 4x4x1
// texture: 6 2d bgra8unorm 4x4x1
// texture: 7 2d rgba32float 4x4x1
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

@group(1) @binding(0) var t0: texture_2d<f32>;
@group(1) @binding(1) var t1: texture_2d<f32>;
@group(1) @binding(2) var t2: texture_2d<f32>;
@group(1) @binding(3) var t3: texture_2d<f32>;
@group(1) @binding(4) var t4: texture_2d<f32>;
@group(1) @binding(5) var t5: texture_2d<f32>;
@group(1) @binding(6) var t6: texture_2d<f32>;
@group(1) @binding(7) var t7: texture_2d<f32>;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0; i < 4; i++) {
        let at = vec2<i32>(3 - i, i);
        put(textureLoad(t0, at, 0));
        put(textureLoad(t1, at, 0));
        put(textureLoad(t2, at, 0));
        put(textureLoad(t3, at, 0));
        put(textureLoad(t4, at, 0));
        put(textureLoad(t5, at, 0));
        put(textureLoad(t6, at, 0));
        put(textureLoad(t7, at, 0));
    }
}
