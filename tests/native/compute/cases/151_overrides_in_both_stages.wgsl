// draw: 3
// target: rgba32float
// override: SCALE=2.5
// override: 7=3
// override: FLIP=1

override SCALE: f32 = 1.0;
@id(7) override COUNT: u32;
override FLIP: bool = false;
override AREA = SCALE * f32(COUNT);

struct Varyings {
    @builtin(position) position: vec4<f32>,
    @location(0) v: vec2<f32>,
}

@vertex
fn vs(@builtin(vertex_index) i: u32) -> Varyings {
    let uv = vec2<f32>(vec2(i & 1u, i >> 1u)) * 2.0;
    return Varyings(vec4(uv * 2.0 - 1.0, 0.0, 1.0), select(uv, uv.yx, FLIP) * SCALE);
}

@fragment
fn fs(v: Varyings) -> @location(0) vec4<f32> {
    var sum = 0.0;
    for (var i = 0u; i < COUNT; i++) { sum += v.v.x * f32(i); }
    if FLIP { sum = -sum; }
    return vec4(v.v, sum, AREA);
}
