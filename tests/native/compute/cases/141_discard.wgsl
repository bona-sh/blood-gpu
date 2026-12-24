// draw: 3
// target: rgba32float
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

@vertex
fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
    return vec4(vec2<f32>(vec2(i & 1u, i >> 1u)) * 4.0 - 1.0, 0.0, 1.0);
}

fn drop_odd(at: vec2<u32>) -> f32 {
    if (at.x + at.y) % 3u == 1u { discard; }
    return 1.0;
}

@fragment
fn fs(@builtin(position) p: vec4<f32>) -> @location(0) vec4<f32> {
    let at = vec2<u32>(p.xy);
    let slope = dpdx(p.x * p.x);
    let kept = drop_odd(at);
    // Not reached by discarded fragments: they write nothing.
    output[at.y * 16u + at.x] = at.x + 1u;
    let after = dpdx(p.x * 3.0);
    if p.x > 13.0 { discard; }
    output[256u + at.y * 16u + at.x] = at.y + 1u;
    return vec4(slope, after, kept, 1.0);
}
