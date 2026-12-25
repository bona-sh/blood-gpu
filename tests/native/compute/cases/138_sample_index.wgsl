// draw: 3
// target: rgba8unorm 4
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

@vertex
fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
    return vec4(vec2<f32>(vec2(i & 1u, i >> 1u)) * 4.0 - 1.0, 0.0, 1.0);
}

@fragment
fn fs(@builtin(position) p: vec4<f32>, @builtin(sample_index) s: u32) -> @location(0) vec4<f32> {
    let at = vec2<u32>(p.xy);
    if at.x < 8u && at.y < 8u {
        // The position is that of the sample.
        output[(at.y * 8u + at.x) * 16u + s * 4u] = bitcast<u32>(p.x);
        output[(at.y * 8u + at.x) * 16u + s * 4u + 1u] = bitcast<u32>(p.y);
        output[(at.y * 8u + at.x) * 16u + s * 4u + 2u] = s + 1u;
    }
    return vec4(f32(s) / 3.0, p.xy / 16.0, 1.0);
}
