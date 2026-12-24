// texture: 0 2d rgba8unorm 16x16x1 mips=5
// sampler: 1 linear repeat
// sampler: 2
// sampler: 3 linear mirror
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn number(i: u32) -> f32 { return bitcast<f32>(input[i]); }

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

@group(1) @binding(0) var t: texture_2d<f32>;
@group(1) @binding(1) var repeat: sampler;
@group(1) @binding(2) var nearest: sampler;
@group(1) @binding(3) var mirror: sampler;

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 10u; i++) {
        let uv = vec2<f32>(number(136u + i * 3u), number(160u + i)) * 0.3;
        put(textureSampleLevel(t, repeat, uv, 0.0));
        put(textureSampleLevel(t, repeat, uv, f32(i) * 0.5));
        put(textureSampleLevel(t, nearest, uv, f32(i) * 0.4));
        put(textureSampleLevel(t, mirror, uv, 1.25));
    }
}
