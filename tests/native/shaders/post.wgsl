// Full-screen passes: tone map, bloom, FXAA, plus immediates and interpolation modes.
struct Push { exposure: f32, mode: u32, texel: vec2<f32> }
var<immediate> pc: Push;

@group(0) @binding(0) var scene: texture_2d<f32>;
@group(0) @binding(1) var bloom: texture_2d<f32>;
@group(0) @binding(2) var linear_clamp: sampler;
@group(0) @binding(3) var lut: texture_3d<f32>;
@group(0) @binding(4) var<uniform> weights: array<vec4<f32>, 2>;

struct Varyings {
    @builtin(position) position: vec4<f32>,
    @location(0) uv: vec2<f32>,
    @location(1) @interpolate(linear) screen: vec2<f32>,
    @location(2) @interpolate(perspective, centroid) edge: f32,
    @location(3) @interpolate(flat) id: vec2<u32>,
}

@vertex
fn vs_fullscreen(@builtin(vertex_index) i: u32) -> Varyings {
    var corners = array<vec2<f32>, 3>(vec2<f32>(-1.0, -1.0), vec2<f32>(3.0, -1.0), vec2<f32>(-1.0, 3.0));
    let p = corners[i];
    return Varyings(vec4<f32>(p, 0.0, 1.0), p * vec2<f32>(0.5, -0.5) + 0.5, p, p.x, vec2<u32>(i, i + 1u));
}

fn luma(c: vec3<f32>) -> f32 { return dot(c, vec3<f32>(0.299, 0.587, 0.114)); }

fn tap(uv: vec2<f32>, offset: vec2<f32>) -> vec3<f32> {
    return textureSampleLevel(scene, linear_clamp, uv + offset * pc.texel, 0.0).rgb;
}

@fragment
fn fs_fxaa(v: Varyings) -> @location(0) vec4<f32> {
    let nw = luma(tap(v.uv, vec2<f32>(-1.0, -1.0)));
    let ne = luma(tap(v.uv, vec2<f32>(1.0, -1.0)));
    let sw = luma(tap(v.uv, vec2<f32>(-1.0, 1.0)));
    let se = luma(tap(v.uv, vec2<f32>(1.0, 1.0)));
    let middle = tap(v.uv, vec2<f32>(0.0));
    let lo = min(luma(middle), min(min(nw, ne), min(sw, se)));
    let hi = max(luma(middle), max(max(nw, ne), max(sw, se)));
    var dir = vec2<f32>(-((nw + ne) - (sw + se)), (nw + sw) - (ne + se));
    let reduce = max((nw + ne + sw + se) * 0.03125, 0.0078125);
    dir = clamp(dir / (min(abs(dir.x), abs(dir.y)) + reduce), vec2<f32>(-8.0), vec2<f32>(8.0));
    let a = 0.5 * (tap(v.uv, dir * (1.0 / 3.0 - 0.5)) + tap(v.uv, dir * (2.0 / 3.0 - 0.5)));
    let b = a * 0.5 + 0.25 * (tap(v.uv, dir * -0.5) + tap(v.uv, dir * 0.5));
    let l = luma(b);
    return vec4<f32>(select(b, a, l < lo || l > hi), 1.0);
}

@fragment
fn fs_blur(v: Varyings) -> @location(0) vec4<f32> {
    var sum = textureSample(scene, linear_clamp, v.uv) * weights[0][0];
    for (var i = 1; i < 5; i++) {
        let w = weights[i / 4][i % 4];
        let o = vec2<f32>(f32(i), 0.0) * pc.texel;
        sum += textureSample(scene, linear_clamp, v.uv + o) * w;
        sum += textureSample(scene, linear_clamp, v.uv - o, vec2<i32>(1, 0)) * w;
    }
    return sum;
}

@fragment
fn fs_tonemap(v: Varyings) -> @location(0) vec4<f32> {
    let hdr = textureSample(scene, linear_clamp, v.uv).rgb + textureSampleBias(bloom, linear_clamp, v.uv, 1.0).rgb * 0.05;
    let exposed = hdr * pc.exposure;
    var mapped: vec3<f32>;
    switch pc.mode {
        case 0u: { mapped = exposed / (exposed + 1.0); }
        case 1u, 2u: { mapped = 1.0 - exp(-exposed); }
        default: { mapped = clamp(exposed, vec3<f32>(0.0), vec3<f32>(1.0)); }
    }
    let n = f32(textureDimensions(lut).x);
    let graded = textureSampleLevel(lut, linear_clamp, mapped * ((n - 1.0) / n) + 0.5 / n, 0.0).rgb;
    let dither = fract(sin(dot(v.screen + v.edge, vec2<f32>(12.9898, 78.233))) * 43758.5453) / 255.0;
    return vec4<f32>(graded + dither, f32(v.id.x) * 0.0 + 1.0);
}
