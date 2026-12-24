// FFT ocean: three cascades of a directional JONSWAP spectrum, Stockham butterflies over storage
// textures, displacement/derivative/foam maps with mips, and a displaced fan mesh.

struct Ocean {
  view_proj: mat4x4f,
  inv_view_proj: mat4x4f,
  eye: vec4f,                    // w: time
  sun: vec4f,                    // direction, w: intensity
  heading: vec4f,                // view direction on the water plane (x, z), half angle, radius growth
  wind: vec4f,                   // direction (x, z), speed, fetch
  cascades: array<vec4f, 3>,     // patch size, lowest k, highest k, choppiness
  grid: vec2u,
  viewport: vec2f,
}
@group(0) @binding(0) var<uniform> ocean: Ocean;

struct Stage { index: u32, vertical: u32, pad: vec2u }
@group(1) @binding(0) var<uniform> stage: Stage;

override LOG_SIZE: u32 = 9u;
const PI = 3.14159265358979;
const GRAVITY = 9.81;

fn fft_size() -> u32 { return 1u << LOG_SIZE; }
fn cmul(a: vec2f, b: vec2f) -> vec2f { return vec2f(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x); }
fn pcg(v: u32) -> u32 {
  let s = v * 747796405u + 2891336453u;
  let w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
  return (w >> 22u) ^ w;
}

// ---- Spectrum ---------------------------------------------------------------------------------

@group(0) @binding(1) var spectrum_out: texture_storage_2d_array<rgba32float, write>;
@group(0) @binding(2) var butterfly_out: texture_storage_2d<rgba32float, write>;

fn wave_vector(id: vec2u, cascade: u32) -> vec2f {
  let half = i32(fft_size() / 2u);
  let n = vec2i(id);
  return vec2f(select(n, n - 2 * half, n >= vec2i(half))) * (2.0 * PI / ocean.cascades[cascade].x);
}

fn gaussian(id: vec2u, cascade: u32) -> vec2f {
  let h = pcg(id.x + pcg(id.y + pcg(cascade + 11u)));
  let u = vec2f(f32((h >> 8u) + 1u), f32(pcg(h) >> 8u)) / 16777217.0;
  let r = sqrt(-2.0 * log(u.x));
  return r * vec2f(cos(2.0 * PI * u.y), sin(2.0 * PI * u.y));
}

fn jonswap(k: vec2f) -> f32 {
  let len = length(k);
  let omega = sqrt(GRAVITY * len);
  let speed = ocean.wind.z;
  let fetch = ocean.wind.w;
  let alpha = 0.076 * pow(speed * speed / (fetch * GRAVITY), 0.22);
  let peak = 22.0 * pow(GRAVITY * GRAVITY / (speed * fetch), 1.0 / 3.0);
  let sigma = select(0.09, 0.07, omega <= peak);
  let r = exp(-(omega - peak) * (omega - peak) / (2.0 * sigma * sigma * peak * peak));
  let energy = alpha * GRAVITY * GRAVITY / pow(omega, 5.0) * exp(-1.25 * pow(peak / omega, 4.0)) * pow(3.3, r);
  // Waves near the peak follow the wind closely, short ones spread out.
  let along = dot(k / len, ocean.wind.xy);
  let sharp = mix(1.0, 7.0, exp(-0.5 * abs(omega / peak - 1.0)));
  let spread = pow(max(along * 0.5 + 0.5, 0.0), sharp) * sqrt(sharp + 0.5) / 3.5449;
  let d_omega = 0.5 * GRAVITY / omega;
  return energy * spread * d_omega / len * exp(-len * len * 0.0001);
}

fn initial(id: vec2u, cascade: u32) -> vec2f {
  let k = wave_vector(id, cascade);
  let len = length(k);
  let c = ocean.cascades[cascade];
  if (len < c.y || len >= c.z) { return vec2f(0.0); }
  let dk = 2.0 * PI / c.x;
  return gaussian(id, cascade) * sqrt(jonswap(k) * 0.5) * dk;
}

@compute @workgroup_size(8, 8, 3)
fn make_spectrum(@builtin(global_invocation_id) id: vec3u) {
  let mask = fft_size() - 1u;
  let mirrored = (fft_size() - id.xy) & vec2u(mask);
  let a = initial(id.xy, id.z);
  let b = initial(mirrored, id.z);
  textureStore(spectrum_out, id.xy, id.z, vec4f(a, b.x, -b.y));
}

// Column s, row i: twiddle factor and the two source rows of output i in Stockham stage s.
@compute @workgroup_size(1, 64)
fn make_butterflies(@builtin(global_invocation_id) id: vec3u) {
  let span = 1u << id.x;
  let r = id.y % (2u * span);
  let k = r % span;
  let j = id.y / (2u * span) * span + k;
  let angle = PI * f32(k) / f32(span);
  let side = select(-1.0, 1.0, r < span);
  textureStore(butterfly_out, id.xy, vec4f(side * vec2f(cos(angle), sin(angle)), f32(j), f32(j + fft_size() / 2u)));
}

// ---- Time step and FFT ------------------------------------------------------------------------

@group(0) @binding(3) var spectrum: texture_2d_array<f32>;
@group(0) @binding(4) var butterflies: texture_2d<f32>;
@group(0) @binding(5) var field_in: texture_2d_array<f32>;
@group(0) @binding(6) var field_out: texture_storage_2d_array<rgba32float, write>;

// Eight real fields travel as four complex ones: a + i b with a and b real after the transform.
@compute @workgroup_size(8, 8, 3)
fn evolve(@builtin(global_invocation_id) id: vec3u) {
  let k = wave_vector(id.xy, id.z);
  let len = max(length(k), 1e-6);
  let s = textureLoad(spectrum, id.xy, id.z, 0);
  let phase = sqrt(GRAVITY * len) * ocean.eye.w;
  let e = vec2f(cos(phase), sin(phase));
  let h = cmul(s.xy, e) + cmul(s.zw, vec2f(e.x, -e.y));
  let ih = vec2f(-h.y, h.x);
  let d = k / len;
  // Displacement towards the crests: D = i k/|k| h; derivatives multiply by i k again.
  let dx = ih * d.x;
  let dz = ih * d.y;
  let height_x = ih * k.x;
  let height_z = ih * k.y;
  let dxx = -h * d.x * k.x;
  let dzz = -h * d.y * k.y;
  let dxz = -h * d.x * k.y;
  let i_times = mat2x2f(vec2f(0.0, 1.0), vec2f(-1.0, 0.0));
  textureStore(field_out, id.xy, id.z * 2u, vec4f(dx + i_times * dz, h + i_times * dxz));
  textureStore(field_out, id.xy, id.z * 2u + 1u, vec4f(height_x + i_times * height_z, dxx + i_times * dzz));
}

@compute @workgroup_size(8, 8, 6)
fn fft_pass(@builtin(global_invocation_id) id: vec3u) {
  let along = select(id.x, id.y, stage.vertical == 1u);
  let b = textureLoad(butterflies, vec2u(stage.index, along), 0);
  var p = id.xy;
  var q = id.xy;
  if (stage.vertical == 1u) { p.y = u32(b.z); q.y = u32(b.w); } else { p.x = u32(b.z); q.x = u32(b.w); }
  let x = textureLoad(field_in, p, id.z, 0);
  let y = textureLoad(field_in, q, id.z, 0);
  textureStore(field_out, id.xy, id.z, x + vec4f(cmul(b.xy, y.xy), cmul(b.xy, y.zw)));
}

@group(0) @binding(7) var displacement_out: texture_storage_2d_array<rgba16float, write>;
@group(0) @binding(8) var derivative_out: texture_storage_2d_array<rgba16float, write>;
@group(0) @binding(9) var foam_state: texture_storage_2d_array<r32float, read_write>;

@compute @workgroup_size(8, 8, 3)
fn assemble(@builtin(global_invocation_id) id: vec3u) {
  let a = textureLoad(field_in, id.xy, id.z * 2u, 0);
  let b = textureLoad(field_in, id.xy, id.z * 2u + 1u, 0);
  let chop = ocean.cascades[id.z].w;
  let jacobian = (1.0 + chop * b.z) * (1.0 + chop * b.w) - chop * chop * a.w * a.w;
  let fresh = smoothstep(0.0, 1.0, (0.80 - jacobian) * 2.2);
  let old = textureLoad(foam_state, id.xy, id.z).r;
  let foam = max(old * 0.988 - 0.0005, fresh);
  textureStore(foam_state, id.xy, id.z, vec4f(foam, 0.0, 0.0, 0.0));
  textureStore(displacement_out, id.xy, id.z, vec4f(chop * a.x, a.z, chop * a.y, foam));
  textureStore(derivative_out, id.xy, id.z, vec4f(b.xy, chop * b.zw));
}

@group(0) @binding(10) var finer: texture_2d_array<f32>;
@compute @workgroup_size(8, 8, 3)
fn make_mip(@builtin(global_invocation_id) id: vec3u) {
  if (any(id.xy >= textureDimensions(displacement_out))) { return; }
  var sum = vec4f(0.0);
  for (var i = 0u; i < 4u; i++) { sum += textureLoad(finer, id.xy * 2u + vec2u(i & 1u, i >> 1u), id.z, 0); }
  textureStore(displacement_out, id.xy, id.z, sum * 0.25);
}

// ---- Sky: single scattering plus a cloud layer, in a longitude/latitude map ----------------------

@group(0) @binding(11) var sky_out: texture_storage_2d<rgba16float, write>;

const PLANET = 6360e3;
const AIR_TOP = 6420e3;
const RAYLEIGH = vec3f(5.802e-6, 13.558e-6, 33.1e-6);
const MIE = 4.6e-6;
const OZONE = vec3f(0.65e-6, 1.881e-6, 0.085e-6);

fn exit_distance(p: vec3f, d: vec3f, radius: f32) -> f32 {
  let b = dot(p, d);
  let c = dot(p, p) - radius * radius;
  return -b + sqrt(max(b * b - c, 0.0));
}
fn density(p: vec3f) -> vec3f {
  let h = max(length(p) - PLANET, 0.0);
  return vec3f(exp(-h / 8000.0), exp(-h / 1200.0), max(0.0, 1.0 - abs(h - 25000.0) / 15000.0));
}
fn extinction(depth: vec3f) -> vec3f { return exp(-(RAYLEIGH * depth.x + MIE * 1.11 * depth.y + OZONE * depth.z)); }
fn sun_transmittance(p: vec3f) -> vec3f {
  // Below the horizon only when the planet really is in the way.
  let b = dot(p, ocean.sun.xyz);
  let miss = dot(p, p) - b * b;
  if (b < 0.0 && miss < PLANET * PLANET * 0.99999) { return vec3f(0.0); }
  let step = exit_distance(p, ocean.sun.xyz, AIR_TOP) / 12.0;
  var depth = vec3f(0.0);
  for (var i = 0; i < 12; i++) { depth += density(p + ocean.sun.xyz * step * (f32(i) + 0.5)) * step; }
  return extinction(depth);
}

fn atmosphere(dir: vec3f) -> vec3f {
  let origin = vec3f(0.0, PLANET + 20.0, 0.0);
  let mu = dot(dir, ocean.sun.xyz);
  let phase_r = 3.0 / (16.0 * PI) * (1.0 + mu * mu);
  let g = 0.78;
  let phase_m = 3.0 / (8.0 * PI) * (1.0 - g * g) * (1.0 + mu * mu) / ((2.0 + g * g) * pow(1.0 + g * g - 2.0 * g * mu, 1.5));
  let far = exit_distance(origin, dir, AIR_TOP);
  var depth = vec3f(0.0);
  var light = vec3f(0.0);
  var last = 0.0;
  for (var i = 1; i <= 32; i++) {
    let t = far * pow(f32(i) / 32.0, 2.0);
    let step = t - last;
    let p = origin + dir * (last + step * 0.5);
    last = t;
    let d = density(p) * step;
    depth += d * 0.5;
    let through = extinction(depth) * sun_transmittance(p);
    depth += d * 0.5;
    light += through * (d.x * RAYLEIGH * phase_r + d.y * MIE * phase_m);
    light += extinction(depth) * d.x * RAYLEIGH * 0.02 * vec3f(0.55, 0.7, 1.0);   // stands in for multiple scattering
  }
  return light * ocean.sun.w;
}

fn value_noise(p: vec2f) -> f32 {
  let i = floor(p);
  let f = p - i;
  let u = f * f * (3.0 - 2.0 * f);
  let c = vec2u(vec2i(i));
  var h: array<f32, 4>;
  for (var n = 0u; n < 4u; n++) { h[n] = f32(pcg(c.x + (n & 1u) + pcg(c.y + (n >> 1u))) >> 8u) / 16777216.0; }
  return mix(mix(h[0], h[1], u.x), mix(h[2], h[3], u.x), u.y);
}
fn fbm(p: vec2f, octaves: u32) -> f32 {
  var q = p;
  var sum = 0.0;
  var amp = 0.5;
  let turn = mat2x2f(vec2f(0.8, 0.6), vec2f(-0.6, 0.8));
  for (var i = 0u; i < octaves; i++) {
    sum += amp * value_noise(q);
    q = turn * q * 2.03 + 17.0;
    amp *= 0.5;
  }
  return sum;
}
fn cloud_cover(p: vec2f) -> f32 {
  let warp = vec2f(fbm(p * 0.7 + 3.0, 4u), fbm(p * 0.7 + 40.0, 4u));
  return smoothstep(0.50, 0.86, fbm(p * vec2f(0.8, 1.5) + warp * 1.4, 8u) + 0.05);
}

fn sky_direction(uv: vec2f) -> vec3f {
  let azimuth = (uv.x - 0.5) * 2.0 * PI;
  let e = uv.y * uv.y * 0.5 * PI;       // more rows near the horizon
  return vec3f(cos(e) * sin(azimuth), sin(e), cos(e) * cos(azimuth));
}

@compute @workgroup_size(8, 8)
fn make_sky(@builtin(global_invocation_id) id: vec3u) {
  let size = textureDimensions(sky_out);
  if (any(id.xy >= size)) { return; }
  let dir = sky_direction((vec2f(id.xy) + 0.5) / vec2f(size));
  var c = atmosphere(dir);
  if (dir.y > 0.012) {
    let p = dir.xz / (dir.y + 0.06) * 1.15 + vec2f(7.0, 3.0);
    let cover = cloud_cover(p);
    let toward = normalize(ocean.sun.xz) * 0.10;
    let shade = exp(-2.4 * cloud_cover(p + toward) - 1.2 * cloud_cover(p + toward * 2.5));
    let sun_color = sun_transmittance(vec3f(0.0, PLANET + 6000.0, 0.0)) * ocean.sun.w;
    let forward = pow(max(dot(dir, ocean.sun.xyz), 0.0), 6.0);
    let lit = sun_color * (0.035 + 0.16 * forward) * (0.12 + shade) + c * 0.55;
    c = mix(c, lit, cover * 0.85 * smoothstep(0.012, 0.14, dir.y));
  }
  textureStore(sky_out, id.xy, vec4f(c, 1.0));
}

// ---- Drawing ----------------------------------------------------------------------------------

@group(0) @binding(12) var sky: texture_2d<f32>;
@group(0) @binding(13) var sky_sampler: sampler;
@group(0) @binding(14) var displacement: texture_2d_array<f32>;
@group(0) @binding(15) var derivatives: texture_2d_array<f32>;
@group(0) @binding(16) var wave_sampler: sampler;

fn sample_sky(dir: vec3f, lod: f32) -> vec3f {
  let e = asin(clamp(dir.y, 0.0, 1.0));
  let uv = vec2f(atan2(dir.x, dir.z) / (2.0 * PI) + 0.5, sqrt(e / (0.5 * PI)));
  return textureSampleLevel(sky, sky_sampler, uv, lod).rgb;
}

struct SkyVarying { @builtin(position) position: vec4f, @location(0) ndc: vec2f }
@vertex fn sky_vs(@builtin(vertex_index) i: u32) -> SkyVarying {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0;
  return SkyVarying(vec4f(p, 1.0, 1.0), p);
}
@fragment fn sky_fs(v: SkyVarying) -> @location(0) vec4f {
  let far = ocean.inv_view_proj * vec4f(v.ndc, 1.0, 1.0);
  let dir = normalize(far.xyz / far.w - ocean.eye.xyz);
  var c = sample_sky(dir, 0.0);
  let mu = dot(dir, ocean.sun.xyz);
  let disk = smoothstep(cos(0.0105), cos(0.0085), mu);
  c += disk * 40.0 * vec3f(1.0, 0.62, 0.30) * smoothstep(-0.002, 0.004, dir.y);
  return vec4f(c, 1.0);
}

struct Water {
  @builtin(position) position: vec4f,
  @location(0) world: vec3f,
  @location(1) flat_xz: vec2f,
  @location(2) height: f32,
}

@vertex fn water_vs(@builtin(vertex_index) index: u32) -> Water {
  let column = index % ocean.grid.x;
  let row = index / ocean.grid.x;
  let half_angle = ocean.heading.z;
  let angle = (f32(column) / f32(ocean.grid.x - 1u) * 2.0 - 1.0) * half_angle;
  let radius = 0.4 * pow(ocean.heading.w, f32(row));
  let f = ocean.heading.xy;
  let dir = f * cos(angle) + vec2f(-f.y, f.x) * sin(angle);
  let xz = ocean.eye.xz + dir * radius;
  let spacing = radius * max(2.0 * half_angle / f32(ocean.grid.x), (ocean.heading.w - 1.0) * 0.7);
  var offset = vec3f(0.0);
  for (var c = 0; c < 3; c++) {
    let patch_size = ocean.cascades[c].x;
    let lod = max(log2(spacing * f32(fft_size()) / patch_size), 0.0);
    offset += textureSampleLevel(displacement, wave_sampler, xz / patch_size, c, lod).xyz;
  }
  offset *= 1.0 - smoothstep(4000.0, 12000.0, radius);
  let world = vec3f(xz.x, 0.0, xz.y) + offset;
  return Water(ocean.view_proj * vec4f(world, 1.0), world, xz, offset.y);
}

fn foam_pattern(p: vec2f) -> f32 {
  // Distance to the nearest feature points, twice, gives soapy cells.
  var result = 1.0;
  var scale = 1.6;
  for (var o = 0; o < 2; o++) {
    let q = p * scale;
    let cell = floor(q);
    var nearest = 1.0;
    for (var y = -1; y <= 1; y++) {
      for (var x = -1; x <= 1; x++) {
        let c = cell + vec2f(vec2i(x, y));
        let h = pcg(bitcast<u32>(i32(c.x)) + pcg(bitcast<u32>(i32(c.y))));
        let point = c + vec2f(f32(h & 0xffffu), f32(h >> 16u)) / 65536.0;
        nearest = min(nearest, distance(q, point));
      }
    }
    result *= 1.0 - nearest;
    scale *= 2.7;
  }
  return result;
}

@fragment fn water_fs(v: Water) -> @location(0) vec4f {
  let ddx_xz = dpdx(v.flat_xz);
  let ddy_xz = dpdy(v.flat_xz);
  var d = vec4f(0.0);
  var foam = 0.0;
  let weights = array<f32, 3>(1.0, 0.9, 0.35);
  for (var c = 0; c < 3; c++) {
    let s = 1.0 / ocean.cascades[c].x;
    d += textureSampleGrad(derivatives, wave_sampler, v.flat_xz * s, c, ddx_xz * s, ddy_xz * s);
    foam += textureSampleGrad(displacement, wave_sampler, v.flat_xz * s, c, ddx_xz * s, ddy_xz * s).a * weights[c];
  }
  let to_eye = ocean.eye.xyz - v.world;
  let dist = length(to_eye);
  let view = to_eye / dist;
  var n = normalize(vec3f(-d.x / (1.0 + d.z), 1.0, -d.y / (1.0 + d.w)));
  let facing = dot(n, view);
  if (facing < 0.02) { n = normalize(n + view * (0.02 - facing)); }
  let sun = ocean.sun.xyz;
  let nv = max(dot(n, view), 0.02);

  // Waves too small for this pixel turn into roughness.
  let rough = mix(0.045, 0.20, 1.0 - exp(-dist * 0.0022));
  let a2 = pow(rough, 4.0);
  let h = normalize(sun + view);
  let nh = max(dot(n, h), 0.0);
  let nl = max(dot(n, sun), 0.0);
  let dd = nh * nh * (a2 - 1.0) + 1.0;
  let visibility = 0.5 / (nl * sqrt(nv * nv * (1.0 - a2) + a2) + nv * sqrt(nl * nl * (1.0 - a2) + a2) + 1e-5);
  let fresnel_sun = 0.02 + 0.98 * pow(1.0 - max(dot(view, h), 0.0), 5.0);
  let sun_color = vec3f(1.0, 0.60, 0.30) * ocean.sun.w * 0.25;
  let glint = sun_color * min(a2 / (PI * dd * dd) * visibility * fresnel_sun * nl, 60.0);

  var r = reflect(-view, n);
  r.y = abs(r.y) + 0.01;
  let fresnel = 0.02 + 0.98 * pow(1.0 - nv, 5.0) / (1.0 + 18.0 * rough * rough);
  let reflected = sample_sky(normalize(r), 1.0 + rough * 12.0);

  let ambient = sample_sky(vec3f(0.0, 1.0, 0.0), 5.0) + sample_sky(normalize(vec3f(-sun.x, 0.5, -sun.z)), 5.0);
  let crest = max(v.height + 0.6, 0.0);
  let through = pow(max(dot(sun, -view), 0.0), 3.0) * pow(0.5 - 0.5 * dot(sun, n), 2.0);
  let body = vec3f(0.004, 0.055, 0.070);
  let scatter = vec3f(0.010, 0.17, 0.18);
  var water = body * ambient * 0.9 + scatter * (crest * through * 0.20 * sun_color + 0.10 * nv * nv * ambient + 0.012 * crest * sun_color);
  var c = mix(water, reflected, fresnel) + glint;

  let pattern = mix(foam_pattern(v.flat_xz), 0.35, smoothstep(30.0, 160.0, dist));
  let coverage = smoothstep(0.10, 0.75, clamp(foam, 0.0, 1.3) * (0.45 + 1.3 * pattern) );
  let foam_light = ambient * 0.55 + sun_color * (0.10 + 0.35 * nl);
  c = mix(c, foam_light * 0.85, coverage * 0.92);

  let haze = sample_sky(normalize(vec3f(-view.x, 0.004, -view.z)), 2.0);
  c = mix(haze, c, exp(-pow(dist / 5200.0, 1.3)));
  return vec4f(c, 1.0);
}
