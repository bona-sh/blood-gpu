// draw: 3
// target: rgba8unorm-srgb
// target: rgb10a2unorm
// target: rg16float
// target: bgra8unorm

@vertex
fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
    return vec4(vec2<f32>(vec2(i & 1u, i >> 1u)) * 4.0 - 1.0, 0.0, 1.0);
}

struct Targets {
    @location(0) a: vec4<f32>,
    @location(1) b: vec4<f32>,
    @location(2) c: vec2<f32>,
    @location(3) d: vec4<f32>,
}

@fragment
fn fs(@builtin(position) p: vec4<f32>) -> Targets {
    let v = vec4(floor(p.xy) / 16.0, 0.75, 1.0);
    return Targets(v, v.yxwz, v.xy * 100.0 - 50.0, v.zyxw);
}
