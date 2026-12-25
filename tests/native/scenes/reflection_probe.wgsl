// The faces of an HDR cube map are drawn with thousands of small draws, blurred down its mip chain and reflected by a
// row of balls. Many boxes share a plane, so which one wins depends on the last bit of every position.
struct Frame { view_proj: mat4x4f, eye: vec4f }
struct Item { model: mat4x4f, color: vec4f }       // color.a: how much of a light it is
struct Lamp { pos: vec4f, color: vec4f }
@group(0) @binding(0) var<uniform> frame: Frame;
@group(0) @binding(1) var<storage, read> items: array<Item>;
@group(0) @binding(2) var<uniform> lamps: array<Lamp, 8>;
@group(1) @binding(0) var probe: texture_cube<f32>;
@group(1) @binding(1) var samp: sampler;

struct V { @builtin(position) clip: vec4f, @location(0) world: vec3f, @location(1) normal: vec3f, @location(2) @interpolate(flat) item: u32 }

@vertex fn vs(@location(0) pos: vec3f, @location(1) normal: vec4f, @builtin(instance_index) i: u32) -> V {
    let m = items[i].model;
    let world = m * vec4f(pos, 1.0);
    return V(frame.view_proj * world, world.xyz, (m * vec4f(normal.xyz, 0.0)).xyz, i);
}

fn shade(v: V) -> vec3f {
    let n = normalize(v.normal);
    let e = normalize(frame.eye.xyz - v.world);
    let c = items[v.item].color;
    var sum = c.rgb * (0.04 + 0.03 * n.y + 12.0 * c.a);
    for (var i = 0u; i < 8u; i++) {
        let d = lamps[i].pos.xyz - v.world;
        let l = normalize(d);
        let near = lamps[i].color.rgb * max(dot(n, l), 0.0) / (0.3 + dot(d, d));
        sum += near * (c.rgb + 0.4 * pow(max(dot(n, normalize(l + e)), 0.0), 48.0));
    }
    return sum;
}

@fragment fn hdr(v: V) -> @location(0) vec4f { return vec4f(shade(v), 1.0); }

fn tone(c: vec3f) -> vec4f { return vec4f(pow(c / (1.0 + c), vec3f(1.0 / 2.2)), 1.0); }
@fragment fn show(v: V) -> @location(0) vec4f { return tone(shade(v)); }
@fragment fn ball(v: V) -> @location(0) vec4f {
    let n = normalize(v.normal);
    let r = reflect(normalize(v.world - frame.eye.xyz), n);
    let c = items[v.item].color;
    return tone(textureSampleLevel(probe, samp, r, c.a).rgb * c.rgb);
}

// ---- mips: a cosine lobe around each direction ----
struct Face { index: u32, lod: f32, spread: f32, size: f32 }
@group(0) @binding(3) var<uniform> face: Face;
@vertex fn whole(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, 0.0, 1.0); }
fn direction(index: u32, uv: vec2f) -> vec3f {
    let p = vec2f(uv.x, -uv.y);
    switch index {
        case 0u: { return vec3f(1.0, p.y, -p.x); }
        case 1u: { return vec3f(-1.0, p.y, p.x); }
        case 2u: { return vec3f(p.x, 1.0, -p.y); }
        case 3u: { return vec3f(p.x, -1.0, p.y); }
        case 4u: { return vec3f(p.x, p.y, 1.0); }
        default: { return vec3f(-p.x, p.y, -1.0); }
    }
}
@fragment fn blur(@builtin(position) at: vec4f) -> @location(0) vec4f {
    let n = normalize(direction(face.index, at.xy / face.size * 2.0 - 1.0));
    let t = normalize(cross(select(vec3f(1.0, 0.0, 0.0), vec3f(0.0, 1.0, 0.0), abs(n.y) < 0.9), n));
    let b = cross(n, t);
    var sum = vec4f();
    for (var i = 0u; i < 32u; i++) {
        let r = sqrt((f32(i) + 0.5) / 32.0) * face.spread;
        let a = f32(i) * 2.399963;
        sum += textureSampleLevel(probe, samp, n + r * (cos(a) * t + sin(a) * b), face.lod);
    }
    return sum / 32.0;
}
