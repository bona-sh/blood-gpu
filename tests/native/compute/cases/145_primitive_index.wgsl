// draw: 9 2
// target: rgba32uint
enable primitive_index;

@vertex
fn vs(@builtin(vertex_index) i: u32, @builtin(instance_index) n: u32) -> @builtin(position) vec4<f32> {
    let uv = vec2<f32>(vec2((i % 3u) & 1u, (i % 3u) >> 1u)) * 0.6;
    return vec4(uv + vec2(f32(i / 3u) * 0.65 - 1.0, f32(n) - 1.0), 0.0, 1.0);
}

@fragment
fn fs(@builtin(primitive_index) index: u32) -> @location(0) vec4<u32> {
    return vec4(index + 1u, index * 7u, 0u, 1u);
}
