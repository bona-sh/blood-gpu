struct Frame {
    view_proj: mat4x4f, inv_view_proj: mat4x4f, view: mat4x4f,
    cascade: array<mat4x4f, 4>,
    splits: vec4f, texel: vec4f,       // view depth where each cascade ends; world size of one shadow texel
    eye: vec4f, sun: vec4f, sun_color: vec4f,
}
struct Object { model: mat4x4f, color: vec4f, emissive: vec4f, layer: u32, uv_scale: f32, rough_scale: f32, pad: f32 }
struct Small { pos_scale: vec4f, yaw_pitch: vec2f, layer: u32, tint: u32 }

@group(0) @binding(0) var<uniform> frame: Frame;
@group(0) @binding(1) var shadow_map: texture_depth_2d_array;
@group(0) @binding(2) var shadow_samp: sampler_comparison;
@group(0) @binding(3) var env_map: texture_cube<f32>;
@group(0) @binding(4) var irradiance_map: texture_cube<f32>;
@group(0) @binding(5) var brdf_lut: texture_2d<f32>;
@group(0) @binding(6) var env_samp: sampler;
@group(2) @binding(0) var albedo_tex: texture_2d_array<f32>;
@group(2) @binding(1) var normal_tex: texture_2d_array<f32>;
@group(2) @binding(2) var orm_tex: texture_2d_array<f32>;
@group(2) @binding(3) var tex_samp: sampler;
@group(1) @binding(0) var<uniform> object: Object;
@group(1) @binding(1) var<storage, read> smalls: array<Small>;

@group(0) @binding(7) var<uniform> cascade_matrix: mat4x4f;

struct VIn { @location(0) pos: vec3f, @location(1) normal: vec4f, @location(2) tangent: vec4f, @location(3) uv: vec2f }
struct VOut {
    @builtin(position) clip: vec4f,
    @location(0) world: vec3f,
    @location(1) normal: vec3f,
    @location(2) tangent: vec4f,
    @location(3) uv: vec2f,
    @location(4) @interpolate(flat) layer: u32,
    @location(5) @interpolate(flat) color: vec4f,
    @location(6) @interpolate(flat) emissive: vec3f,
}

fn rotation(yp: vec2f) -> mat3x3f {
    let c = cos(yp);
    let s = sin(yp);
    return mat3x3f(vec3f(c.x, 0.0, -s.x), vec3f(s.x * s.y, c.y, c.x * s.y), vec3f(s.x * c.y, -s.y, c.x * c.y));
}
fn inverse_scale(m: mat3x3f, n: vec3f) -> vec3f {
    return m[0] * (n.x / dot(m[0], m[0])) + m[1] * (n.y / dot(m[1], m[1])) + m[2] * (n.z / dot(m[2], m[2]));
}

@vertex fn object_vs(v: VIn) -> VOut {
    let m = mat3x3f(object.model[0].xyz, object.model[1].xyz, object.model[2].xyz);
    let world = (object.model * vec4f(v.pos, 1.0)).xyz;
    var o: VOut;
    o.clip = frame.view_proj * vec4f(world, 1.0);
    o.world = world;
    o.normal = normalize(inverse_scale(m, v.normal.xyz));
    o.tangent = vec4f(normalize(m * v.tangent.xyz), v.tangent.w);
    o.uv = v.uv * object.uv_scale;
    o.layer = object.layer;
    o.color = vec4f(object.color.rgb, object.rough_scale);
    o.emissive = object.emissive.rgb;
    return o;
}
@vertex fn small_vs(v: VIn, @builtin(instance_index) i: u32) -> VOut {
    let s = smalls[i];
    let r = rotation(s.yaw_pitch);
    let world = r * (v.pos * s.pos_scale.w) + s.pos_scale.xyz;
    var o: VOut;
    o.clip = frame.view_proj * vec4f(world, 1.0);
    o.world = world;
    o.normal = r * v.normal.xyz;
    o.tangent = vec4f(r * v.tangent.xyz, v.tangent.w);
    o.uv = v.uv * 0.5;
    o.layer = s.layer;
    o.color = vec4f(unpack4x8unorm(s.tint).rgb * 1.3, 1.0);
    o.emissive = vec3f(0.0);
    return o;
}
@vertex fn object_shadow_vs(@location(0) pos: vec3f) -> @builtin(position) vec4f {
    return cascade_matrix * (object.model * vec4f(pos, 1.0));
}
@vertex fn small_shadow_vs(@location(0) pos: vec3f, @builtin(instance_index) i: u32) -> @builtin(position) vec4f {
    let s = smalls[i];
    return cascade_matrix * vec4f(rotation(s.yaw_pitch) * (pos * s.pos_scale.w) + s.pos_scale.xyz, 1.0);
}

fn cascade_shadow(world: vec3f, n: vec3f, c: i32) -> f32 {
    let p = frame.cascade[c] * vec4f(world + n * frame.texel[c] * 1.6, 1.0);
    let uv = vec2f(p.x, -p.y) * 0.5 + 0.5;
    let t = 1.0 / vec2f(textureDimensions(shadow_map));
    var sum = 0.0;
    for (var y = -1; y <= 1; y++) {
        for (var x = -1; x <= 1; x++) {
            sum += textureSampleCompareLevel(shadow_map, shadow_samp, uv + vec2f(f32(x), f32(y)) * t * 1.2, c, p.z);
        }
    }
    return sum / 9.0;
}
fn sun_shadow(world: vec3f, n: vec3f, depth: f32) -> f32 {
    if (depth > frame.splits.w) { return 1.0; }
    let c = dot(vec4i(vec4f(depth) > frame.splits), vec4i(1));
    let lit = cascade_shadow(world, n, c);
    // cross-fade over the last tenth of a cascade
    let end = frame.splits[c];
    let f = smoothstep(end * 0.9, end, depth);
    if (f <= 0.0) { return lit; }
    if (c == 3) { return mix(lit, 1.0, f); }
    return mix(lit, cascade_shadow(world, n, c + 1), f);
}

@fragment fn lit_fs(v: VOut, @builtin(front_facing) front: bool) -> @location(0) vec4f {
    let albedo = textureSample(albedo_tex, tex_samp, v.uv, v.layer).rgb * v.color.rgb;
    let orm = textureSample(orm_tex, tex_samp, v.uv, v.layer).rgb;
    let tn = textureSample(normal_tex, tex_samp, v.uv, v.layer).xyz * 2.0 - 1.0;
    let ng = normalize(select(-v.normal, v.normal, front));
    let t = normalize(v.tangent.xyz - ng * dot(ng, v.tangent.xyz));
    var s: Surface;
    s.n = normalize(t * tn.x + cross(ng, t) * (v.tangent.w * tn.y) + ng * tn.z);
    s.v = normalize(frame.eye.xyz - v.world);
    s.albedo = albedo;
    s.rough = clamp(orm.y * v.color.a, 0.05, 1.0);
    s.metal = orm.z;
    let depth = -(frame.view * vec4f(v.world, 1.0)).z;
    let shadow = sun_shadow(v.world, ng, depth);
    var c = direct_light(s, frame.sun.xyz) * frame.sun_color.rgb * shadow;

    let nv = max(dot(s.n, s.v), 1e-3);
    let f0 = mix(vec3f(0.04), s.albedo, s.metal);
    let ab = textureSampleLevel(brdf_lut, env_samp, vec2f(nv, s.rough), 0.0).xy;
    let r = reflect(-s.v, s.n);
    let spec = textureSampleLevel(env_map, env_samp, r, s.rough * 5.0).rgb * (f0 * ab.x + ab.y);
    let diff = textureSampleLevel(irradiance_map, env_samp, s.n, 0.0).rgb * s.albedo * (1.0 - s.metal);
    c += (diff + spec * mix(0.45, 1.0, shadow)) * orm.x * 0.75;
    c += v.emissive;
    // distance haze
    let d = distance(frame.eye.xyz, v.world);
    let haze = 1.0 - exp(-max(d - 30.0, 0.0) * 0.0042);
    let dir = -s.v;
    c = mix(c, textureSampleLevel(env_map, env_samp, normalize(vec3f(dir.x, max(dir.y, 0.03), dir.z)), 3.0).rgb, haze * 0.8);
    return vec4f(c, 1.0);
}

struct Sky { @builtin(position) clip: vec4f, @location(0) ndc: vec2f }
@vertex fn sky_vs(@builtin(vertex_index) i: u32) -> Sky {
    let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0;
    return Sky(vec4f(p, 1.0, 1.0), p);
}
@fragment fn sky_fs(v: Sky) -> @location(0) vec4f {
    let p = frame.inv_view_proj * vec4f(v.ndc, 1.0, 1.0);
    return vec4f(sky_color(normalize(p.xyz / p.w - frame.eye.xyz), frame.sun.xyz, true), 1.0);
}
