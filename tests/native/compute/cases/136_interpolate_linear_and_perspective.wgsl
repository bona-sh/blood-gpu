// draw: 3
// target: rgba32float
// target: rgba32float

struct Varyings {
    @builtin(position) position: vec4<f32>,
    @location(0) default_mode: vec2<f32>,
    @location(1) @interpolate(perspective) perspective: vec2<f32>,
    @location(2) @interpolate(linear) screen: vec2<f32>,
    @location(3) @interpolate(perspective, center) centre: f32,
    @location(4) @interpolate(linear, centroid) centroid: f32,
}

@vertex
fn vs(@builtin(vertex_index) i: u32) -> Varyings {
    let uv = vec2<f32>(vec2(i & 1u, i >> 1u)) * 2.0;
    let w = 1.0 + f32(i) * 1.5;
    return Varyings(vec4((uv * 2.0 - 1.0) * w, 0.25 * w, w), uv, uv, uv, uv.x + uv.y, uv.x - uv.y);
}

struct Targets {
    @location(0) a: vec4<f32>,
    @location(1) b: vec4<f32>,
}

@fragment
fn fs(v: Varyings) -> Targets {
    return Targets(vec4(v.default_mode, v.perspective), vec4(v.screen, v.centre, v.centroid));
}
