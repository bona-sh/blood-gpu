// texture: 0 2d rgba8uint 4x4x1 write
// texture: 1 2d rgba8sint 4x4x1 write
// texture: 2 2d rgba16uint 4x4x1 write
// texture: 3 2d rgba16sint 4x4x1 write
// texture: 4 2d r32uint 4x4x1 write
// texture: 5 2d rg32sint 4x4x1 write
// texture: 6 2d rgba32uint 4x4x1 write
// texture: 7 2d rgba32sint 4x4x1 write
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<u32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = v[i]; }
    next += 4u;
}

@group(1) @binding(0) var t0: texture_storage_2d<rgba8uint, write>;
@group(1) @binding(1) var t1: texture_storage_2d<rgba8sint, write>;
@group(1) @binding(2) var t2: texture_storage_2d<rgba16uint, write>;
@group(1) @binding(3) var t3: texture_storage_2d<rgba16sint, write>;
@group(1) @binding(4) var t4: texture_storage_2d<r32uint, write>;
@group(1) @binding(5) var t5: texture_storage_2d<rg32sint, write>;
@group(1) @binding(6) var t6: texture_storage_2d<rgba32uint, write>;
@group(1) @binding(7) var t7: texture_storage_2d<rgba32sint, write>;

@compute @workgroup_size(4, 4)
fn main(@builtin(local_invocation_id) id: vec3<u32>, @builtin(local_invocation_index) n: u32) {
    let small = vec4(n, id.x, id.y, 100u);
    let s = vec4<i32>(small) - 8;
    textureStore(t0, id.xy, small);
    textureStore(t1, id.xy, s);
    textureStore(t2, id.xy, small * 300u);
    textureStore(t3, id.xy, s * 300);
    textureStore(t4, id.xy, small + input[192u + n]);
    textureStore(t5, id.xy, s * 70000);
    textureStore(t6, id.xy, vec4(input[192u + n], small.yzw));
    textureStore(t7, id.xy, s.wzyx);
}
