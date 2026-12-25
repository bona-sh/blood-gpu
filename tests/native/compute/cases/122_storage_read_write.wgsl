// texture: 0 2d r32uint 8x8x1 read_write
// texture: 1 2d r32sint 8x8x1 read_write
// texture: 2 2d r32float 8x8x1 read_write
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<u32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = v[i]; }
    next += 4u;
}

@group(1) @binding(0) var u: texture_storage_2d<r32uint, read_write>;
@group(1) @binding(1) var i: texture_storage_2d<r32sint, read_write>;
@group(1) @binding(2) var f: texture_storage_2d<r32float, read_write>;

@compute @workgroup_size(8, 8)
fn main(@builtin(global_invocation_id) id: vec3<u32>, @builtin(local_invocation_index) n: u32) {
    let a = textureLoad(u, id.xy);
    let b = textureLoad(i, id.xy).x;
    let c = textureLoad(f, vec2<i32>(id.xy));
    output[n * 4u] = a.x;
    output[n * 4u + 1u] = bitcast<u32>(b);
    output[n * 4u + 2u] = bitcast<u32>(c.x);
    output[n * 4u + 3u] = a.y + a.w * 2u + u32(c.w);
    textureStore(u, id.xy, a / 2u);
    textureStore(i, id.xy, vec4(-(b / 2)));
    textureStore(f, id.xy, c * 2.0);
}
