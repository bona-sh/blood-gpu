struct Frame { view_proj: mat4x4f, inv: mat4x4f, eye: vec4f, sun: vec4f, params: vec4f }   // params: time, water level, world half size
struct Inst { pos: vec3f, scale: f32, yaw: f32, kind: u32, tint: u32, shade: f32 }
struct Orb { pos: vec3f, radius: f32, color: vec4f }

@group(0) @binding(0) var<uniform> frame: Frame;
@group(0) @binding(1) var<storage, read> insts: array<Inst>;
@group(0) @binding(2) var<storage, read> list: array<u32>;
@group(0) @binding(3) var<storage, read> orbs: array<Orb>;
@group(0) @binding(4) var ground_map: texture_2d<f32>;    // sunlight, height under the water line
@group(0) @binding(5) var ground_samp: sampler;

struct VOut {
    @invariant @builtin(position) clip: vec4f,
    @location(0) world: vec3f, @location(1) normal: vec3f, @location(2) mat: vec2f,
    @location(3) @interpolate(flat) tint: vec4f, @location(4) shade: f32, @location(5) local: vec3f,
}
fn place(s: Inst, pos: vec3f, normal: vec3f, uv: vec2f) -> VOut {
    let c = cos(s.yaw);
    let n = sin(s.yaw);
    let r = mat3x3f(vec3f(c, 0.0, -n), vec3f(0.0, 1.0, 0.0), vec3f(n, 0.0, c));
    var o: VOut;
    o.world = r * (pos * s.scale) + s.pos;
    o.clip = frame.view_proj * vec4f(o.world, 1.0);
    o.normal = r * normal;
    o.mat = uv;
    o.tint = unpack4x8unorm(s.tint);
    o.shade = s.shade;
    o.local = pos;
    return o;
}
@vertex fn listed_vs(@location(0) pos: vec3f, @location(1) normal: vec4f, @location(3) uv: vec2f, @builtin(instance_index) i: u32) -> VOut {
    return place(insts[list[i]], pos, normal.xyz, uv);
}
@vertex fn direct_vs(@location(0) pos: vec3f, @location(1) normal: vec4f, @location(3) uv: vec2f, @builtin(instance_index) i: u32) -> VOut {
    return place(insts[i], pos, normal.xyz, uv);
}
@vertex fn outline_vs(@location(0) pos: vec3f, @location(1) normal: vec4f, @location(3) uv: vec2f, @builtin(instance_index) i: u32) -> VOut {
    let s = insts[i];
    return place(s, pos + normal.xyz * (0.32 / s.scale), normal.xyz, uv);
}
@fragment fn outline_fs(v: VOut) -> @location(0) vec4f { return vec4f(9.0, 5.2, 1.1, 1.0) * (0.75 + 0.25 * sin(v.world.y * 1.3 - frame.params.x * 5.0)); }

fn shade(albedo: vec3f, n: vec3f, lit: f32, ao: f32, world: vec3f) -> vec3f {
    let sun = max(dot(n, frame.sun.xyz), 0.0) * lit;
    let wrap = max(dot(n, frame.sun.xyz) * 0.5 + 0.5, 0.0) * 0.18 * lit;
    let sky = mix(vec3f(0.16, 0.14, 0.11), vec3f(0.36, 0.44, 0.62), n.y * 0.5 + 0.5) * ao;
    return haze(albedo * (vec3f(3.5, 2.75, 1.9) * (sun + wrap) + sky * 1.15), world);
}
fn haze(c: vec3f, world: vec3f) -> vec3f {
    let d = world - frame.eye.xyz;
    let l = length(d);
    let f = 1.0 - exp(-max(l - 60.0, 0.0) * 0.00125 * exp(-max(world.y, 0.0) * 0.006));
    let mu = max(dot(d / l, frame.sun.xyz), 0.0);
    return mix(c, vec3f(0.62, 0.60, 0.66) + vec3f(0.75, 0.42, 0.18) * pow(mu, 5.0), f);
}

@fragment fn object_fs(v: VOut) -> @location(0) vec4f {
    var n = normalize(v.normal);
    let m = u32(v.mat.x + 0.5);
    var albedo = v.tint.rgb;
    var ao = 1.0;
    switch m {
        case 0u: { albedo = vec3f(0.17, 0.11, 0.07); ao = 0.6; }                              // bark
        case 1u: { // needles and leaves, darker inside and below
            let k = hash3(vec3i(floor(v.world * 3.2)), 3u);
            albedo *= 0.6 + 0.65 * k;
            ao = 0.35 + 0.65 * v.mat.y;
        }
        case 2u: { // rock with moss on top
            let k = tfbm(v.local.xz * 0.35 + v.local.y * 0.2, 16, 4, 12u);
            albedo = mix(vec3f(0.30, 0.28, 0.26) * (0.5 + 1.1 * k), vec3f(0.15, 0.22, 0.06), smoothstep(0.55, 0.85, n.y + k * 0.4 - 0.1));
        }
        case 3u: { // masonry
            let a = atan2(v.local.x, v.local.z) * 6.0;
            let row = floor(v.local.y * 1.6);
            let x = a + 0.5 * (row - 2.0 * floor(row * 0.5));
            let e = min(min(fract(x), 1.0 - fract(x)), min(fract(v.local.y * 1.6), 1.0 - fract(v.local.y * 1.6)));
            albedo = vec3f(0.55, 0.49, 0.41) * (0.75 + 0.4 * hash3(vec3i(i32(floor(x)), i32(row), 1), 2u)) * mix(0.45, 1.0, smoothstep(0.02, 0.09, e));
        }
        case 4u: { albedo = vec3f(0.46, 0.14, 0.08) * (0.7 + 0.5 * step(0.5, fract(v.local.y * 2.5))); }       // roof tiles
        case 5u: { // striped balloon
            let a = atan2(v.local.x, v.local.z) / (2.0 * PI) + 0.5;
            albedo = mix(v.tint.rgb, vec3f(0.92, 0.86, 0.72), step(0.5, fract(a * 8.0)));
            if (abs(v.local.y - 5.4) < 0.45) { albedo = vec3f(0.95, 0.66, 0.16); }
        }
        default: { albedo = vec3f(0.36, 0.22, 0.10); }                                       // basket
    }
    return vec4f(shade(albedo, n, v.shade, ao, v.world), 1.0);
}

struct TOut { @invariant @builtin(position) clip: vec4f, @location(0) world: vec3f, @location(1) normal: vec3f }
@vertex fn terrain_vs(@location(0) pos: vec3f, @location(1) normal: vec4f) -> TOut { return TOut(frame.view_proj * vec4f(pos, 1.0), pos, normal.xyz); }
@fragment fn terrain_fs(v: TOut) -> @location(0) vec4f {
    let q = v.world.xz;
    let map = textureSample(ground_map, ground_samp, q / (2.0 * frame.params.z) + 0.5);
    let k = tfbm(q * 0.02 + 40.0, 4096, 5, 61u);
    let fine = tnoise(q * 1.7 + 900.0, 65536, 62u);
    var n = normalize(v.normal);
    let slope = 1.0 - n.y;
    n = normalize(n + (vec3f(fine, 0.5, tnoise(q * 1.7 + 300.0, 65536, 63u)) - 0.5) * 0.3);
    var albedo = mix(vec3f(0.13, 0.19, 0.05), vec3f(0.30, 0.28, 0.10), smoothstep(0.35, 0.65, k)) * (0.75 + 0.5 * fine);
    albedo = mix(albedo, vec3f(0.33, 0.29, 0.25) * (0.55 + 0.9 * k), smoothstep(0.16, 0.30, slope + (k - 0.5) * 0.12));
    let above = v.world.y - frame.params.y;
    albedo = mix(vec3f(0.52, 0.44, 0.30) * (0.8 + 0.3 * fine), albedo, smoothstep(0.4, 2.2, above + k));
    albedo = mix(albedo, vec3f(0.85, 0.88, 0.95), smoothstep(100.0, 118.0, v.world.y + 25.0 * k) * smoothstep(0.42, 0.25, slope));
    if (above < 0.0) { albedo *= exp(above * vec3f(0.5, 0.25, 0.2)); }
    return vec4f(shade(albedo, n, map.r, 1.0, v.world), 1.0);
}

// ---- transparent things, blended with premultiplied alpha ----
@vertex fn water_vs(@builtin(vertex_index) i: u32) -> TOut {
    let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u)) - 1.0;
    let world = vec3f(p.x, 0.0, -p.y) * frame.params.z + vec3f(0.0, frame.params.y, 0.0);
    return TOut(frame.view_proj * vec4f(world, 1.0), world, vec3f(0.0, 1.0, 0.0));
}
@fragment fn water_fs(v: TOut) -> @location(0) vec4f {
    let q = v.world.xz;
    let map = textureSampleLevel(ground_map, ground_samp, q / (2.0 * frame.params.z) + 0.5, 0.0);
    let depth = max((1.0 - map.g) * 12.0, 0.0);
    let t = frame.params.x;
    let a = tnoise(q * 0.9 + vec2f(t, 0.7 * t) + 700.0, 65536, 71u) - 0.5;
    let b = tnoise(q * 1.1 + vec2f(-0.8 * t, 0.5 * t) + 500.0, 65536, 72u) - 0.5;
    let view = frame.eye.xyz - v.world;
    let dist = length(view);
    let calm = 0.22 / (1.0 + dist * 0.03);
    let n = normalize(vec3f(a * calm, 1.0, b * calm));
    let e = view / dist;
    let fr = 0.02 + 0.98 * pow(1.0 - max(dot(n, e), 0.0), 5.0);
    var r = reflect(-e, n);
    r.y = abs(r.y);
    let body = 1.0 - exp(-depth * 0.35);
    let foam = smoothstep(0.35, 0.05, depth + 0.2 * (a + b)) * 0.5;
    let glint = pow(max(dot(r, frame.sun.xyz), 0.0), 900.0) * 30.0 * map.r;
    var c = vec3f(0.02, 0.09, 0.10) * body + vec3f(0.8) * foam;
    let alpha = clamp(max(body, fr) + foam, 0.0, 1.0);
    c = c * (1.0 - fr) + sky_color(r, frame.sun.xyz, false) * fr + glint;
    return vec4f(haze(c / max(alpha, 1e-3), v.world) * alpha, alpha);
}

struct OrbOut { @builtin(position) clip: vec4f, @location(0) world: vec3f, @location(1) normal: vec3f, @location(2) @interpolate(flat) color: vec4f }
@vertex fn orb_vs(@location(0) pos: vec3f, @location(1) normal: vec4f, @builtin(instance_index) i: u32) -> OrbOut {
    let o = orbs[i];
    let world = o.pos + pos * o.radius;
    return OrbOut(frame.view_proj * vec4f(world, 1.0), world, normal.xyz, o.color);
}
@fragment fn orb_fs(v: OrbOut) -> @location(0) vec4f {
    let n = normalize(v.normal);
    let e = normalize(frame.eye.xyz - v.world);
    let rim = pow(1.0 - max(dot(n, e), 0.0), 2.5);
    let r = reflect(-e, n);
    let glint = pow(max(dot(r, frame.sun.xyz), 0.0), 200.0) * 20.0;
    let alpha = clamp(v.color.a + 0.75 * rim, 0.0, 1.0);
    let c = v.color.rgb * (0.7 + 2.2 * rim) + sky_color(vec3f(r.x, abs(r.y), r.z), frame.sun.xyz, false) * rim * 0.4;
    return vec4f(c * alpha + glint, alpha);
}

struct Sky { @builtin(position) clip: vec4f, @location(0) ndc: vec2f }
@vertex fn sky_vs(@builtin(vertex_index) i: u32) -> Sky {
    let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0;
    return Sky(vec4f(p, 1.0, 1.0), p);
}
@fragment fn sky_fs(v: Sky) -> @location(0) vec4f {
    let p = frame.inv * vec4f(v.ndc, 1.0, 1.0);
    let d = normalize(p.xyz / p.w - frame.eye.xyz);
    let c = sky_color(vec3f(d.x, max(d.y, 0.0), d.z), frame.sun.xyz, true);
    return vec4f(mix(haze(c, frame.eye.xyz + d * 3000.0), c, smoothstep(0.0, 0.14, d.y)), 1.0);
}
