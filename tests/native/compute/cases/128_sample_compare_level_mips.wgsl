// texture: 0 2d depth16unorm 16x16x1 mips=5
// sampler: 1 linear repeat compare=less
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: f32) {
    output[next] = bitcast<u32>(v);
    next++;
}

@group(1) @binding(0) var map: texture_depth_2d;
@group(1) @binding(1) var s: sampler_comparison;

@compute @workgroup_size(8, 8)
fn main(@builtin(global_invocation_id) id: vec3<u32>, @builtin(local_invocation_index) i: u32) {
    // Coordinates far apart between neighbours: only level 0 may be read.
    let uv = vec2<f32>(id.xy * vec2(7u, 5u)) / 16.0;
    output[i] = bitcast<u32>(textureSampleCompareLevel(map, s, uv, 0.5));
}
