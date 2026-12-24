// Shared by the engine-like scenes: integer hashing, noise, a sky, and the PBR functions.
const PI: f32 = 3.14159265;

fn pcg(v: u32) -> u32 {
    let s = v * 747796405u + 2891336453u;
    let w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
    return (w >> 22u) ^ w;
}
fn hash3(p: vec3i, seed: u32) -> f32 {
    let u = bitcast<vec3u>(p);
    return f32(pcg(u.x + pcg(u.y + pcg(u.z + seed))) >> 8u) / 16777216.0;
}
fn wrap(p: vec2i, period: i32) -> vec2i { return ((p % period) + period) % period; }

// Value noise that repeats every `period` cells.
fn tnoise(p: vec2f, period: i32, seed: u32) -> f32 {
    let i = vec2i(floor(p));
    let f = fract(p);
    let u = f * f * (3.0 - 2.0 * f);
    let a = hash3(vec3i(wrap(i, period), 0), seed);
    let b = hash3(vec3i(wrap(i + vec2i(1, 0), period), 0), seed);
    let c = hash3(vec3i(wrap(i + vec2i(0, 1), period), 0), seed);
    let d = hash3(vec3i(wrap(i + vec2i(1, 1), period), 0), seed);
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}
fn tfbm(uv: vec2f, period: i32, octaves: i32, seed: u32) -> f32 {
    var sum = 0.0;
    var amp = 0.5;
    var n = period;
    for (var o = 0; o < octaves; o++) {
        sum += amp * tnoise(uv * f32(n), n, seed + u32(o));
        amp *= 0.5;
        n *= 2;
    }
    return sum;
}

// Late afternoon sky with thin clouds. `sun_dir` points towards the sun.
fn sky_color(dir: vec3f, sun_dir: vec3f, with_sun: bool) -> vec3f {
    let up = clamp(dir.y, 0.0, 1.0);
    let mu = clamp(dot(dir, sun_dir), 0.0, 1.0);
    var c = mix(vec3f(0.95, 0.62, 0.40), vec3f(0.16, 0.30, 0.62), 1.0 - exp(-4.5 * up));
    c += vec3f(1.0, 0.45, 0.18) * pow(mu, 6.0) * 0.55 * exp(-2.0 * up);
    c += vec3f(1.0, 0.75, 0.45) * pow(mu, 90.0) * 1.6;
    if (dir.y > 0.015) {
        let q = dir.xz / (dir.y + 0.12) * 0.09 + 0.5;
        let d = tfbm(q, 6, 6, 91u);
        let cover = smoothstep(0.46, 0.72, d) * smoothstep(0.015, 0.16, dir.y);
        let lit = mix(vec3f(0.55, 0.42, 0.45), vec3f(1.45, 1.10, 0.85), 0.35 + 0.65 * pow(mu, 2.0));
        c = mix(c, lit, cover * 0.8);
    }
    if (with_sun) { c += vec3f(1.0, 0.82, 0.55) * 90.0 * smoothstep(0.99955, 0.99985, dot(dir, sun_dir)); }
    let ground = vec3f(0.42, 0.30, 0.21);
    return mix(c, ground, smoothstep(0.0, -0.06, dir.y));
}

fn d_ggx(nh: f32, a: f32) -> f32 {
    let a2 = a * a;
    let d = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / (PI * d * d);
}
// Height-correlated Smith visibility, already divided by 4 nl nv.
fn v_smith(nl: f32, nv: f32, a: f32) -> f32 {
    let a2 = a * a;
    let gv = nl * sqrt(nv * nv * (1.0 - a2) + a2);
    let gl = nv * sqrt(nl * nl * (1.0 - a2) + a2);
    return 0.5 / max(gv + gl, 1e-5);
}
fn f_schlick(f0: vec3f, vh: f32) -> vec3f {
    let f = 1.0 - vh;
    let f2 = f * f;
    return f0 + (1.0 - f0) * (f2 * f2 * f);
}
struct Surface { albedo: vec3f, rough: f32, metal: f32, n: vec3f, v: vec3f }
// Cook-Torrance reflection of one light, without its colour.
fn direct_light(s: Surface, l: vec3f) -> vec3f {
    let h = normalize(s.v + l);
    let nl = max(dot(s.n, l), 0.0);
    let nv = max(dot(s.n, s.v), 1e-3);
    let nh = max(dot(s.n, h), 0.0);
    let vh = max(dot(s.v, h), 0.0);
    let a = max(s.rough * s.rough, 0.002);
    let f0 = mix(vec3f(0.04), s.albedo, s.metal);
    let f = f_schlick(f0, vh);
    let spec = f * (d_ggx(nh, a) * v_smith(nl, nv, a));
    let diff = (1.0 - f) * (1.0 - s.metal) * s.albedo / PI;
    return (diff + spec) * nl;
}
