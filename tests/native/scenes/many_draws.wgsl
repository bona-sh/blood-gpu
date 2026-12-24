// Eight looks selected by pipeline constants, so every pipeline is a different specialised shader.
override LOOK: u32 = 0u;
override GLOSS: f32 = 24.0;
@id(7) override STRIPES: f32 = 6.0;
override GLOWS: bool = false;

struct Frame { view_proj: mat4x4f, eye: vec4f, sun: vec4f, time: vec4f }
struct Draw { model: mat4x4f, color: vec4f }
@group(0) @binding(0) var<uniform> frame: Frame;
@group(1) @binding(0) var<uniform> material: vec4f;
@group(1) @binding(1) var pattern: texture_2d<f32>;
@group(1) @binding(2) var samp: sampler;
@group(2) @binding(0) var<uniform> draw: Draw;

struct VOut { @builtin(position) clip: vec4f, @location(0) world: vec3f, @location(1) normal: vec3f, @location(2) uv: vec2f, @location(3) local: vec3f }

@vertex fn vs(@location(0) pos: vec3f, @location(1) normal: vec4f, @location(3) uv: vec2f) -> VOut {
    let world = (draw.model * vec4f(pos, 1.0)).xyz;
    return VOut(frame.view_proj * vec4f(world, 1.0), world, (draw.model * vec4f(normal.xyz, 0.0)).xyz, uv, pos);
}

@fragment fn fs(v: VOut) -> @location(0) vec4f {
    let n = normalize(v.normal);
    let e = normalize(frame.eye.xyz - v.world);
    let h = normalize(e + frame.sun.xyz);
    let t = textureSample(pattern, samp, v.uv).rgb;
    var albedo = draw.color.rgb;
    var spec = 0.25;
    switch LOOK {
        case 0u: { albedo *= t; }
        case 1u: { albedo = mix(albedo, material.rgb, step(0.5, fract(v.local.y * STRIPES))); }
        case 2u: { let c = floor(v.uv * STRIPES); albedo *= 0.45 + 0.55 * fract((c.x + c.y) * 0.5) * 2.0; }
        case 3u: { spec = 1.0; albedo *= 0.35; }
        case 4u: { albedo = mix(albedo, vec3f(0.95), pow(1.0 - max(dot(n, e), 0.0), 2.0)); }
        case 5u: { albedo = mix(albedo * 0.3, material.rgb, smoothstep(0.3, 0.7, t.r)); }
        case 6u: { albedo = floor((max(dot(n, frame.sun.xyz), 0.0) * 0.7 + 0.3) * 4.0) * 0.3 * albedo; }
        default: { albedo = mix(albedo, 0.5 + 0.5 * n, 0.45); }
    }
    let light = max(dot(n, frame.sun.xyz), 0.0);
    let up = n.y * 0.5 + 0.5;
    var c = albedo * (vec3f(1.05, 0.98, 0.86) * light + mix(vec3f(0.12, 0.10, 0.14), vec3f(0.30, 0.36, 0.48), up));
    c += spec * pow(max(dot(n, h), 0.0), GLOSS) * vec3f(1.0, 0.95, 0.85);
    if (GLOWS) { c += draw.color.rgb * 0.55 * (0.6 + 0.4 * sin(frame.time.x * 4.0 + v.world.x * 0.4)); }
    return vec4f(c, 1.0);
}
