// draw: 6

struct Varyings {
    @location(0) uv: vec2<f32>,
    @builtin(position) position: vec4<f32>,
}

@vertex
fn vs(@builtin(vertex_index) i: u32) -> Varyings {
    var corners = array<vec2<f32>, 6>(
        vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(-1.0, 1.0), vec2(1.0, -1.0), vec2(-1.0, 1.0), vec2(1.0, 1.0),
    );
    return Varyings(corners[i], vec4(corners[i], 0.5, 1.0));
}

@fragment
fn fs(@builtin(front_facing) front: bool, v: Varyings) -> @location(0) vec4<f32> {
    return vec4(v.position.zw, select(-1.0, 1.0, front), v.uv.x);
}
