// A rainy city at night: G-buffer, SSAO, tiled light culling, compute lighting, temporal anti-aliasing.
struct Frame {
    view_proj: mat4x4f,          // jittered
    inv_view_proj: mat4x4f,      // of the jittered matrix
    now: mat4x4f, before: mat4x4f, // without jitter, for motion vectors
    view: mat4x4f, proj: mat4x4f, inv_proj: mat4x4f,
    eye: vec4f, moon: vec4f,
    size: vec2f, time: f32, light_count: u32,
    jitter: vec2f, blend: f32, pad: f32,
}
struct Light { pos: vec3f, radius: f32, color: vec3f, pad: f32 }

@group(0) @binding(0) var<uniform> frame: Frame;

// ---- geometry ----
struct VIn {
    @location(0) pos: vec3f, @location(1) normal: vec4f, @location(3) uv: vec2f,
    @location(4) ipos: vec4f, @location(5) iscale: vec4f, @location(6) iprev: vec4f, @location(7) icolor: vec4f, @location(8) ikind: vec2u,
}
struct VOut {
    @builtin(position) clip: vec4f,
    @location(0) world: vec3f, @location(1) normal: vec3f, @location(2) uv: vec2f,
    @location(3) now: vec3f, @location(4) before: vec3f,
    @location(5) @interpolate(flat) color: vec4f, @location(6) @interpolate(flat) kind: vec2u,
    @location(7) local: vec3f,
}
fn yaw(p: vec3f, a: f32) -> vec3f { return vec3f(cos(a) * p.x + sin(a) * p.z, p.y, cos(a) * p.z - sin(a) * p.x); }

@vertex fn gbuffer_vs(v: VIn) -> VOut {
    let p = v.pos * v.iscale.xyz;
    let world = yaw(p, v.ipos.w) + v.ipos.xyz;
    let old = yaw(p, v.iprev.w) + v.iprev.xyz;
    var o: VOut;
    o.clip = frame.view_proj * vec4f(world, 1.0);
    o.world = world;
    o.normal = yaw(normalize(v.normal.xyz / v.iscale.xyz), v.ipos.w);
    o.uv = v.uv;
    o.now = (frame.now * vec4f(world, 1.0)).xyw;
    o.before = (frame.before * vec4f(old, 1.0)).xyw;
    o.color = v.icolor;
    o.kind = v.ikind;
    o.local = p;
    return o;
}

struct GOut {
    @location(0) albedo_rough: vec4f,
    @location(1) normal_metal: vec4f,
    @location(2) motion: vec2f,
    @location(3) emissive: vec4f,
}
const KIND_GROUND = 0u;
const KIND_TOWER = 1u;
const KIND_PLAIN = 2u;
const KIND_CAR = 3u;
const KIND_GLOW = 4u;
const KIND_LEAVES = 5u;
const PITCH = 48.0;
const ROAD = 8.0;     // half width

fn cell_noise(p: vec2f, seed: u32) -> f32 { return tnoise(p, 4096, seed); }

@fragment fn gbuffer_fs(v: VOut) -> GOut {
    var n = normalize(v.normal);
    var albedo = v.color.rgb;
    var rough = 0.7;
    var metal = 0.0;
    var glow = vec3f(0.0);
    switch v.kind.x {
        case KIND_GROUND: {
            let q = v.world.xz;
            let near = (fract(q / PITCH + 0.5) - 0.5) * PITCH;     // distance to the nearest road axes
            let d = abs(near);
            let road = min(d.x, d.y) < ROAD;
            let puddle = smoothstep(0.42, 0.58, 0.65 * cell_noise(q * 0.22, 3u) + 0.35 * cell_noise(q * 0.9, 4u));
            let grain = cell_noise(q * 9.0, 5u);
            if (road) {
                albedo = vec3f(0.045, 0.047, 0.052) * (0.7 + 0.6 * grain);
                rough = mix(0.62, 0.12, puddle);
                let crossing = d.x < ROAD && d.y < ROAD;
                let along = select(q.y, q.x, d.y < d.x);
                let side = min(d.x, d.y);
                let other = max(d.x, d.y);
                var paint = step(side, 0.1) * step(fract(along / 6.0), 0.55) + step(abs(side - 3.6), 0.07) * 0.7;
                if (!crossing && other < ROAD + 4.2 && other > ROAD + 1.0) { paint = step(fract(side * 0.62), 0.5); }
                if (!crossing) { albedo = mix(albedo, vec3f(0.62, 0.60, 0.54), clamp(paint, 0.0, 1.0) * (0.55 + 0.45 * grain)); }
            } else {
                let tile = fract(q * 0.8);
                let joint = step(min(min(tile.x, 1.0 - tile.x), min(tile.y, 1.0 - tile.y)), 0.02);
                albedo = vec3f(0.19, 0.185, 0.18) * (0.75 + 0.4 * grain) * (1.0 - 0.5 * joint);
                rough = mix(0.75, 0.25, puddle);
            }
            n = normalize(n + vec3f(cell_noise(q * 5.0, 6u) - 0.5, 0.0, cell_noise(q * 5.0, 7u) - 0.5) * (1.0 - puddle) * 0.25);
        }
        case KIND_TOWER: {
            let seed = v.kind.y;
            if (n.y > 0.5) {
                albedo *= 0.35;
                rough = 0.9;
            } else {
                let u = select(v.local.x, v.local.z, abs(n.x) > abs(n.z));
                let style = seed % 3u;
                let w = select(select(1.6, 3.0, style == 1u), 2.2, style == 2u);
                let g = vec2f(u / w, v.world.y / 3.2);
                let id = vec2i(floor(g));
                let f = fract(g);
                let face = u32(dot(vec3f(1.0, 0.0, 3.0), n) + 5.5);
                var frame_w = vec2f(0.14, 0.24);
                if (style == 1u) { frame_w = vec2f(0.02, 0.30); }
                let glass = all(f > frame_w) && all(f < 1.0 - frame_w * vec2f(1.0, 0.6)) && v.world.y > 4.0;
                if (glass) {
                    let h = hash3(vec3i(id, i32(face)), seed);
                    let row = hash3(vec3i(id.y, 7, i32(face)), seed);
                    albedo = vec3f(0.03, 0.04, 0.05);
                    rough = 0.08;
                    metal = 0.0;
                    let on = h < select(0.24, 0.8, row > 0.8);
                    if (on) {
                        let k = hash3(vec3i(id, 77), seed);
                        let blind = smoothstep(0.9 - 0.6 * k, 0.92 - 0.6 * k, f.y);
                        glow = mix(vec3f(1.0, 0.62, 0.28), vec3f(0.62, 0.82, 1.0), step(0.72, k)) * (0.35 + 0.9 * k) * (1.0 - 0.6 * blind);
                    }
                } else {
                    albedo *= 0.75 + 0.35 * cell_noise(vec2f(u, v.world.y) * 1.7, 9u);
                    rough = 0.8;
                }
                if (v.world.y < 3.6 && v.world.y > 0.5) { // shop fronts
                    let shop = floor(u / 7.0);
                    let k = hash3(vec3i(i32(shop), i32(face), 3), seed);
                    if (k > 0.35 && abs(fract(u / 7.0) - 0.5) < 0.42) {
                        let c = 0.5 + 0.5 * cos(6.283 * (k * 3.0 + vec3f(0.0, 0.33, 0.67)));
                        glow = mix(vec3f(1.0, 0.8, 0.55), c, 0.45) * (0.5 + 0.8 * step(2.9, v.world.y)) * (0.7 + 0.3 * step(0.06, fract(u / 1.75)));
                    }
                }
            }
        }
        case KIND_CAR: {
            rough = 0.22;
            if (v.uv.x > 25.0) { glow = vec3f(7.0, 0.25, 0.12); }
            else if (v.uv.x > 15.0) { glow = vec3f(9.0, 8.4, 7.0); }
            else if (v.uv.x > 5.0) { albedo = vec3f(0.02, 0.02, 0.025); rough = 0.06; }
            else { metal = 0.0; }
        }
        case KIND_GLOW: { glow = v.color.rgb * 8.0 * f32(v.kind.y) * 0.1; }
        case KIND_LEAVES: {
            let q = v.world * 5.0;
            let k = hash3(vec3i(floor(q)), 8u);
            albedo *= 0.55 + 0.8 * k;
            n = normalize(n + (vec3f(k, hash3(vec3i(floor(q)), 18u), hash3(vec3i(floor(q)), 28u)) - 0.5) * 0.9);
            rough = 0.85;
        }
        default: { rough = 0.45; metal = 0.0; }
    }
    let a = v.now.xy / v.now.z;
    let b = v.before.xy / v.before.z;
    var o: GOut;
    o.albedo_rough = vec4f(albedo, rough);
    o.normal_metal = vec4f(n * 0.5 + 0.5, metal);
    o.motion = (a - b) * vec2f(0.5, -0.5);
    o.emissive = vec4f(glow, 1.0);
    return o;
}

// ---- screen passes ----
@group(1) @binding(0) var g_depth: texture_depth_2d;
@group(1) @binding(1) var g_normal: texture_2d<f32>;
@group(1) @binding(2) var noise_tex: texture_2d<f32>;
@group(1) @binding(3) var<uniform> kernel: array<vec4f, 16>;
@group(1) @binding(4) var ao_in: texture_2d<f32>;
@group(1) @binding(5) var g_albedo: texture_2d<f32>;
@group(1) @binding(6) var g_emissive: texture_2d<f32>;
@group(1) @binding(7) var g_motion: texture_2d<f32>;
@group(1) @binding(8) var lit_in: texture_2d<f32>;
@group(1) @binding(9) var history: texture_2d<f32>;
@group(1) @binding(10) var linear_samp: sampler;

struct Full { @builtin(position) pos: vec4f, @location(0) uv: vec2f }
@vertex fn screen_vs(@builtin(vertex_index) i: u32) -> Full {
    let uv = vec2f(f32(i & 2u), f32((i << 1u) & 2u));
    return Full(vec4f(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0), uv);
}
fn view_at(uv: vec2f, depth: f32) -> vec3f {
    let p = frame.inv_proj * vec4f(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
    return p.xyz / p.w;
}

@fragment fn ssao_fs(v: Full) -> @location(0) vec4f {
    let px = vec2i(v.pos.xy);
    let depth = textureLoad(g_depth, px, 0);
    if (depth >= 1.0) { return vec4f(1.0); }
    let p = view_at(v.uv, depth);
    let n = normalize((frame.view * vec4f(textureLoad(g_normal, px, 0).xyz * 2.0 - 1.0, 0.0)).xyz);
    let r = textureLoad(noise_tex, px % 4, 0).xy * 2.0 - 1.0;
    let t = normalize(vec3f(r, 0.0) - n * dot(vec3f(r, 0.0), n));
    let tbn = mat3x3f(t, cross(n, t), n);
    let radius = 1.6;
    var hidden = 0.0;
    for (var i = 0; i < 16; i++) {
        let s = p + tbn * kernel[i].xyz * radius;
        let c = frame.proj * vec4f(s, 1.0);
        let uv = c.xy / c.w * vec2f(0.5, -0.5) + 0.5;
        if (any(uv < vec2f(0.0)) || any(uv >= vec2f(1.0))) { continue; }
        let z = view_at(uv, textureLoad(g_depth, vec2i(uv * frame.size), 0)).z;
        hidden += smoothstep(0.0, 0.06, z - s.z - 0.03) * smoothstep(0.0, 1.0, radius / max(abs(p.z - z), 1e-3));
    }
    return vec4f(pow(1.0 - hidden / 16.0, 1.6));
}

// 4x4 box over the noise pattern that keeps depth edges.
@fragment fn blur_fs(v: Full) -> @location(0) vec4f {
    let px = vec2i(v.pos.xy);
    let top = vec2i(frame.size) - 1;
    let mid = view_at(v.uv, textureLoad(g_depth, px, 0)).z;
    var sum = 0.0;
    var weight = 0.0;
    for (var y = -2; y < 2; y++) {
        for (var x = -2; x < 2; x++) {
            let q = clamp(px + vec2i(x, y), vec2i(0), top);
            let z = view_at(v.uv, textureLoad(g_depth, q, 0)).z;
            let w = 1.0 / (0.05 + abs(z - mid));
            sum += w * textureLoad(ao_in, q, 0).x;
            weight += w;
        }
    }
    return vec4f(sum / weight);
}

fn ycocg(c: vec3f) -> vec3f { return vec3f(dot(c, vec3f(0.25, 0.5, 0.25)), dot(c, vec3f(0.5, 0.0, -0.5)), dot(c, vec3f(-0.25, 0.5, -0.25))); }
fn rgb(c: vec3f) -> vec3f { return vec3f(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z); }
fn squash(c: vec3f) -> vec3f { return c / (1.0 + max(c.r, max(c.g, c.b))); }
fn unsquash(c: vec3f) -> vec3f { return c / max(1.0 - max(c.r, max(c.g, c.b)), 1e-3); }

@fragment fn taa_fs(v: Full) -> @location(0) vec4f {
    let px = vec2i(v.pos.xy);
    let top = vec2i(frame.size) - 1;
    let here = squash(textureLoad(lit_in, px, 0).rgb);
    var m1 = vec3f(0.0);
    var m2 = vec3f(0.0);
    var nearest = 2.0;
    var at = px;
    for (var y = -1; y <= 1; y++) {
        for (var x = -1; x <= 1; x++) {
            let q = clamp(px + vec2i(x, y), vec2i(0), top);
            let c = ycocg(squash(textureLoad(lit_in, q, 0).rgb));
            m1 += c;
            m2 += c * c;
            let d = textureLoad(g_depth, q, 0);
            if (d < nearest) { nearest = d; at = q; }
        }
    }
    var motion = textureLoad(g_motion, at, 0).xy;
    if (nearest >= 1.0) { // sky: only the camera moves it
        let far = frame.inv_view_proj * vec4f(v.uv.x * 2.0 - 1.0, 1.0 - v.uv.y * 2.0, 1.0, 1.0);
        let old = frame.before * vec4f(far.xyz / far.w, 1.0);
        let cur = frame.now * vec4f(far.xyz / far.w, 1.0);
        motion = (cur.xy / cur.w - old.xy / old.w) * vec2f(0.5, -0.5);
    }
    let from_uv = v.uv - motion;
    if (frame.blend >= 1.0 || any(from_uv < vec2f(0.0)) || any(from_uv > vec2f(1.0))) { return vec4f(unsquash(here), 1.0); }
    let mean = m1 / 9.0;
    let dev = sqrt(max(m2 / 9.0 - mean * mean, vec3f(0.0))) * 1.25;
    let old = ycocg(squash(textureSampleLevel(history, linear_samp, from_uv, 0.0).rgb));
    let kept = rgb(clamp(old, mean - dev, mean + dev));
    return vec4f(unsquash(mix(kept, here, frame.blend)), 1.0);
}
