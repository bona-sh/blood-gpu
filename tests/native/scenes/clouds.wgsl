// Sea of clouds around mountain peaks. Tiling 3D noise, a weather map and an eroded height map are
// made in compute. Clouds are marched at half resolution and accumulated over frames.

struct View {
  to_world: mat4x4f,          // clip to world, camera at the origin
  previous: mat4x4f,          // world (relative to the current eye) to last frame's clip
  eye: vec4f,                 // kilometres, w: time
  sun: vec4f,                 // direction, w: brightness
  sun_color: vec4f,
  sky: array<vec4f, 3>,       // zenith, horizon, ground bounce
  layer: vec4f,               // bottom, top, coverage, extinction per km
  wind: vec4f,
  size: vec2u,
  frame: u32,
  steps: u32,
}
@group(0) @binding(0) var<uniform> view: View;
@group(0) @binding(1) var linear_repeat: sampler;
@group(0) @binding(2) var nearest_clamp: sampler;

const PI = 3.14159265358979;
const TERRAIN_SIZE = 48.0;     // km covered by the height map
override MAX_STEPS: i32 = 256;
override LIGHT_STEPS: i32 = 6;

fn pcg3d(p: vec3u) -> vec3u {
  var v = p * 1664525u + 1013904223u;
  v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
  v ^= v >> vec3u(16u);
  v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
  return v;
}
fn random3(p: vec3u) -> vec3f { return vec3f(pcg3d(p) >> vec3u(8u)) / 16777216.0; }
fn remap(v: f32, a: f32, b: f32, c: f32, d: f32) -> f32 { return c + (v - a) / (b - a) * (d - c); }

// ---- Noise volumes --------------------------------------------------------------------------

@group(0) @binding(3) var volume_out: texture_storage_3d<rgba8unorm, write>;

fn perlin(p: vec3f, period: u32) -> f32 {
  let cell = vec3u(floor(p));
  let f = fract(p);
  let u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
  var v: array<f32, 8>;
  for (var i = 0u; i < 8u; i++) {
    let c = vec3u(i & 1u, (i >> 1u) & 1u, i >> 2u);
    let g = random3((cell + c) % vec3u(period)) * 2.0 - 1.0;
    v[i] = dot(g, f - vec3f(c));
  }
  let x = vec4f(mix(v[0], v[1], u.x), mix(v[2], v[3], u.x), mix(v[4], v[5], u.x), mix(v[6], v[7], u.x));
  return mix(mix(x.x, x.y, u.y), mix(x.z, x.w, u.y), u.z);
}
// 1 at feature points, 0 far from them; repeats every `period` cells.
fn worley(p: vec3f, period: u32) -> f32 {
  let cell = vec3i(floor(p));
  let f = fract(p);
  var nearest = 1.0;
  for (var i = 0; i < 27; i++) {
    let o = vec3i(i % 3, (i / 3) % 3, i / 9) - 1;
    let c = vec3u((cell + o + i32(period)) % i32(period));
    let d = vec3f(o) + random3(c + vec3u(131u)) - f;
    nearest = min(nearest, dot(d, d));
  }
  return 1.0 - sqrt(nearest);
}
fn worley_fbm(p: vec3f, period: u32) -> f32 {
  return worley(p * f32(period), period) * 0.625 + worley(p * f32(period * 2u), period * 2u) * 0.25
       + worley(p * f32(period * 4u), period * 4u) * 0.125;
}

@compute @workgroup_size(4, 4, 4)
fn make_shape(@builtin(global_invocation_id) id: vec3u) {
  let p = (vec3f(id) + 0.5) / vec3f(textureDimensions(volume_out));
  var gradient = 0.0;
  var amp = 0.6;
  for (var i = 0u; i < 5u; i++) {
    let period = 4u << i;
    gradient += amp * perlin(p * f32(period), period);
    amp *= 0.52;
  }
  let billows = worley_fbm(p, 4u);
  let shape = remap(clamp(gradient * 0.85 + 0.5, 0.0, 1.0), 0.0, 1.0, billows * 0.75, 1.0);
  textureStore(volume_out, id, vec4f(shape, worley_fbm(p, 6u), worley_fbm(p, 12u), worley_fbm(p, 20u)));
}
@compute @workgroup_size(4, 4, 4)
fn make_detail(@builtin(global_invocation_id) id: vec3u) {
  let p = (vec3f(id) + 0.5) / vec3f(textureDimensions(volume_out));
  textureStore(volume_out, id, vec4f(worley_fbm(p, 2u), worley_fbm(p, 4u), worley_fbm(p, 7u), 1.0));
}

// ---- Height map and weather ---------------------------------------------------------------------

@group(0) @binding(4) var height_out: texture_storage_2d<r32float, write>;
@group(0) @binding(5) var normal_out: texture_storage_2d<rgba8snorm, write>;
@group(0) @binding(6) var weather_out: texture_storage_2d<rgba8unorm, write>;
@group(0) @binding(7) var heights: texture_2d<f32>;

// Value noise with its gradient: (value, d/dx, d/dy)
fn noise_d(p: vec2f) -> vec3f {
  let i = floor(p);
  let f = p - i;
  let u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
  let du = 30.0 * f * f * (f * (f - 2.0) + 1.0);
  let c = bitcast<vec2u>(vec2i(i));
  let a = random3(vec3u(c, 1u)).x;
  let b = random3(vec3u(c + vec2u(1u, 0u), 1u)).x;
  let d = random3(vec3u(c + vec2u(0u, 1u), 1u)).x;
  let e = random3(vec3u(c + vec2u(1u, 1u), 1u)).x;
  let k = a - b - d + e;
  return vec3f(a + (b - a) * u.x + (d - a) * u.y + k * u.x * u.y, du * (vec2f(b - a, d - a) + k * u.yx));
}

fn mountain(xz: vec2f) -> f32 {
  var p = xz * 0.21 + vec2f(3.7, 9.2);
  let turn = mat2x2f(vec2f(0.8, -0.6), vec2f(0.6, 0.8));
  var sum = 0.0;
  var amp = 1.0;
  var slope = vec2f(0.0);
  for (var i = 0; i < 13; i++) {
    let n = noise_d(p);
    slope += n.yz * 0.9;
    // Steep places take less of the small detail, which reads as erosion.
    sum += amp * n.x / (1.0 + dot(slope, slope));
    amp *= 0.5;
    p = turn * p * 2.0;
  }
  let massif = smoothstep(0.40, 0.72, noise_d(xz * 0.105 + vec2f(11.3, 4.9)).x);
  return 0.35 + sum * (0.7 + 2.35 * massif);
}

@compute @workgroup_size(8, 8)
fn make_height(@builtin(global_invocation_id) id: vec3u) {
  let size = vec2f(textureDimensions(height_out));
  let xz = ((vec2f(id.xy) + 0.5) / size - 0.5) * TERRAIN_SIZE;
  textureStore(height_out, id.xy, vec4f(mountain(xz), 0.0, 0.0, 0.0));
}
@compute @workgroup_size(8, 8)
fn make_normal(@builtin(global_invocation_id) id: vec3u) {
  let last = vec2i(textureDimensions(heights)) - 1;
  let p = vec2i(id.xy);
  let l = textureLoad(heights, max(p - vec2i(1, 0), vec2i(0)), 0).r;
  let r = textureLoad(heights, min(p + vec2i(1, 0), last), 0).r;
  let d = textureLoad(heights, max(p - vec2i(0, 1), vec2i(0)), 0).r;
  let u = textureLoad(heights, min(p + vec2i(0, 1), last), 0).r;
  let texel = TERRAIN_SIZE / f32(last.x + 1);
  textureStore(normal_out, p, vec4f(normalize(vec3f(l - r, 2.0 * texel, d - u)), 0.0));
}
@compute @workgroup_size(8, 8)
fn make_weather(@builtin(global_invocation_id) id: vec3u) {
  let size = textureDimensions(weather_out);
  let p = (vec2f(id.xy) + 0.5) / vec2f(size);
  let broad = perlin(vec3f(p * 6.0, 0.5), 6u) * 0.6 + perlin(vec3f(p * 14.0, 3.5), 14u) * 0.35 + perlin(vec3f(p * 30.0, 7.5), 30u) * 0.2;
  let cells = worley(vec3f(p * 18.0, 0.3), 18u) * 0.7 + worley(vec3f(p * 40.0, 0.3), 40u) * 0.3;
  textureStore(weather_out, id.xy, vec4f(clamp(broad + 0.5, 0.0, 1.0), clamp(cells, 0.0, 1.0), clamp(broad * 2.2 + cells * 0.9 - 0.25, 0.0, 1.0), 1.0));
}

// ---- Shared by the marching passes ------------------------------------------------------------

@group(0) @binding(8) var shape_volume: texture_3d<f32>;
@group(0) @binding(9) var detail_volume: texture_3d<f32>;
@group(0) @binding(10) var weather: texture_2d<f32>;
@group(0) @binding(11) var normals: texture_2d<f32>;

fn sky_color(d: vec3f) -> vec3f {
  let up = max(d.y, 0.0);
  var c = mix(view.sky[1].rgb, view.sky[0].rgb, 1.0 - exp(-up * 4.2));
  let mu = max(dot(d, view.sun.xyz), 0.0);
  c += view.sun_color.rgb * (0.035 * pow(mu, 6.0) * exp(-up * 3.0) + 0.10 * pow(mu, 80.0));
  return mix(c, view.sky[1].rgb * 0.9, smoothstep(0.0, -0.1, d.y));
}
// Bilinear fetch of an unfilterable r32float map through one gather.
fn height_at(xz: vec2f) -> f32 {
  let size = vec2f(textureDimensions(heights));
  let uv = xz / TERRAIN_SIZE + 0.5;
  let f = fract(uv * size - 0.5);
  let g = textureGather(0, heights, nearest_clamp, (floor(uv * size - 0.5) + 1.0) / size);
  return mix(mix(g.w, g.z, f.x), mix(g.x, g.y, f.x), f.y);
}
fn view_ray(ndc: vec2f) -> vec3f {
  let p = view.to_world * vec4f(ndc, 1.0, 1.0);
  return normalize(p.xyz / p.w);
}

fn cloud_density(p: vec3f, fine: bool) -> f32 {
  let h = (p.y - view.layer.x) / (view.layer.y - view.layer.x);
  if (h <= 0.0 || h >= 1.0) { return 0.0; }
  let q = p + view.wind.xyz * view.eye.w;
  let w = textureSampleLevel(weather, linear_repeat, q.xz / 46.0, 0.0);
  let top = mix(0.30, 1.0, w.b);
  let profile = smoothstep(0.0, 0.10, h) * (1.0 - smoothstep(top * 0.55, top, h));
  let coverage = clamp(view.layer.z * (0.45 + 0.75 * w.r + 0.30 * w.g), 0.0, 1.0) * profile;
  if (coverage <= 0.02) { return 0.0; }
  let s = textureSampleLevel(shape_volume, linear_repeat, q / vec3f(3.4, 2.9, 3.4), 0.0);
  let base = clamp(remap(s.r, 0.92 - 0.90 * dot(s.gba, vec3f(0.5, 0.3, 0.2)), 1.0, 0.0, 1.0), 0.0, 1.0);
  var d = clamp(remap(base, 1.0 - coverage, 1.0, 0.0, 1.0), 0.0, 1.0);
  if (d <= 0.0 || !fine) { return d; }
  let e = textureSampleLevel(detail_volume, linear_repeat, q / 0.62 + vec3f(0.0, view.eye.w * 0.01, 0.0), 0.0).rgb;
  let wisps = dot(e, vec3f(0.6, 0.25, 0.15));
  let erode = mix(wisps, 1.0 - wisps, clamp(h * 4.0, 0.0, 1.0)) * 0.62;
  d = clamp(remap(d, erode * (1.0 - d * 0.5), 1.0, 0.0, 1.0), 0.0, 1.0);
  return d;
}

// ---- Mountains, full resolution ----------------------------------------------------------------

@group(0) @binding(12) var color_out: texture_storage_2d<rgba16float, write>;
@group(0) @binding(13) var distance_out: texture_storage_2d<r32float, write>;

fn trace_terrain(origin: vec3f, dir: vec3f, limit: f32) -> f32 {
  var t = 0.02;
  if (origin.y > 4.2) { if (dir.y >= 0.0) { return -1.0; } t = (4.2 - origin.y) / dir.y; }
  var last = t;
  for (var i = 0; i < 260; i++) {
    let p = origin + dir * t;
    if (t > limit || (dir.y > 0.0 && p.y > 4.2)) { return -1.0; }
    let gap = p.y - height_at(p.xz);
    if (gap < 0.0) {
      var lo = last;
      var hi = t;
      for (var k = 0; k < 8; k++) {
        let mid = 0.5 * (lo + hi);
        let m = origin + dir * mid;
        if (m.y < height_at(m.xz)) { hi = mid; } else { lo = mid; }
      }
      return hi;
    }
    last = t;
    t += max(gap * 0.30, 0.0006 * t + 0.002);
  }
  return -1.0;
}

fn sun_visibility(p: vec3f) -> f32 {
  var light = 1.0;
  var t = 0.03;
  for (var i = 0; i < 70; i++) {
    let q = p + view.sun.xyz * t;
    if (q.y > 4.2) { break; }
    let gap = q.y - height_at(q.xz);
    light = min(light, 0.5 + 0.5 * gap / (t * 0.012));
    if (light <= 0.0) { return 0.0; }
    t += clamp(gap * 0.6, 0.012, 0.6);
  }
  light = light * light * (3.0 - 2.0 * light);
  var depth = 0.0;
  for (var i = 0; i < 6; i++) {
    let q = p + view.sun.xyz * (0.15 + f32(i) * 0.45);
    depth += cloud_density(q, false) * 0.45;
  }
  return light * exp(-depth * view.layer.w * 0.35);
}

@compute @workgroup_size(8, 8)
fn terrain(@builtin(global_invocation_id) id: vec3u) {
  if (any(id.xy >= view.size)) { return; }
  let ndc = (vec2f(id.xy) + 0.5) / vec2f(view.size) * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let dir = view_ray(ndc);
  let t = trace_terrain(view.eye.xyz, dir, 30.0);
  if (t < 0.0) {
    var c = sky_color(dir);
    c += view.sun_color.rgb * 30.0 * smoothstep(cos(0.012), cos(0.009), dot(dir, view.sun.xyz));
    textureStore(color_out, id.xy, vec4f(c, 1.0));
    textureStore(distance_out, id.xy, vec4f(1e4, 0.0, 0.0, 0.0));
    return;
  }
  let p = view.eye.xyz + dir * t;
  let uv = p.xz / TERRAIN_SIZE + 0.5;
  var n = normalize(textureSampleLevel(normals, linear_repeat, uv, 0.0).xyz);
  let bump = noise_d(p.xz * 60.0).yz * 0.5 + noise_d(p.xz * 171.0).yz * 0.35;
  let rough_n = normalize(n - vec3f(bump.x, 0.0, bump.y) * 0.16 * exp(-t * 0.10));
  let strata = noise_d(vec2f(p.y * 14.0 + noise_d(p.xz * 2.0).x * 3.0, p.x * 0.7)).x;
  let rock = mix(vec3f(0.115, 0.098, 0.088), vec3f(0.235, 0.205, 0.180), strata);
  let snow_line = 1.25 + 0.5 * noise_d(p.xz * 1.7).x;
  let snow = smoothstep(0.52, 0.72, rough_n.y + 0.10 * (p.y - 2.0)) * smoothstep(snow_line, snow_line + 0.45, p.y);
  let albedo = mix(rock, vec3f(0.86, 0.89, 0.93), snow);
  n = normalize(mix(rough_n, n, snow * 0.65));
  let sun = view.sun.xyz;
  let visible = sun_visibility(p + n * 0.004);
  let diffuse = max(dot(n, sun), 0.0) * visible;
  let ambient = mix(view.sky[2].rgb, view.sky[0].rgb * 1.5, n.y * 0.5 + 0.5);
  let half_dir = normalize(sun - dir);
  let glitter = snow * pow(max(dot(n, half_dir), 0.0), 40.0) * 0.35 * visible;
  var c = albedo * (view.sun_color.rgb * diffuse + ambient) / PI * 1.6 + view.sun_color.rgb * glitter * 0.3;
  c = mix(sky_color(normalize(vec3f(dir.x, 0.02, dir.z))), c, exp(-t * 0.022));
  textureStore(color_out, id.xy, vec4f(c, 1.0));
  textureStore(distance_out, id.xy, vec4f(t, 0.0, 0.0, 0.0));
}

// ---- Clouds, half resolution --------------------------------------------------------------------

@group(0) @binding(14) var scene_distance: texture_2d<f32>;

fn sub_pixel(frame: u32) -> vec2u {
  let order = array<vec2u, 4>(vec2u(0u, 0u), vec2u(1u, 1u), vec2u(1u, 0u), vec2u(0u, 1u));
  return order[frame & 3u];
}
fn henyey(mu: f32, g: f32) -> f32 { return (1.0 - g * g) / (4.0 * PI * pow(1.0 + g * g - 2.0 * g * mu, 1.5)); }

struct March { light: vec3f, through: f32, depth: f32 }

fn light_depth(p: vec3f) -> f32 {
  var sum = 0.0;
  var t = 0.0;
  var step = 0.035;
  for (var i = 0; i < LIGHT_STEPS; i++) {
    let q = p + view.sun.xyz * (t + step * 0.5);
    sum += cloud_density(q, i < 2) * step;
    t += step;
    step *= 1.9;
  }
  return sum * view.layer.w;
}

fn march_clouds(dir: vec3f, limit: f32, jitter: f32) -> March {
  var result = March(vec3f(0.0), 1.0, 1e4);
  let eye = view.eye.xyz;
  let inv = 1.0 / select(dir.y, 1e-5, abs(dir.y) < 1e-5);
  let a = (view.layer.x - eye.y) * inv;
  let b = (view.layer.y - eye.y) * inv;
  let start = max(min(a, b), 0.05);
  let end = min(min(max(a, b), limit), 60.0);
  if (end <= start) { return result; }
  let mu = dot(dir, view.sun.xyz);
  var phases: array<f32, 3>;
  for (var o = 0; o < 3; o++) {
    let k = pow(0.55, f32(o));
    phases[o] = mix(henyey(mu, 0.72 * k), henyey(mu, -0.22 * k), 0.38);
  }
  var t = start + jitter * (0.012 + 0.0065 * start);
  var weighted = 0.0;
  var weight = 0.0;
  let steps = min(i32(view.steps), MAX_STEPS);
  for (var i = 0; i < steps; i++) {
    if (t >= end || result.through < 0.008) { break; }
    let step = 0.012 + 0.0065 * t;
    let p = eye + dir * t;
    let coarse = cloud_density(p, false);
    if (coarse <= 0.0) { t += step * 2.5; continue; }
    let d = cloud_density(p, true);
    if (d > 0.001) {
      let h = clamp((p.y - view.layer.x) / (view.layer.y - view.layer.x), 0.0, 1.0);
      let shadow = light_depth(p);
      var sunlight = 0.0;
      var reach = 1.0;
      var energy = 1.0;
      for (var o = 0; o < 3; o++) {
        sunlight += energy * phases[o] * exp(-shadow * reach);
        reach *= 0.28;
        energy *= 0.55;
      }
      let powder = 1.0 - 0.55 * exp(-d * view.layer.w * 0.18);
      let ambient = mix(view.sky[2].rgb, view.sky[0].rgb * 1.15, 0.25 + 0.75 * h) * 0.24 * (0.35 + 0.65 * h);
      var source = view.sun_color.rgb * sunlight * powder * 2.1 + ambient;
      let fog = exp(-t * 0.018);
      source = mix(sky_color(normalize(vec3f(dir.x, 0.02, dir.z))), source, fog);
      let absorbed = exp(-d * view.layer.w * step);
      let part = result.through * (1.0 - absorbed);
      result.light += part * source;
      result.through *= absorbed;
      weighted += part * t;
      weight += part;
    }
    t += step;
  }
  if (weight > 0.001) { result.depth = weighted / weight; }
  if (result.through < 0.012) { result.through = 0.0; }
  return result;
}

@compute @workgroup_size(8, 8)
fn clouds(@builtin(global_invocation_id) id: vec3u) {
  if (any(id.xy >= textureDimensions(color_out))) { return; }
  let full = min(id.xy * 2u + sub_pixel(view.frame), view.size - 1u);
  let ndc = (vec2f(full) + 0.5) / vec2f(view.size) * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let noise = fract(52.9829189 * fract(dot(vec2f(id.xy), vec2f(0.06711056, 0.00583715))) + f32(view.frame % 64u) * 0.61803399);
  let m = march_clouds(view_ray(ndc), textureLoad(scene_distance, full, 0).r, noise);
  textureStore(color_out, id.xy, vec4f(m.light, m.through));
  textureStore(distance_out, id.xy, vec4f(m.depth, 0.0, 0.0, 0.0));
}

// ---- Temporal accumulation at full resolution ------------------------------------------------------

@group(0) @binding(15) var fresh: texture_2d<f32>;
@group(0) @binding(16) var history: texture_2d<f32>;
@group(0) @binding(17) var linear_clamp: sampler;
@group(0) @binding(18) var land_distance: texture_2d<f32>;

@compute @workgroup_size(8, 8)
fn accumulate(@builtin(global_invocation_id) id: vec3u) {
  if (any(id.xy >= view.size)) { return; }
  let half_size = vec2i(textureDimensions(fresh));
  let offset = vec2f(sub_pixel(view.frame));
  let at = (vec2f(id.xy) - offset) * 0.5;       // position in fresh texels
  let nearest = clamp(vec2i(round(at)), vec2i(0), half_size - 1);
  // Samples whose ray ended on other ground than this pixel's say little about it: weigh them down,
  // or ridges get an outline.
  let ground = textureLoad(land_distance, id.xy, 0).r;
  var current = vec4f(0.0);
  var mean = vec4f(0.0);
  var square = vec4f(0.0);
  var total = vec2f(0.0);
  for (var y = -1; y <= 1; y++) {
    for (var x = -1; x <= 1; x++) {
      let q = clamp(nearest + vec2i(x, y), vec2i(0), half_size - 1);
      let c = textureLoad(fresh, q, 0);
      let other = textureLoad(land_distance, min(q * 2 + vec2i(offset), vec2i(view.size) - 1), 0).r;
      let same = 1.0 / (1.0 + 400.0 * pow(log(other / ground), 2.0));
      let near = max(1.0 - abs(vec2f(q) - at), vec2f(0.0));
      let w = vec2f((near.x * near.y + 1e-4) * same, same + 1e-4);
      current += c * w.x;
      mean += c * w.y;
      square += c * c * w.y;
      total += w;
    }
  }
  current /= total.x;
  mean /= total.y;
  square /= total.y;
  let spread = sqrt(max(square - mean * mean, vec4f(0.0))) * 1.6 + 0.01;
  let ndc = (vec2f(id.xy) + 0.5) / vec2f(view.size) * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let distance = min(textureLoad(scene_distance, nearest, 0).r, 200.0);
  let before = view.previous * vec4f(view_ray(ndc) * distance, 1.0);
  let uv = before.xy / before.w * vec2f(0.5, -0.5) + 0.5;
  let exact = all((id.xy & vec2u(1u)) == sub_pixel(view.frame));
  var blend = select(0.05, 0.16, exact);
  if (view.frame == 0u || any(uv < vec2f(0.0)) || any(uv > vec2f(1.0)) || before.w <= 0.0) { blend = 1.0; }
  let old = clamp(textureSampleLevel(history, linear_clamp, uv, 0.0), mean - spread, mean + spread);
  textureStore(color_out, id.xy, mix(old, current, blend));
}

@fragment fn composite_fs(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let p = vec2i(position.xy);
  let c = textureLoad(history, p, 0);
  return vec4f(textureLoad(fresh, p, 0).rgb * c.a + c.rgb, 1.0);
}
@vertex fn composite_vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  return vec4f(vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0, 0.0, 1.0);
}
