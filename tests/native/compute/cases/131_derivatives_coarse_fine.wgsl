// draw: 3
// target: rgba32float
// target: rgba32float
// target: rgba32float

@vertex
fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
    return vec4(vec2<f32>(vec2(i & 1u, i >> 1u)) * 4.0 - 1.0, 0.0, 1.0);
}

@fragment
fn fs(@builtin(position) p: vec4<f32>) -> Targets {
    let v = floor(p.xy) * floor(p.yx) + floor(p.x) * floor(p.x);
    var out: Targets;
    out.fine = vec4(dpdxFine(v), dpdyFine(v));
    out.fine_width = vec4(fwidthFine(v), dpdxFine(p.x), dpdyFine(p.y));
    // Which row or column of the quad a coarse derivative uses is up to the device, but it is one of the fine ones.
    let c = dpdxCoarse(floor(p.x) * 3.0);
    let d = dpdyCoarse(floor(p.y) * 5.0);
    out.coarse = vec4(c, d, fwidthCoarse(floor(p.x) + floor(p.y) * 2.0), 1.0);
    return out;
}

struct Targets {
    @location(0) fine: vec4<f32>,
    @location(1) fine_width: vec4<f32>,
    @location(2) coarse: vec4<f32>,
}
