// draw: 3
// target: rgba32uint
// target: rgba16sint
// target: rgba8unorm
// target: r8uint

@vertex
fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
    return vec4(vec2<f32>(vec2(i & 1u, i >> 1u)) * 4.0 - 1.0, 0.0, 1.0);
}

struct Targets {
    @location(2) bytes: vec4<f32>,
    @location(0) wide: vec4<u32>,
    @location(3) small: u32,
    @location(1) half: vec4<i32>,
}

@fragment
fn fs(@builtin(position) p: vec4<f32>) -> Targets {
    let at = vec2<u32>(p.xy);
    var t: Targets;
    t.bytes = vec4(p.xy / 12.0 - 0.1, f32(at.x & 1u), 0.5);
    t.wide = vec4(at, at.x * 0x10001u, ~at.y);
    t.half = vec4(vec2<i32>(at) - 8, -32768, 32767);
    t.small = at.x * at.y;
    return t;
}
