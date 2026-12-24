// texture: 0 2d rgba8unorm 8x8x1 write
// texture: 1 2d rgba8snorm 8x8x1 write
// texture: 2 2d rgba16float 8x8x1 write
// texture: 3 2d r32float 8x8x1 write
// texture: 4 2d rg32float 8x8x1 write
// texture: 5 2d rgba32float 8x8x1 write
// texture: 6 2d bgra8unorm 8x8x1 write
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

@group(1) @binding(0) var t0: texture_storage_2d<rgba8unorm, write>;
@group(1) @binding(1) var t1: texture_storage_2d<rgba8snorm, write>;
@group(1) @binding(2) var t2: texture_storage_2d<rgba16float, write>;
@group(1) @binding(3) var t3: texture_storage_2d<r32float, write>;
@group(1) @binding(4) var t4: texture_storage_2d<rg32float, write>;
@group(1) @binding(5) var t5: texture_storage_2d<rgba32float, write>;
@group(1) @binding(6) var t6: texture_storage_2d<bgra8unorm, write>;

@compute @workgroup_size(8, 8)
fn main(@builtin(global_invocation_id) id: vec3<u32>) {
    let v = vec4<f32>(vec2<f32>(id.xy), f32(id.x * id.y), 6.0) / 6.0 - vec4(0.0, 0.5, 0.0, 0.25);
    textureStore(t0, id.xy, v);
    textureStore(t1, vec2<i32>(id.xy), v);
    textureStore(t2, id.xy, v);
    textureStore(t3, id.xy, v);
    textureStore(t4, id.xy, v);
    textureStore(t5, id.xy, v);
    textureStore(t6, id.xy, v);
}
