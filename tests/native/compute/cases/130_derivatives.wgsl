// draw: 3
// target: rgba32float
// target: rgba32float

@vertex
fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
    return vec4(vec2<f32>(vec2(i & 1u, i >> 1u)) * 4.0 - 1.0, 0.0, 1.0);
}

@fragment
fn fs(@builtin(position) p: vec4<f32>) -> Targets {
    let v = vec2(p.x * p.x, p.x * p.y) / 16.0;
    return Targets(
        vec4(dpdx(v), dpdy(v)),
        vec4(fwidth(v), dpdx(p.y * 0.5), dpdy(vec3(p.yx, 1.0)).x),
    );
}

struct Targets {
    @location(0) a: vec4<f32>,
    @location(1) b: vec4<f32>,
}
