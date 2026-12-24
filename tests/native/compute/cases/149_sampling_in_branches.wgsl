// draw: 3
// target: rgba32float
// texture: 0 2d rgba8unorm 16x16x1 mips=5
// sampler: 1 linear repeat

@vertex
fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
    return vec4(vec2<f32>(vec2(i & 1u, i >> 1u)) * 4.0 - 1.0, 0.0, 1.0);
}

@group(1) @binding(0) var t: texture_2d<f32>;
@group(1) @binding(1) var s: sampler;

fn layered(uv: vec2<f32>, dx: vec2<f32>, dy: vec2<f32>, count: i32) -> vec4<f32> {
    var sum = vec4(0.0);
    for (var i = 0; i < count; i++) {
        let at = uv * f32(i + 1);
        if i % 2 == 0 {
            sum += textureSampleGrad(t, s, at, dx * f32(i + 1), dy * f32(i + 1));
            continue;
        }
        sum += textureSampleLevel(t, s, at, f32(i));
        if sum.x > 2.0 { break; }
    }
    return sum;
}

@fragment
fn fs(@builtin(position) p: vec4<f32>) -> @location(0) vec4<f32> {
    let uv = p.xy * 0.07;
    let dx = dpdx(uv);
    let dy = dpdy(uv);
    switch u32(p.x) % 3u {
        case 0u: { return layered(uv, dx, dy, 4); }
        case 1u, 7u: { return layered(uv.yx, dx.yx, dy.yx, 3); }
        default: { return textureLoad(t, vec2<i32>(p.xy), 0); }
    }
}
