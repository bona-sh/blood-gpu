// Bloom chain, tone mapping and mip blits shared by the scenes.
struct PostParams { a: vec4f }   // tone map: exposure, bloom strength. downsample: 1 = first pass

@group(0) @binding(0) var src: texture_2d<f32>;
@group(0) @binding(1) var samp: sampler;
@group(0) @binding(2) var dst: texture_storage_2d<rgba16float, write>;
@group(0) @binding(3) var<uniform> post: PostParams;
@group(0) @binding(4) var bloom: texture_2d<f32>;

struct Full { @builtin(position) pos: vec4f, @location(0) uv: vec2f }

@vertex fn full_vs(@builtin(vertex_index) i: u32) -> Full {
    let uv = vec2f(f32(i & 2u), f32((i << 1u) & 2u));
    return Full(vec4f(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0), uv);
}

@fragment fn blit(v: Full) -> @location(0) vec4f { return textureSampleLevel(src, samp, v.uv, 0.0); }

fn luma(c: vec3f) -> f32 { return dot(c, vec3f(0.2126, 0.7152, 0.0722)); }

// Averages four taps; the first pass weights them by brightness so single hot pixels do not flicker.
fn quad(a: vec3f, b: vec3f, c: vec3f, d: vec3f, first: bool) -> vec3f {
    if (!first) { return (a + b + c + d) * 0.25; }
    let w = 1.0 / (vec4f(luma(a), luma(b), luma(c), luma(d)) + 1.0);
    return (a * w.x + b * w.y + c * w.z + d * w.w) / dot(w, vec4f(1.0));
}

@compute @workgroup_size(8, 8)
fn bloom_down(@builtin(global_invocation_id) id: vec3u) {
    let size = textureDimensions(dst);
    if (any(id.xy >= size)) { return; }
    let uv = (vec2f(id.xy) + 0.5) / vec2f(size);
    let t = 1.0 / vec2f(textureDimensions(src));
    let first = post.a.x > 0.5;
    var s: array<vec3f, 13>;
    var o = array<vec2f, 13>(vec2f(-2.0, -2.0), vec2f(0.0, -2.0), vec2f(2.0, -2.0), vec2f(-2.0, 0.0), vec2f(0.0, 0.0), vec2f(2.0, 0.0),
        vec2f(-2.0, 2.0), vec2f(0.0, 2.0), vec2f(2.0, 2.0), vec2f(-1.0, -1.0), vec2f(1.0, -1.0), vec2f(-1.0, 1.0), vec2f(1.0, 1.0));
    for (var i = 0u; i < 13u; i++) { s[i] = textureSampleLevel(src, samp, uv + o[i] * t, 0.0).rgb; }
    var c = quad(s[9], s[10], s[11], s[12], first) * 0.5;
    c += quad(s[0], s[1], s[3], s[4], first) * 0.125;
    c += quad(s[1], s[2], s[4], s[5], first) * 0.125;
    c += quad(s[3], s[4], s[6], s[7], first) * 0.125;
    c += quad(s[4], s[5], s[7], s[8], first) * 0.125;
    if (first) {
        let l = luma(c);
        c *= smoothstep(0.8, 2.5, l);
    }
    textureStore(dst, id.xy, vec4f(min(c, vec3f(200.0)), 1.0));
}

@fragment fn bloom_up(v: Full) -> @location(0) vec4f {
    let t = 1.0 / vec2f(textureDimensions(src));
    var c = vec3f(0.0);
    for (var y = -1; y <= 1; y++) {
        for (var x = -1; x <= 1; x++) {
            let w = f32((2 - abs(x)) * (2 - abs(y))) / 16.0;
            c += w * textureSampleLevel(src, samp, v.uv + vec2f(f32(x), f32(y)) * t, 0.0).rgb;
        }
    }
    return vec4f(c, 1.0);
}

fn aces(x: vec3f) -> vec3f { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), vec3f(0.0), vec3f(1.0)); }

// The target is an sRGB format, so the hardware applies the transfer curve.
@fragment fn tone_map(v: Full) -> @location(0) vec4f {
    var c = textureSampleLevel(src, samp, v.uv, 0.0).rgb + textureSampleLevel(bloom, samp, v.uv, 0.0).rgb * post.a.y;
    let q = v.uv * (1.0 - v.uv);
    c *= 0.75 + 0.25 * clamp(pow(q.x * q.y * 18.0, 0.4), 0.0, 1.0);
    return vec4f(aces(c * post.a.x), 1.0);
}
