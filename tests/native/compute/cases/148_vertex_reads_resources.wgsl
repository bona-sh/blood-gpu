// draw: 3 4
// texture: 0 2d rgba8unorm 4x4x1
// sampler: 1
@group(0) @binding(0) var<storage, read> input: array<u32>;

struct Look {
    scale: vec2<f32>,
    shift: vec2<f32>,
}

@group(0) @binding(2) var<uniform> look: Look;
@group(1) @binding(0) var t: texture_2d<f32>;

struct Varyings {
    @builtin(position) position: vec4<f32>,
    @location(0) color: vec4<f32>,
}

@vertex
fn vs(@builtin(vertex_index) i: u32, @builtin(instance_index) n: u32) -> Varyings {
    let uv = vec2<f32>(vec2(i & 1u, i >> 1u)) * 0.9;
    let cell = vec2<f32>(vec2(n & 1u, n >> 1u)) - 1.0;
    let texel = textureLoad(t, vec2(n, i), 0);
    return Varyings(vec4(uv + cell, 0.0, 1.0), texel + vec4(look.scale, look.shift) + f32(input[64u + i]));
}

@fragment
fn fs(v: Varyings) -> @location(0) vec4<f32> { return v.color; }
