// texture: 0 2d rgba8unorm 16x8x1 mips=3
// sampler: 1 linear repeat
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

@group(1) @binding(0) var t: texture_2d<f32>;
@group(1) @binding(1) var s: sampler;

@compute @workgroup_size(1)
fn main() {
    for (var y = 0; y < 5; y++) {
        for (var x = 0; x < 5; x++) {
            put(textureSampleBaseClampToEdge(t, s, vec2<f32>(vec2(x, y)) * 0.4 - 0.3));
        }
    }
}
