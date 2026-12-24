// draw: 3
enable f16;

struct Varyings {
    @builtin(position) position: vec4<f32>,
    @location(0) a: f16,
    @location(1) b: vec3<f16>,
    @location(2) @interpolate(flat) c: vec4<f16>,
    @location(3) @interpolate(linear) d: vec2<f16>,
}

@vertex
fn vs(@builtin(vertex_index) i: u32) -> Varyings {
    let uv = vec2<f32>(vec2(i & 1u, i >> 1u)) * 2.0;
    let h = vec2<f16>(uv);
    return Varyings(vec4(uv * 2.0 - 1.0, 0.0, 1.0), h.x, vec3(h, 1.0h), vec4(0.5h, 1.5h, h16(i), 2.0h), h.yx);
}

fn h16(i: u32) -> f16 { return f16(i) + 0.25h; }

@fragment
fn fs(v: Varyings) -> @location(0) vec4<f32> {
    return vec4(vec3<f32>(v.b) * f32(v.a), f32(dot(v.c, vec4(v.d, v.d))));
}
