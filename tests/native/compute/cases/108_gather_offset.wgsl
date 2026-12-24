// texture: 0 2d rgba8unorm 16x16x1
// texture: 1 2d_array rgba8unorm 8x8x4
// sampler: 2 repeat
// naga 29 lets layer -1 become the last one; it is clamped to 0.
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn number(i: u32) -> f32 { return bitcast<f32>(input[i]); }

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

@group(1) @binding(0) var t: texture_2d<f32>;
@group(1) @binding(1) var layers: texture_2d_array<f32>;
@group(1) @binding(2) var s: sampler;

const corner = vec2<i32>(-8, 7);

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 5u; i++) {
        let uv = vec2<f32>(number(165u + i), number(163u + i)) * 0.21;
        put(textureGather(0, t, s, uv, vec2<i32>(1, -2)));
        put(textureGather(1, t, s, uv, corner));
        put(textureGather(2, layers, s, uv, i, vec2(3, 3)));
        put(textureGather(3, layers, s, uv, i32(i) - 1, corner + 1 - vec2(1, 2)));
    }
}
