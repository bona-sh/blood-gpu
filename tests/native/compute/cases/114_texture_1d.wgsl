// texture: 0 1d rgba8unorm 16x1x1
// texture: 1 1d r32uint 8x1x1
// sampler: 2 linear repeat
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn number(i: u32) -> f32 { return bitcast<f32>(input[i]); }

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

@group(1) @binding(0) var ramp: texture_1d<f32>;
@group(1) @binding(1) var codes: texture_1d<u32>;
@group(1) @binding(2) var s: sampler;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 8u; i++) {
        put(textureLoad(ramp, i * 2u, 0));
        put(textureSampleLevel(ramp, s, number(156u + i) * 0.37, 0.0));
        put(vec4<f32>(textureLoad(codes, i32(i), 0) % 1000u));
    }
}
