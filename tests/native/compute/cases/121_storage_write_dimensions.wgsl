// texture: 0 3d rgba8unorm 4x5x6 write
// texture: 1 2d_array rgba16float 4x4x5 write
// texture: 2 1d rgba32float 16x1x1 write
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<u32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = v[i]; }
    next += 4u;
}

@group(1) @binding(0) var solid: texture_storage_3d<rgba8unorm, write>;
@group(1) @binding(1) var layers: texture_storage_2d_array<rgba16float, write>;
@group(1) @binding(2) var line: texture_storage_1d<rgba32float, write>;

@compute @workgroup_size(4, 5, 6)
fn main(@builtin(global_invocation_id) id: vec3<u32>, @builtin(local_invocation_index) n: u32) {
    let v = vec4<f32>(vec3<f32>(id), 5.0) / 5.0;
    textureStore(solid, id, v);
    if id.y < 4u && id.z < 5u { textureStore(layers, id.xy, id.z, v.zyxw); }
    if n < 16u { textureStore(line, i32(n), v * f32(n)); }
}
