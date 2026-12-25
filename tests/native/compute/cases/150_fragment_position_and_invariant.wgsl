// draw: 3

struct Varyings {
    @invariant @builtin(position) position: vec4<f32>,
}

@vertex
fn vs(@builtin(vertex_index) i: u32) -> Varyings {
    let uv = vec2<f32>(vec2(i & 1u, i >> 1u)) * 2.0;
    let w = 2.0 + f32(i);
    return Varyings(vec4((uv * 2.0 - 1.0) * w, 0.5 * w * uv.x, w));
}

@fragment
fn fs(v: Varyings) -> @location(0) vec4<f32> { return v.position; }
