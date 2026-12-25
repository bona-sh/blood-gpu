// draw: 3
struct VOut {
    @builtin(position) pos: vec4<f32>,
    @location(0) _point_size: f32,
    @location(1) col: vec4<f32>,
}

@vertex
fn vs(@builtin(vertex_index) vid: u32) -> VOut {
    let _tmp = array<vec2<f32>, 3>(vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0))[vid];
    return VOut(vec4<f32>(_tmp, 0.0, 1.0), 1.0, vec4<f32>(0.5, 0.25, 0.75, 1.0));
}

struct FOut {
    @location(0) c: vec4<f32>,
}

@fragment
fn fs(in: VOut) -> FOut {
    let _tmp = in.col;
    return FOut(_tmp);
}
