// draw: 3
// target: rgba8unorm 4
// target: rgba16float 4

@vertex
fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
    var corners = array<vec2<f32>, 3>(vec2(-0.9, -0.8), vec2(0.95, -0.3), vec2(-0.2, 0.85));
    return vec4(corners[i], 0.0, 1.0);
}

struct Out {
    @location(0) color: vec4<f32>,
    @builtin(sample_mask) mask: u32,
    @location(1) second: vec4<f32>,
}

@fragment
fn fs(@builtin(position) p: vec4<f32>, @builtin(sample_mask) covered: u32) -> Out {
    let keep = u32(p.x) % 16u;
    let bits = f32(countOneBits(covered)) / 4.0;
    return Out(vec4(1.0, bits, 0.5, 1.0), covered & keep, vec4(f32(covered), 1.0, 0.0, 1.0));
}
