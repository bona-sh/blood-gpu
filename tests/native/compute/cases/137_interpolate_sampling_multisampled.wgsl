// draw: 3
// target: rgba16float 4
// target: rgba8unorm 4

struct Varyings {
    @builtin(position) position: vec4<f32>,
    @location(0) @interpolate(perspective, center) centre: vec2<f32>,
    @location(1) @interpolate(perspective, centroid) centroid: vec2<f32>,
    @location(2) @interpolate(perspective, sample) every: vec2<f32>,
    @location(3) @interpolate(linear, sample) screen: vec2<f32>,
}

@vertex
fn vs(@builtin(vertex_index) i: u32) -> Varyings {
    var corners = array<vec2<f32>, 3>(vec2(-0.9, -0.8), vec2(0.95, -0.3), vec2(-0.2, 0.85));
    let c = corners[i];
    let w = 1.0 + f32(i);
    return Varyings(vec4(c * w, 0.0, w), c, c, c, c);
}

struct Targets {
    @location(0) a: vec4<f32>,
    @location(1) b: vec4<f32>,
}

@fragment
fn fs(v: Varyings) -> Targets {
    return Targets(vec4(v.centre, v.centroid), vec4(v.every, v.screen) * 0.5 + 0.5);
}
