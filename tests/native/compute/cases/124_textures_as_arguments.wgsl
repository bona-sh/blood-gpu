// texture: 0 2d rgba8unorm 8x8x1 mips=2
// texture: 1 2d rgba8unorm 16x16x1
// texture: 2 2d depth16unorm 8x8x1
// sampler: 3 linear repeat
// sampler: 4
// sampler: 5 compare=less
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn number(i: u32) -> f32 { return bitcast<f32>(input[i]); }

fn put(v: vec4<f32>) {
    for (var i = 0u; i < 4u; i++) { output[next + i] = bitcast<u32>(v[i]); }
    next += 4u;
}

@group(1) @binding(0) var t0: texture_2d<f32>;
@group(1) @binding(1) var t1: texture_2d<f32>;
@group(1) @binding(2) var map: texture_depth_2d;
@group(1) @binding(3) var s0: sampler;
@group(1) @binding(4) var s1: sampler;
@group(1) @binding(5) var s2: sampler_comparison;

fn level_of(t: texture_2d<f32>, s: sampler, uv: vec2<f32>, level: f32) -> vec4<f32> {
    return textureSampleLevel(t, s, uv, level) + vec4<f32>(vec2<f32>(textureDimensions(t)), 0.0, 0.0);
}

fn twice(a: texture_2d<f32>, b: texture_2d<f32>, s: sampler, uv: vec2<f32>) -> vec4<f32> {
    return level_of(a, s, uv, 0.0) * 2.0 + level_of(b, s1, uv.yx, 0.0);
}

fn shadow(m: texture_depth_2d, s: sampler_comparison, uv: vec2<f32>, d: f32) -> f32 {
    return textureSampleCompareLevel(m, s, uv, d) + textureLoad(m, vec2<u32>(uv * 8.0) % 8u, 0);
}

@compute @workgroup_size(1)
fn main() {
    for (var i = 0u; i < 8u; i++) {
        let uv = vec2<f32>(number(160u + i), number(168u - i)) * 0.19;
        put(twice(t0, t1, s0, uv));
        put(twice(t1, t0, s1, uv));
        put(level_of(t0, s0, uv, 1.0));
        put(vec4(shadow(map, s2, abs(uv), 0.4)));
    }
}
