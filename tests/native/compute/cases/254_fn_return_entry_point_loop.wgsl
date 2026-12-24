// draw: 3
struct VOut {
    @builtin(position) pos: vec4<f32>,
    @location(0) col: vec4<f32>,
}

@vertex
fn vs(@builtin(vertex_index) vid: u32) -> VOut {
    loop {
        let p = array<vec2<f32>, 3>(vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0))[vid];
        return VOut(vec4<f32>(p, 0.0, 1.0), vec4<f32>(0.25, 0.5, 0.75, 1.0));
    }
}

@fragment
fn fs(in: VOut) -> @location(0) vec4<f32> {
    loop {
        return in.col;
    }
}
