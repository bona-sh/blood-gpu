// draw: 3
// target: rgba32float
// target: rgba32float
// texture: 0 2d rgba8unorm 16x16x1 mips=5
// sampler: 1 linear repeat

@vertex
fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
    return vec4(vec2<f32>(vec2(i & 1u, i >> 1u)) * 4.0 - 1.0, 0.0, 1.0);
}

@group(1) @binding(0) var t: texture_2d<f32>;
@group(1) @binding(1) var s: sampler;

struct Targets {
    @location(0) a: vec4<f32>,
    @location(1) b: vec4<f32>,
}

@fragment
fn fs(@builtin(position) p: vec4<f32>) -> Targets {
    let uv = p.xy * p.x / 100.0;
    return Targets(
        textureSample(t, s, uv) + textureSample(t, s, uv, vec2(3, -4)),
        textureSampleBias(t, s, uv, 1.5) + textureSampleBias(t, s, uv, -0.75, vec2(-1, 1)),
    );
}
