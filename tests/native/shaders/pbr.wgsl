// Clustered forward PBR: skinned vertices, cascaded shadows, image-based light, fog and tone mapping.

const PI: f32 = 3.14159265359;
const INV_PI: f32 = 0.31830988618;
const MAX_BONES: u32 = 64u;
const MAX_CASCADES: u32 = 4u;
const CLUSTER_X: u32 = 16u;
const CLUSTER_Y: u32 = 9u;
const CLUSTER_Z: u32 = 24u;
const MAX_LIGHTS_PER_CLUSTER: u32 = 128u;

const LIGHT_POINT: u32 = 0u;
const LIGHT_SPOT: u32 = 1u;
const LIGHT_RECT: u32 = 2u;

const FLAG_NORMAL_MAP: u32 = 1u;
const FLAG_EMISSIVE_MAP: u32 = 2u;
const FLAG_ALPHA_TEST: u32 = 4u;
const FLAG_CLEARCOAT: u32 = 8u;
const FLAG_SHEEN: u32 = 16u;
const FLAG_UNLIT: u32 = 32u;

@id(0) override SHADOW_SAMPLES: u32 = 16u;
@id(1) override USE_FOG: bool = true;
override EXPOSURE_BIAS: f32 = 0.0;

struct Camera {
    view: mat4x4<f32>,
    proj: mat4x4<f32>,
    view_proj: mat4x4<f32>,
    inv_view: mat4x4<f32>,
    position: vec3<f32>,
    near: f32,
    far: f32,
    time: f32,
    viewport: vec2<f32>,
}

struct Instance {
    model: mat4x4<f32>,
    normal: mat3x3<f32>,
    material: u32,
    bone_offset: u32,
    pad: vec2<u32>,
}

struct Material {
    base_color: vec4<f32>,
    emissive: vec3<f32>,
    metallic: f32,
    roughness: f32,
    normal_scale: f32,
    occlusion: f32,
    alpha_cutoff: f32,
    clearcoat: vec2<f32>,
    sheen_color: vec3<f32>,
    sheen_roughness: f32,
    flags: u32,
    uv_scale: vec2<f32>,
}

struct DirectionalLight {
    direction: vec3<f32>,
    intensity: f32,
    color: vec3<f32>,
    cascade_count: u32,
    cascade_splits: vec4<f32>,
    cascade_matrices: array<mat4x4<f32>, 4>,
}

struct LocalLight {
    position: vec3<f32>,
    radius: f32,
    color: vec3<f32>,
    kind: u32,
    direction: vec3<f32>,
    cos_outer: f32,
    size: vec2<f32>,
    cos_inner: f32,
    pad: f32,
}

struct Cluster {
    offset: u32,
    count: u32,
}

struct LightList {
    count: u32,
    lights: array<LocalLight>,
}

struct Fog {
    color: vec3<f32>,
    density: f32,
    height: f32,
    height_falloff: f32,
}

@group(0) @binding(0) var<uniform> camera: Camera;
@group(0) @binding(1) var<uniform> sun: DirectionalLight;
@group(0) @binding(2) var<storage, read> light_list: LightList;
@group(0) @binding(3) var<storage, read> clusters: array<Cluster>;
@group(0) @binding(4) var<storage, read> light_indices: array<u32>;
@group(0) @binding(5) var shadow_map: texture_depth_2d_array;
@group(0) @binding(6) var shadow_sampler: sampler_comparison;
@group(0) @binding(7) var irradiance_map: texture_cube<f32>;
@group(0) @binding(8) var prefiltered_map: texture_cube<f32>;
@group(0) @binding(9) var brdf_lut: texture_2d<f32>;
@group(0) @binding(10) var env_sampler: sampler;
@group(0) @binding(11) var<uniform> fog: Fog;

@group(1) @binding(0) var<storage, read> instances: array<Instance>;
@group(1) @binding(1) var<storage, read> materials: array<Material>;
@group(1) @binding(2) var<storage, read> bones: array<mat4x4<f32>>;

@group(2) @binding(0) var base_color_tex: texture_2d<f32>;
@group(2) @binding(1) var normal_tex: texture_2d<f32>;
@group(2) @binding(2) var orm_tex: texture_2d<f32>;
@group(2) @binding(3) var emissive_tex: texture_2d<f32>;
@group(2) @binding(4) var material_sampler: sampler;

struct VertexInput {
    @location(0) position: vec3<f32>,
    @location(1) normal: vec3<f32>,
    @location(2) tangent: vec4<f32>,
    @location(3) uv: vec2<f32>,
    @location(4) joints: vec4<u32>,
    @location(5) weights: vec4<f32>,
    @location(6) color: vec4<f32>,
}

struct VertexOutput {
    @builtin(position) clip: vec4<f32>,
    @location(0) world: vec3<f32>,
    @location(1) normal: vec3<f32>,
    @location(2) tangent: vec4<f32>,
    @location(3) uv: vec2<f32>,
    @location(4) color: vec4<f32>,
    @location(5) view_depth: f32,
    @location(6) @interpolate(flat) material: u32,
}

fn skin_matrix(offset: u32, joints: vec4<u32>, weights: vec4<f32>) -> mat4x4<f32> {
    let total = weights.x + weights.y + weights.z + weights.w;
    if total <= 0.0 {
        return mat4x4<f32>(
            vec4<f32>(1.0, 0.0, 0.0, 0.0),
            vec4<f32>(0.0, 1.0, 0.0, 0.0),
            vec4<f32>(0.0, 0.0, 1.0, 0.0),
            vec4<f32>(0.0, 0.0, 0.0, 1.0),
        );
    }
    var m = bones[offset + joints.x] * weights.x;
    m = m + bones[offset + joints.y] * weights.y;
    m = m + bones[offset + joints.z] * weights.z;
    m = m + bones[offset + joints.w] * weights.w;
    return m * (1.0 / total);
}

fn wind(position: vec3<f32>, amount: f32) -> vec3<f32> {
    let phase = camera.time * 1.7 + position.x * 0.35 + position.z * 0.21;
    return vec3<f32>(sin(phase), 0.0, cos(phase * 0.83)) * amount * 0.05;
}

@vertex
fn vs_main(in: VertexInput, @builtin(instance_index) index: u32) -> VertexOutput {
    let instance = instances[index];
    let skin = skin_matrix(instance.bone_offset, in.joints, in.weights);
    var world = instance.model * skin * vec4<f32>(in.position, 1.0);
    world = vec4<f32>(world.xyz + wind(world.xyz, in.color.a), 1.0);
    let skin3 = mat3x3<f32>(skin[0].xyz, skin[1].xyz, skin[2].xyz);
    var out: VertexOutput;
    out.clip = camera.view_proj * world;
    out.world = world.xyz;
    out.normal = normalize(instance.normal * (skin3 * in.normal));
    out.tangent = vec4<f32>(normalize((instance.model * vec4<f32>(skin3 * in.tangent.xyz, 0.0)).xyz), in.tangent.w);
    out.uv = in.uv * materials[instance.material].uv_scale;
    out.color = in.color;
    out.view_depth = -(camera.view * world).z;
    out.material = instance.material;
    return out;
}

@vertex
fn vs_depth(in: VertexInput, @builtin(instance_index) index: u32) -> @builtin(position) vec4<f32> {
    let instance = instances[index];
    let skin = skin_matrix(instance.bone_offset, in.joints, in.weights);
    let world = instance.model * skin * vec4<f32>(in.position, 1.0);
    return camera.view_proj * vec4<f32>(world.xyz + wind(world.xyz, in.color.a), 1.0);
}

struct Surface {
    position: vec3<f32>,
    normal: vec3<f32>,
    geometric_normal: vec3<f32>,
    view: vec3<f32>,
    base_color: vec3<f32>,
    alpha: f32,
    metallic: f32,
    roughness: f32,
    occlusion: f32,
    emissive: vec3<f32>,
    f0: vec3<f32>,
    diffuse: vec3<f32>,
    clearcoat: vec2<f32>,
    sheen_color: vec3<f32>,
    sheen_roughness: f32,
    flags: u32,
}

fn saturate_dot(a: vec3<f32>, b: vec3<f32>) -> f32 {
    return clamp(dot(a, b), 0.0, 1.0);
}

fn pow5(x: f32) -> f32 {
    let x2 = x * x;
    return x2 * x2 * x;
}

fn distribution_ggx(n_dot_h: f32, roughness: f32) -> f32 {
    let a = roughness * roughness;
    let a2 = a * a;
    let d = n_dot_h * n_dot_h * (a2 - 1.0) + 1.0;
    return a2 / max(PI * d * d, 1e-7);
}

fn visibility_smith(n_dot_v: f32, n_dot_l: f32, roughness: f32) -> f32 {
    let a = roughness * roughness;
    let a2 = a * a;
    let v = n_dot_l * sqrt(n_dot_v * n_dot_v * (1.0 - a2) + a2);
    let l = n_dot_v * sqrt(n_dot_l * n_dot_l * (1.0 - a2) + a2);
    return 0.5 / max(v + l, 1e-5);
}

fn fresnel_schlick(f0: vec3<f32>, cos_theta: f32) -> vec3<f32> {
    return f0 + (vec3<f32>(1.0) - f0) * pow5(1.0 - cos_theta);
}

fn fresnel_rough(f0: vec3<f32>, cos_theta: f32, roughness: f32) -> vec3<f32> {
    return f0 + (max(vec3<f32>(1.0 - roughness), f0) - f0) * pow5(1.0 - cos_theta);
}

fn diffuse_burley(n_dot_v: f32, n_dot_l: f32, l_dot_h: f32, roughness: f32) -> f32 {
    let f90 = 0.5 + 2.0 * l_dot_h * l_dot_h * roughness;
    let light = 1.0 + (f90 - 1.0) * pow5(1.0 - n_dot_l);
    let view = 1.0 + (f90 - 1.0) * pow5(1.0 - n_dot_v);
    return light * view * INV_PI;
}

fn distribution_charlie(n_dot_h: f32, roughness: f32) -> f32 {
    let inv = 1.0 / max(roughness, 0.05);
    let sin2 = max(1.0 - n_dot_h * n_dot_h, 0.0078125);
    return (2.0 + inv) * pow(sin2, inv * 0.5) / (2.0 * PI);
}

fn visibility_neubelt(n_dot_v: f32, n_dot_l: f32) -> f32 {
    return 1.0 / max(4.0 * (n_dot_l + n_dot_v - n_dot_l * n_dot_v), 1e-4);
}

fn shade_light(s: Surface, l: vec3<f32>, radiance: vec3<f32>) -> vec3<f32> {
    let n_dot_l = saturate_dot(s.normal, l);
    if n_dot_l <= 0.0 {
        return vec3<f32>(0.0);
    }
    let h = normalize(s.view + l);
    let n_dot_v = max(abs(dot(s.normal, s.view)), 1e-4);
    let n_dot_h = saturate_dot(s.normal, h);
    let l_dot_h = saturate_dot(l, h);
    let fresnel = fresnel_schlick(s.f0, l_dot_h);
    let specular = fresnel * distribution_ggx(n_dot_h, s.roughness) * visibility_smith(n_dot_v, n_dot_l, s.roughness);
    var color = (s.diffuse * diffuse_burley(n_dot_v, n_dot_l, l_dot_h, s.roughness)) * (vec3<f32>(1.0) - fresnel) + specular;
    if (s.flags & FLAG_SHEEN) != 0u {
        color += s.sheen_color * distribution_charlie(n_dot_h, s.sheen_roughness) * visibility_neubelt(n_dot_v, n_dot_l);
    }
    if (s.flags & FLAG_CLEARCOAT) != 0u {
        let coat_n_dot_h = saturate_dot(s.geometric_normal, h);
        let coat_f = (0.04 + 0.96 * pow5(1.0 - l_dot_h)) * s.clearcoat.x;
        let coat = distribution_ggx(coat_n_dot_h, s.clearcoat.y) * visibility_smith(n_dot_v, n_dot_l, s.clearcoat.y);
        color = color * (1.0 - coat_f) + vec3<f32>(coat * coat_f);
    }
    return color * radiance * n_dot_l;
}

fn attenuation(distance: f32, radius: f32) -> f32 {
    let ratio = distance / radius;
    let window = clamp(1.0 - ratio * ratio * ratio * ratio, 0.0, 1.0);
    return window * window / max(distance * distance, 1e-4);
}

fn spot_factor(light: LocalLight, l: vec3<f32>) -> f32 {
    let c = dot(-l, light.direction);
    let t = clamp((c - light.cos_outer) / max(light.cos_inner - light.cos_outer, 1e-4), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

fn closest_on_rect(light: LocalLight, p: vec3<f32>) -> vec3<f32> {
    let forward = light.direction;
    var up = vec3<f32>(0.0, 1.0, 0.0);
    if abs(forward.y) > 0.99 {
        up = vec3<f32>(1.0, 0.0, 0.0);
    }
    let right = normalize(cross(up, forward));
    let real_up = cross(forward, right);
    let d = p - light.position;
    let x = clamp(dot(d, right), -light.size.x, light.size.x);
    let y = clamp(dot(d, real_up), -light.size.y, light.size.y);
    return light.position + right * x + real_up * y;
}

fn shade_local_light(s: Surface, index: u32) -> vec3<f32> {
    if index >= light_list.count {
        return vec3<f32>(0.0);
    }
    let light = light_list.lights[index];
    var target_point = light.position;
    if light.kind == LIGHT_RECT {
        target_point = closest_on_rect(light, s.position);
    }
    let to_light = target_point - s.position;
    let distance = length(to_light);
    if distance > light.radius {
        return vec3<f32>(0.0);
    }
    let l = to_light / max(distance, 1e-4);
    var strength = attenuation(distance, light.radius);
    switch light.kind {
        case LIGHT_SPOT: {
            strength *= spot_factor(light, l);
        }
        case LIGHT_RECT: {
            strength *= clamp(dot(-l, light.direction), 0.0, 1.0);
        }
        default: {}
    }
    return shade_light(s, l, light.color * strength);
}

fn cluster_index(frag: vec2<f32>, view_depth: f32) -> u32 {
    let slice = log(view_depth / camera.near) / log(camera.far / camera.near) * f32(CLUSTER_Z);
    let z = u32(clamp(slice, 0.0, f32(CLUSTER_Z - 1u)));
    let xy = vec2<u32>(frag / camera.viewport * vec2<f32>(f32(CLUSTER_X), f32(CLUSTER_Y)));
    let x = min(xy.x, CLUSTER_X - 1u);
    let y = min(xy.y, CLUSTER_Y - 1u);
    return x + y * CLUSTER_X + z * CLUSTER_X * CLUSTER_Y;
}

var<private> poisson: array<vec2<f32>, 16> = array<vec2<f32>, 16>(
    vec2<f32>(-0.94201624, -0.39906216),
    vec2<f32>(0.94558609, -0.76890725),
    vec2<f32>(-0.094184101, -0.92938870),
    vec2<f32>(0.34495938, 0.29387760),
    vec2<f32>(-0.91588581, 0.45771432),
    vec2<f32>(-0.81544232, -0.87912464),
    vec2<f32>(-0.38277543, 0.27676845),
    vec2<f32>(0.97484398, 0.75648379),
    vec2<f32>(0.44323325, -0.97511554),
    vec2<f32>(0.53742981, -0.47373420),
    vec2<f32>(-0.26496911, -0.41893023),
    vec2<f32>(0.79197514, 0.19090188),
    vec2<f32>(-0.24188840, 0.99706507),
    vec2<f32>(-0.81409955, 0.91437590),
    vec2<f32>(0.19984126, 0.78641367),
    vec2<f32>(0.14383161, -0.14100790),
);

fn interleaved_noise(p: vec2<f32>) -> f32 {
    return fract(52.9829189 * fract(dot(p, vec2<f32>(0.06711056, 0.00583715))));
}

fn select_cascade(view_depth: f32) -> u32 {
    for (var i = 0u; i < sun.cascade_count; i++) {
        if view_depth < sun.cascade_splits[i] {
            return i;
        }
    }
    return sun.cascade_count;
}

fn sample_shadow(world: vec3<f32>, normal: vec3<f32>, view_depth: f32, frag: vec2<f32>) -> f32 {
    let cascade = select_cascade(view_depth);
    if cascade >= min(sun.cascade_count, MAX_CASCADES) {
        return 1.0;
    }
    let offset = normal * 0.02 * f32(cascade + 1u);
    let projected = sun.cascade_matrices[cascade] * vec4<f32>(world + offset, 1.0);
    let ndc = projected.xyz / projected.w;
    if ndc.z > 1.0 {
        return 1.0;
    }
    let uv = ndc.xy * vec2<f32>(0.5, -0.5) + vec2<f32>(0.5);
    let texel = 1.0 / vec2<f32>(textureDimensions(shadow_map));
    let angle = interleaved_noise(frag) * 2.0 * PI;
    let rot = mat2x2<f32>(cos(angle), sin(angle), -sin(angle), cos(angle));
    var sum = 0.0;
    for (var i = 0u; i < SHADOW_SAMPLES; i++) {
        let tap = uv + rot * poisson[i % 16u] * texel * 2.0;
        sum += textureSampleCompareLevel(shadow_map, shadow_sampler, tap, i32(cascade), ndc.z);
    }
    return sum / f32(SHADOW_SAMPLES);
}

fn environment(s: Surface) -> vec3<f32> {
    let n_dot_v = max(dot(s.normal, s.view), 0.0);
    let f = fresnel_rough(s.f0, n_dot_v, s.roughness);
    let irradiance = textureSampleLevel(irradiance_map, env_sampler, s.normal, 0.0).rgb;
    let r = reflect(-s.view, s.normal);
    let levels = f32(textureNumLevels(prefiltered_map) - 1u);
    let prefiltered = textureSampleLevel(prefiltered_map, env_sampler, r, s.roughness * levels).rgb;
    let ab = textureSampleLevel(brdf_lut, env_sampler, vec2<f32>(n_dot_v, s.roughness), 0.0).rg;
    let single = f * ab.x + ab.y;
    let energy = 1.0 - (ab.x + ab.y);
    let average = s.f0 + (vec3<f32>(1.0) - s.f0) / 21.0;
    let multi = single * average / (vec3<f32>(1.0) - energy * average) * energy;
    var color = (s.diffuse * (vec3<f32>(1.0) - single - multi) + multi) * irradiance + single * prefiltered;
    if (s.flags & FLAG_CLEARCOAT) != 0u {
        let coat = textureSampleLevel(prefiltered_map, env_sampler, reflect(-s.view, s.geometric_normal), s.clearcoat.y * levels).rgb;
        let coat_f = (0.04 + 0.96 * pow5(1.0 - n_dot_v)) * s.clearcoat.x;
        color = color * (1.0 - coat_f) + coat * coat_f;
    }
    return color * s.occlusion;
}

fn apply_fog(color: vec3<f32>, world: vec3<f32>) -> vec3<f32> {
    let to_point = world - camera.position;
    let distance = length(to_point);
    let dir = to_point / max(distance, 1e-4);
    let falloff = max(fog.height_falloff, 1e-4);
    let start = exp(-(camera.position.y - fog.height) * falloff);
    var amount = fog.density * start * distance;
    if abs(dir.y) > 1e-4 {
        amount = fog.density * start * (1.0 - exp(-distance * dir.y * falloff)) / (dir.y * falloff);
    }
    let transmittance = exp(-max(amount, 0.0));
    let scatter = pow(max(dot(dir, -sun.direction), 0.0), 8.0);
    return mix(mix(fog.color, sun.color, scatter * 0.5), color, transmittance);
}

fn load_surface(in: VertexOutput, front: bool) -> Surface {
    let m = materials[in.material];
    var s: Surface;
    let base = textureSample(base_color_tex, material_sampler, in.uv) * m.base_color * vec4<f32>(in.color.rgb, 1.0);
    let orm = textureSample(orm_tex, material_sampler, in.uv);
    s.position = in.world;
    s.view = normalize(camera.position - in.world);
    s.geometric_normal = normalize(in.normal) * select(-1.0, 1.0, front);
    s.normal = s.geometric_normal;
    if (m.flags & FLAG_NORMAL_MAP) != 0u {
        let packed = textureSample(normal_tex, material_sampler, in.uv).xyz * 2.0 - 1.0;
        let t = normalize(in.tangent.xyz - s.normal * dot(s.normal, in.tangent.xyz));
        let b = cross(s.normal, t) * in.tangent.w;
        let tbn = mat3x3<f32>(t, b, s.normal);
        s.normal = normalize(tbn * vec3<f32>(packed.xy * m.normal_scale, packed.z));
    }
    s.base_color = base.rgb;
    s.alpha = base.a;
    s.metallic = clamp(m.metallic * orm.b, 0.0, 1.0);
    s.roughness = clamp(m.roughness * orm.g, 0.045, 1.0);
    s.occlusion = mix(1.0, orm.r, m.occlusion);
    s.emissive = m.emissive;
    if (m.flags & FLAG_EMISSIVE_MAP) != 0u {
        s.emissive *= textureSample(emissive_tex, material_sampler, in.uv).rgb;
    }
    s.f0 = mix(vec3<f32>(0.04), s.base_color, s.metallic);
    s.diffuse = s.base_color * (1.0 - s.metallic);
    s.clearcoat = vec2<f32>(m.clearcoat.x, max(m.clearcoat.y, 0.045));
    s.sheen_color = m.sheen_color;
    s.sheen_roughness = m.sheen_roughness;
    s.flags = m.flags;
    return s;
}

fn aces(x: vec3<f32>) -> vec3<f32> {
    let a = x * (x * 2.51 + vec3<f32>(0.03));
    let b = x * (x * 2.43 + vec3<f32>(0.59)) + vec3<f32>(0.14);
    return clamp(a / b, vec3<f32>(0.0), vec3<f32>(1.0));
}

fn linear_to_srgb(c: vec3<f32>) -> vec3<f32> {
    let low = c * 12.92;
    let high = pow(c, vec3<f32>(1.0 / 2.4)) * 1.055 - vec3<f32>(0.055);
    return select(high, low, c <= vec3<f32>(0.0031308));
}

struct FragmentOutput {
    @location(0) color: vec4<f32>,
    @location(1) normal_roughness: vec4<f32>,
    @location(2) material: u32,
}

@fragment
fn fs_main(in: VertexOutput, @builtin(front_facing) front: bool) -> FragmentOutput {
    let s = load_surface(in, front);
    if (s.flags & FLAG_ALPHA_TEST) != 0u && s.alpha < materials[in.material].alpha_cutoff {
        discard;
    }
    var out: FragmentOutput;
    out.normal_roughness = vec4<f32>(s.normal * 0.5 + 0.5, s.roughness);
    out.material = in.material;
    if (s.flags & FLAG_UNLIT) != 0u {
        out.color = vec4<f32>(linear_to_srgb(s.base_color), s.alpha);
        return out;
    }
    var color = environment(s) + s.emissive;
    let shadow = sample_shadow(s.position, s.geometric_normal, in.view_depth, in.clip.xy);
    if shadow > 0.0 {
        color += shade_light(s, -sun.direction, sun.color * sun.intensity) * shadow;
    }
    let cluster = clusters[cluster_index(in.clip.xy, in.view_depth)];
    let count = min(cluster.count, MAX_LIGHTS_PER_CLUSTER);
    for (var i = 0u; i < count; i++) {
        color += shade_local_light(s, light_indices[cluster.offset + i]);
    }
    if USE_FOG {
        color = apply_fog(color, s.position);
    }
    color = aces(color * exp2(EXPOSURE_BIAS));
    out.color = vec4<f32>(linear_to_srgb(color), s.alpha);
    return out;
}

@fragment
fn fs_depth(@builtin(position) clip: vec4<f32>) -> @builtin(frag_depth) f32 {
    return clamp(clip.z, 0.0, 1.0);
}
