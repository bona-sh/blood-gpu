// draw: 3
// texture: 0 2d rgba8unorm 16x16x1 write
// texture: 1 2d r32uint 16x16x1 write
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

@vertex
fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
    return vec4(vec2<f32>(vec2(i & 1u, i >> 1u)) * 4.0 - 1.0, 0.0, 1.0);
}

@group(1) @binding(0) var color: texture_storage_2d<rgba8unorm, write>;
@group(1) @binding(1) var ids: texture_storage_2d<r32uint, write>;

@fragment
fn fs(@builtin(position) p: vec4<f32>) -> @location(0) vec4<f32> {
    let at = vec2<u32>(p.xy);
    textureStore(color, at.yx, vec4(p.xy / 16.0, 0.25, 1.0));
    textureStore(ids, at, vec4(at.x * at.y + 1u));
    output[at.y * 16u + at.x] = at.x ^ at.y;
    return p;
}
