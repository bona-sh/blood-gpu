// One-time GPU work for pbr_shadows: material textures, sky cube, prefiltered reflections, BRDF table.
@group(0) @binding(0) var out_albedo: texture_storage_2d_array<rgba8unorm, write>;
@group(0) @binding(1) var out_normal: texture_storage_2d_array<rgba8unorm, write>;
@group(0) @binding(2) var out_orm: texture_storage_2d_array<rgba8unorm, write>;

struct Mat { h: f32, color: vec3f, rough: f32, metal: f32, ao: f32 }

// Running-bond blocks: x = distance to the nearest joint, yz = block id.
fn blocks(uv: vec2f, cols: f32, rows: f32) -> vec3f {
    let r = floor(uv.y * rows);
    let x = uv.x * cols + 0.5 * f32(i32(r) % 2);
    let f = vec2f(fract(x), fract(uv.y * rows));
    let e = min(f, 1.0 - f) / vec2f(cols, rows);
    return vec3f(min(e.x, e.y), f32(i32(floor(x)) % i32(cols)), r);
}
fn tint(id: vec2f, seed: u32) -> f32 { return hash3(vec3i(vec2i(id), 3), seed); }

fn material(layer: u32, uv: vec2f) -> Mat {
    let fine = tfbm(uv, 32, 4, 11u + layer);
    let wide = tfbm(uv, 4, 6, 40u + layer);
    var m = Mat(0.0, vec3f(0.5), 0.8, 0.0, 1.0);
    switch layer {
        case 0u: { // sandstone blocks
            let b = blocks(uv, 4.0, 8.0);
            let j = smoothstep(0.002, 0.012, b.x);
            m.h = j * (0.75 + 0.15 * tint(b.yz, 5u)) + 0.35 * fine + 0.2 * wide;
            m.color = mix(vec3f(0.48, 0.34, 0.21), vec3f(0.68, 0.52, 0.34), tint(b.yz, 9u) * 0.6 + wide * 0.6);
            m.color *= mix(0.55, 1.0, j) * (0.75 + 0.5 * fine);
            m.rough = 0.92 - 0.12 * wide;
            m.ao = mix(0.55, 1.0, j);
        }
        case 1u: { // paving with worn, slightly polished slabs
            let g = fract(uv * 4.0);
            let id = floor(uv * 4.0);
            let e = min(min(g.x, 1.0 - g.x), min(g.y, 1.0 - g.y)) / 4.0;
            let j = smoothstep(0.002, 0.008, e + 0.004 * (fine - 0.5));
            let k = tint(id, 21u);
            let crack = smoothstep(0.0, 0.035, abs(wide - 0.47));
            m.h = j * (0.8 + 0.12 * k) * mix(0.75, 1.0, crack) + 0.16 * fine;
            m.color = mix(vec3f(0.33, 0.27, 0.22), vec3f(0.52, 0.44, 0.35), k) * (0.7 + 0.55 * wide) * mix(0.4, 1.0, j) * mix(0.7, 1.0, crack);
            m.rough = mix(0.95, 0.38 + 0.35 * wide, j);
            m.ao = mix(0.5, 1.0, j);
        }
        case 2u: { // planks
            let p = floor(uv.x * 4.0);
            let f = fract(uv.x * 4.0);
            let j = smoothstep(0.0, 0.05, min(f, 1.0 - f));
            let grain = tnoise(vec2f(uv.x * 64.0, uv.y * 4.0 + 3.0 * wide), 64, 71u + u32(p));
            m.h = j * 0.8 + 0.25 * grain + 0.1 * fine;
            m.color = mix(vec3f(0.24, 0.13, 0.06), vec3f(0.52, 0.32, 0.16), grain * 0.7 + 0.4 * tint(vec2f(p, 0.0), 6u)) * mix(0.35, 1.0, j);
            m.rough = 0.62 + 0.25 * grain;
            m.ao = mix(0.5, 1.0, j);
        }
        case 3u: { // hammered gold
            let dent = tfbm(uv, 16, 2, 77u);
            m.h = dent * 0.9 + 0.04 * fine;
            m.color = vec3f(1.0, 0.76, 0.34) * (0.92 + 0.12 * wide);
            m.rough = 0.18 + 0.22 * wide;
            m.metal = 1.0;
        }
        case 4u: { // veined marble
            let v = abs(sin((uv.x + uv.y) * 2.0 * PI + 7.0 * wide));
            let vein = 1.0 - smoothstep(0.0, 0.22, v);
            m.h = 0.05 * vein;
            m.color = mix(vec3f(0.86, 0.85, 0.82), vec3f(0.30, 0.31, 0.34), vein * 0.75) * (0.9 + 0.15 * fine);
            m.rough = 0.12 + 0.18 * fine;
        }
        case 5u: { // rusted iron
            let rust = smoothstep(0.38, 0.62, wide + 0.25 * (fine - 0.5));
            m.h = rust * (0.3 + 0.5 * fine);
            m.color = mix(vec3f(0.50, 0.50, 0.52), mix(vec3f(0.20, 0.07, 0.03), vec3f(0.52, 0.22, 0.08), fine), rust);
            m.rough = mix(0.28, 0.9, rust);
            m.metal = 1.0 - rust;
        }
        case 6u: { // mossy rock
            let moss = smoothstep(0.45, 0.6, wide);
            m.h = 0.6 * tfbm(uv, 8, 6, 33u) + 0.2 * moss * fine;
            m.color = mix(vec3f(0.36, 0.33, 0.30) * (0.6 + 0.8 * fine), vec3f(0.16, 0.24, 0.07) * (0.6 + 0.8 * fine), moss);
            m.rough = 0.95;
        }
        default: { // glazed blue tiles with gold lines
            let g = fract(uv * 8.0) - 0.5;
            let id = floor(uv * 8.0);
            let e = max(abs(g.x), abs(g.y));
            let j = 1.0 - smoothstep(0.45, 0.48, e);
            let star = step(0.24, abs(g.x) + abs(g.y)) * step(abs(g.x) + abs(g.y), 0.32);
            m.h = 0.7 * j + 0.05 * wide;
            m.color = mix(vec3f(0.62, 0.58, 0.50), mix(vec3f(0.02, 0.10, 0.34), vec3f(0.02, 0.30, 0.42), tint(id, 2u)), j);
            m.color = mix(m.color, vec3f(1.0, 0.74, 0.32), star * j);
            m.metal = star * j;
            m.rough = mix(0.85, 0.10 + 0.12 * wide, j);
        }
    }
    return m;
}

@compute @workgroup_size(8, 8)
fn make_material(@builtin(global_invocation_id) id: vec3u) {
    let size = textureDimensions(out_albedo);
    let px = 1.0 / vec2f(size);
    let uv = (vec2f(id.xy) + 0.5) * px;
    let m = material(id.z, uv);
    let hx = material(id.z, fract(uv + vec2f(px.x, 0.0))).h;
    let hy = material(id.z, fract(uv + vec2f(0.0, px.y))).h;
    var bump = array<f32, 8>(9.0, 9.0, 7.0, 8.0, 3.0, 7.0, 16.0, 7.0);
    let k = bump[id.z & 7u];
    let n = normalize(vec3f((m.h - hx) * k, (m.h - hy) * k, 1.0));
    textureStore(out_albedo, id.xy, id.z, vec4f(pow(clamp(m.color, vec3f(0.0), vec3f(1.0)), vec3f(1.0 / 2.2)), 1.0));
    textureStore(out_normal, id.xy, id.z, vec4f(n * 0.5 + 0.5, 1.0));
    textureStore(out_orm, id.xy, id.z, vec4f(m.ao, m.rough, m.metal, 1.0));
}

struct CubeParams { sun: vec4f, rough: vec4f }
@group(0) @binding(3) var<uniform> cube: CubeParams;
@group(0) @binding(4) var sky_cube: texture_cube<f32>;
@group(0) @binding(5) var cube_samp: sampler;
@group(0) @binding(6) var out_cube: texture_storage_2d_array<rgba16float, write>;
@group(0) @binding(7) var out_lut: texture_storage_2d<rgba16float, write>;

fn cube_dir(face: u32, uv: vec2f) -> vec3f {
    let p = uv * 2.0 - 1.0;
    switch face {
        case 0u: { return normalize(vec3f(1.0, -p.y, -p.x)); }
        case 1u: { return normalize(vec3f(-1.0, -p.y, p.x)); }
        case 2u: { return normalize(vec3f(p.x, 1.0, p.y)); }
        case 3u: { return normalize(vec3f(p.x, -1.0, -p.y)); }
        case 4u: { return normalize(vec3f(p.x, -p.y, 1.0)); }
        default: { return normalize(vec3f(-p.x, -p.y, -1.0)); }
    }
}
@compute @workgroup_size(8, 8)
fn make_sky(@builtin(global_invocation_id) id: vec3u) {
    let uv = (vec2f(id.xy) + 0.5) / vec2f(textureDimensions(out_cube));
    textureStore(out_cube, id.xy, id.z, vec4f(sky_color(cube_dir(id.z, uv), cube.sun.xyz, false), 1.0));
}

fn hammersley(i: u32, n: u32) -> vec2f { return vec2f((f32(i) + 0.5) / f32(n), f32(reverseBits(i)) * 2.3283064365386963e-10); }
fn basis(n: vec3f) -> mat3x3f {
    let up = select(vec3f(1.0, 0.0, 0.0), vec3f(0.0, 1.0, 0.0), abs(n.y) < 0.99);
    let t = normalize(cross(up, n));
    return mat3x3f(t, cross(n, t), n);
}
fn ggx_half(e: vec2f, a: f32) -> vec3f {
    let c = sqrt((1.0 - e.x) / (1.0 + (a * a - 1.0) * e.x));
    let s = sqrt(max(1.0 - c * c, 0.0));
    return vec3f(s * cos(2.0 * PI * e.y), s * sin(2.0 * PI * e.y), c);
}
// rough.x < 0 asks for the cosine-weighted irradiance instead of a GGX lobe.
@compute @workgroup_size(8, 8)
fn prefilter(@builtin(global_invocation_id) id: vec3u) {
    let uv = (vec2f(id.xy) + 0.5) / vec2f(textureDimensions(out_cube));
    let n = cube_dir(id.z, uv);
    let tbn = basis(n);
    let diffuse = cube.rough.x < 0.0;
    let count = select(128u, 512u, diffuse);
    var sum = vec3f(0.0);
    var weight = 0.0;
    for (var i = 0u; i < count; i++) {
        let e = hammersley(i, count);
        var l: vec3f;
        var w = 1.0;
        if (diffuse) {
            let r = sqrt(e.x);
            l = tbn * vec3f(r * cos(2.0 * PI * e.y), r * sin(2.0 * PI * e.y), sqrt(1.0 - e.x));
        } else {
            let h = tbn * ggx_half(e, cube.rough.x * cube.rough.x);
            l = 2.0 * dot(n, h) * h - n;
            w = max(dot(n, l), 0.0);
        }
        if (w > 0.0) {
            sum += w * textureSampleLevel(sky_cube, cube_samp, l, cube.rough.y).rgb;
            weight += w;
        }
    }
    textureStore(out_cube, id.xy, id.z, vec4f(sum / max(weight, 1e-4), 1.0));
}
@compute @workgroup_size(8, 8)
fn make_lut(@builtin(global_invocation_id) id: vec3u) {
    let uv = (vec2f(id.xy) + 0.5) / vec2f(textureDimensions(out_lut));
    let nv = uv.x;
    let a = uv.y * uv.y;
    let v = vec3f(sqrt(1.0 - nv * nv), 0.0, nv);
    var r = vec2f(0.0);
    for (var i = 0u; i < 256u; i++) {
        let h = ggx_half(hammersley(i, 256u), a);
        let l = 2.0 * dot(v, h) * h - v;
        if (l.z > 0.0) {
            let vh = max(dot(v, h), 1e-4);
            let g = 4.0 * l.z * vh * v_smith(l.z, nv, a) / max(h.z, 1e-4);
            let f = pow(1.0 - vh, 5.0);
            r += vec2f((1.0 - f) * g, f * g);
        }
    }
    textureStore(out_lut, id.xy, vec4f(r / 256.0, 0.0, 1.0));
}
