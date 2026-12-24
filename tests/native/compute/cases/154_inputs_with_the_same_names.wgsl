// draw: 3
// target: rgba32float
// naga 29 repeats the name in one Metal structure, which Metal refuses.

struct First {
    @builtin(position) position: vec4<f32>,
    @location(0) value: f32,
    @location(1) second: f32,
}

struct Rest {
    @location(3) value: f32,
    @builtin(front_facing) second: bool,
}

struct Out {
    @builtin(position) position: vec4<f32>,
    @location(0) a: f32,
    @location(1) b: f32,
    @location(2) c: f32,
    @location(3) d: f32,
}

@vertex
fn vs(@builtin(vertex_index) i: u32) -> Out {
    return Out(vec4(vec2<f32>(vec2(i & 1u, i >> 1u)) * 4.0 - 1.0, 0.0, 1.0), 1.0, 2.0, 3.0, 4.0);
}

@fragment
fn fs(first: First, @location(2) second: f32, rest: Rest) -> @location(0) vec4<f32> {
    return vec4(first.value, second, rest.value, select(first.second, -first.second, rest.second));
}
