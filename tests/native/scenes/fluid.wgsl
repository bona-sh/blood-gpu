// 3D fire and smoke: MacCormack advection, vorticity confinement, combustion, red-black SOR pressure
// solve on a read-write storage texture, then a lit ray march. Lengths are in grid cells.

struct Sim {
  size: vec3u,
  frame: u32,
  dt: f32, time: f32, buoyancy: f32, confinement: f32,
  source: vec4f,               // centre, radius
  obstacle: vec4f,             // centre, radius
  to_world: mat4x4f,           // clip to cells
  eye: vec4f,
  key: vec4f,                  // direction to the key light, w: extinction of smoke per cell
  key_color: vec4f,
}
@group(0) @binding(0) var<uniform> sim: Sim;
@group(0) @binding(1) var linear_clamp: sampler;
@group(0) @binding(2) var velocity: texture_3d<f32>;
@group(0) @binding(3) var field: texture_3d<f32>;       // smoke, temperature, fuel, burn rate
@group(0) @binding(4) var forward: texture_3d<f32>;
@group(0) @binding(5) var back: texture_3d<f32>;
@group(0) @binding(6) var field_out: texture_storage_3d<rgba16float, write>;
@group(0) @binding(7) var velocity_out: texture_storage_3d<rgba16float, write>;
@group(0) @binding(8) var curl_field: texture_3d<f32>;
@group(0) @binding(9) var divergence_out: texture_storage_3d<r32float, write>;
@group(0) @binding(10) var divergence_field: texture_3d<f32>;
@group(0) @binding(11) var pressure: texture_storage_3d<r32float, read_write>;
@group(0) @binding(12) var pressure_field: texture_3d<f32>;

override DIRECTION: f32 = 1.0;
override PARITY: u32 = 0u;
override RELAXATION: f32 = 1.72;
const PI = 3.14159265358979;

fn solid(c: vec3i) -> bool {
  let d = vec3f(c) + 0.5 - sim.obstacle.xyz;
  return c.y < 0 || dot(d, d) < sim.obstacle.w * sim.obstacle.w;
}
fn inside(c: vec3i) -> bool { return all(c >= vec3i(0)) && all(c < vec3i(sim.size)); }
fn velocity_at(c: vec3i) -> vec3f {
  if (solid(c)) { return vec3f(0.0); }
  return textureLoad(velocity, clamp(c, vec3i(0), vec3i(sim.size) - 1), 0).xyz;
}

// Midpoint back-trace from the centre of a cell.
fn trace(id: vec3u, direction: f32) -> vec3f {
  let p = vec3f(id) + 0.5;
  let size = vec3f(sim.size);
  let v = textureLoad(velocity, id, 0).xyz;
  let half = p - 0.5 * direction * sim.dt * v;
  return p - direction * sim.dt * textureSampleLevel(velocity, linear_clamp, half / size, 0.0).xyz;
}

@compute @workgroup_size(8, 8, 4)
fn advect(@builtin(global_invocation_id) id: vec3u) {
  textureStore(field_out, id, textureSampleLevel(field, linear_clamp, trace(id, DIRECTION) / vec3f(sim.size), 0.0));
}

// Error-corrected result, limited to the values the back-trace came from so it cannot overshoot.
@compute @workgroup_size(8, 8, 4)
fn correct(@builtin(global_invocation_id) id: vec3u) {
  let first = textureLoad(forward, id, 0);
  let value = first + 0.5 * (textureLoad(field, id, 0) - textureLoad(back, id, 0));
  let corner = vec3i(floor(trace(id, 1.0) - 0.5));
  let last = vec3i(sim.size) - 1;
  var lo = vec4f(1e9);
  var hi = vec4f(-1e9);
  for (var i = 0; i < 8; i++) {
    let c = clamp(corner + (vec3i(i, i >> 1u, i >> 2u) & vec3i(1)), vec3i(0), last);
    let v = textureLoad(field, c, 0);
    lo = min(lo, v);
    hi = max(hi, v);
  }
  textureStore(field_out, id, clamp(value, lo, hi));
}

@compute @workgroup_size(8, 8, 4)
fn curl(@builtin(global_invocation_id) id: vec3u) {
  let c = vec3i(id);
  let x = velocity_at(c + vec3i(1, 0, 0)) - velocity_at(c - vec3i(1, 0, 0));
  let y = velocity_at(c + vec3i(0, 1, 0)) - velocity_at(c - vec3i(0, 1, 0));
  let z = velocity_at(c + vec3i(0, 0, 1)) - velocity_at(c - vec3i(0, 0, 1));
  let w = 0.5 * vec3f(y.z - z.y, z.x - x.z, x.y - y.x);
  textureStore(field_out, id, vec4f(w, length(w)));
}

fn pcg3d(p: vec3u) -> vec3u {
  var v = p * 1664525u + 1013904223u;
  v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
  v ^= v >> vec3u(16u);
  v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
  return v;
}
fn noise3(p: vec3f) -> vec3f {
  let cell = floor(p);
  let f = p - cell;
  let u = f * f * (3.0 - 2.0 * f);
  var sum = vec3f(0.0);
  for (var i = 0u; i < 8u; i++) {
    let c = vec3u(i & 1u, (i >> 1u) & 1u, i >> 2u);
    let w = mix(1.0 - u, u, vec3f(c));
    sum += vec3f(pcg3d(bitcast<vec3u>(vec3i(cell)) + c) >> vec3u(8u)) / 16777216.0 * (w.x * w.y * w.z);
  }
  return sum;
}

@compute @workgroup_size(8, 8, 4)
fn react(@builtin(global_invocation_id) id: vec3u) {
  let c = vec3i(id);
  let p = vec3f(id) + 0.5;
  var v = textureLoad(velocity, id, 0).xyz;
  var f = textureLoad(field, id, 0);
  if (solid(c)) {
    textureStore(velocity_out, id, vec4f(0.0));
    textureStore(field_out, id, vec4f(0.0));
    return;
  }

  let dt = sim.dt;
  // Burner: a ring of flickering fuel jets near the floor.
  let d = p - sim.source.xyz;
  let n = noise3(vec3f(d.x * 0.13, sim.time * 5.0, d.z * 0.13));
  let radial = length(d.xz);
  let inlet = (1.0 - smoothstep(0.75, 1.0, radial / sim.source.w)) * (1.0 - smoothstep(3.0, 5.0, abs(d.y)));
  if (inlet > 0.0) {
    f.z = max(f.z, inlet * (0.25 + 0.95 * n.x));
    f.y = max(f.y, inlet * 0.55);
    v = mix(v, vec3f((n.y - 0.5) * 60.0, 55.0 + 50.0 * n.z, (n.x - 0.5) * 60.0), inlet * 0.35);
  }

  let burned = select(0.0, min(f.z, (0.55 + 1.6 * f.z) * dt), f.y > 0.12);
  f.z -= burned;
  f.y += burned * 2.9;
  f.x += burned * 0.55;
  f.w = burned / dt;
  f.y = max(f.y - dt * (0.30 + 0.55 * f.y * f.y * f.y), 0.0) * exp(-dt * 0.45);
  f.x *= exp(-dt * 0.12);

  let ahead = vec3f(textureLoad(curl_field, min(c + vec3i(1, 0, 0), vec3i(sim.size) - 1), 0).w,
                    textureLoad(curl_field, min(c + vec3i(0, 1, 0), vec3i(sim.size) - 1), 0).w,
                    textureLoad(curl_field, min(c + vec3i(0, 0, 1), vec3i(sim.size) - 1), 0).w);
  let behind = vec3f(textureLoad(curl_field, max(c - vec3i(1, 0, 0), vec3i(0)), 0).w,
                     textureLoad(curl_field, max(c - vec3i(0, 1, 0), vec3i(0)), 0).w,
                     textureLoad(curl_field, max(c - vec3i(0, 0, 1), vec3i(0)), 0).w);
  let gradient = ahead - behind;
  let normal = gradient / max(length(gradient), 1e-3);
  v += cross(normal, textureLoad(curl_field, id, 0).xyz) * sim.confinement * dt;
  v.y += (sim.buoyancy * f.y - 14.0 * f.x) * dt;
  v *= exp(-dt * 0.12);
  let speed = length(v);
  v *= min(1.0, 420.0 / max(speed, 1e-3));
  textureStore(velocity_out, id, vec4f(v, 0.0));
  textureStore(field_out, id, f);
}

@compute @workgroup_size(8, 8, 4)
fn divergence(@builtin(global_invocation_id) id: vec3u) {
  let c = vec3i(id);
  let d = 0.5 * (velocity_at(c + vec3i(1, 0, 0)).x - velocity_at(c - vec3i(1, 0, 0)).x
               + velocity_at(c + vec3i(0, 1, 0)).y - velocity_at(c - vec3i(0, 1, 0)).y
               + velocity_at(c + vec3i(0, 0, 1)).z - velocity_at(c - vec3i(0, 0, 1)).z);
  // Burning gas expands.
  let expansion = textureLoad(field, id, 0).w * 1.5;
  textureStore(divergence_out, id, vec4f(d - expansion, 0.0, 0.0, 0.0));
}

fn neighbour_pressure(c: vec3i, own: f32) -> f32 {
  if (solid(c)) { return own; }
  if (!inside(c)) { return 0.0; }
  return textureLoad(pressure, c).r;
}
const STEPS = array<vec3i, 6>(vec3i(1, 0, 0), vec3i(-1, 0, 0), vec3i(0, 1, 0), vec3i(0, -1, 0), vec3i(0, 0, 1), vec3i(0, 0, -1));

// Half the cells per pass; each only reads cells of the other colour, so updating in place is safe.
@compute @workgroup_size(4, 8, 8)
fn relax(@builtin(global_invocation_id) id: vec3u) {
  let c = vec3i(vec3u(id.x * 2u + ((id.y + id.z + PARITY) & 1u), id.y, id.z));
  if (solid(c)) { return; }
  let own = textureLoad(pressure, c).r;
  var sum = 0.0;
  for (var i = 0; i < 6; i++) { sum += neighbour_pressure(c + STEPS[i], own); }
  let next = (sum - textureLoad(divergence_field, c, 0).r) / 6.0;
  textureStore(pressure, c, vec4f(mix(own, next, RELAXATION), 0.0, 0.0, 0.0));
}

fn settled_pressure(c: vec3i, own: f32) -> f32 {
  if (solid(c)) { return own; }
  if (!inside(c)) { return 0.0; }
  return textureLoad(pressure_field, c, 0).r;
}
@compute @workgroup_size(8, 8, 4)
fn project(@builtin(global_invocation_id) id: vec3u) {
  let c = vec3i(id);
  if (solid(c)) { textureStore(velocity_out, id, vec4f(0.0)); return; }
  let own = textureLoad(pressure_field, c, 0).r;
  let g = 0.5 * vec3f(settled_pressure(c + STEPS[0], own) - settled_pressure(c + STEPS[1], own),
                      settled_pressure(c + STEPS[2], own) - settled_pressure(c + STEPS[3], own),
                      settled_pressure(c + STEPS[4], own) - settled_pressure(c + STEPS[5], own));
  textureStore(velocity_out, id, vec4f(textureLoad(velocity, id, 0).xyz - g, 0.0));
}

// ---- Light in the volume ------------------------------------------------------------------------

const FLAME = array<vec3f, 7>(vec3f(0.0), vec3f(0.03, 0.001, 0.0), vec3f(0.42, 0.040, 0.002), vec3f(1.9, 0.36, 0.02),
                              vec3f(4.6, 1.50, 0.16), vec3f(7.5, 3.6, 0.80), vec3f(10.0, 6.4, 2.6));
fn flame_color(temperature: f32) -> vec3f {
  let x = clamp(temperature * 3.6, 0.0, 5.999);
  let i = u32(x);
  return mix(FLAME[i], FLAME[i + 1u], x - f32(i));
}

@group(0) @binding(13) var light_volume: texture_3d<f32>;      // key light left at this point
@group(0) @binding(14) var glow_in: texture_3d<f32>;
@group(0) @binding(15) var emission: texture_3d<f32>;

@compute @workgroup_size(4, 4, 4)
fn key_light(@builtin(global_invocation_id) id: vec3u) {
  let out_size = vec3f(textureDimensions(field_out));
  let size = vec3f(sim.size);
  var p = (vec3f(id) + 0.5) / out_size * size;
  let step = 3.5;
  var depth = 0.0;
  for (var i = 0; i < 56; i++) {
    p += sim.key.xyz * step;
    if (any(p < vec3f(0.0)) || any(p > size)) { break; }
    depth += textureSampleLevel(field, linear_clamp, p / size, 0.0).x * step;
  }
  textureStore(field_out, id, vec4f(exp(-depth * sim.key.w * vec3f(0.8, 0.95, 1.1)), 1.0));
}

@compute @workgroup_size(4, 4, 4)
fn collect_emission(@builtin(global_invocation_id) id: vec3u) {
  let ratio = vec3f(sim.size) / vec3f(textureDimensions(field_out));
  var sum = vec3f(0.0);
  var smoke = 0.0;
  for (var i = 0u; i < 8u; i++) {
    let o = vec3f(vec3u(i & 1u, (i >> 1u) & 1u, i >> 2u)) * 0.5 + 0.25;
    let f = textureSampleLevel(field, linear_clamp, (vec3f(id) + o) * ratio / vec3f(sim.size), 0.0);
    sum += flame_color(f.y);
    smoke += f.x;
  }
  textureStore(field_out, id, vec4f(sum / 8.0, smoke / 8.0));
}

// Fire light creeping through the smoke, a few diffusion steps a frame.
@compute @workgroup_size(4, 4, 4)
fn spread_glow(@builtin(global_invocation_id) id: vec3u) {
  let c = vec3i(id);
  let e = textureLoad(emission, c, 0);
  var sum = vec3f(0.0);
  for (var i = 0; i < 6; i++) {
    let q = c + STEPS[i];
    if (all(q >= vec3i(0)) && all(q < vec3i(textureDimensions(glow_in)))) { sum += textureLoad(glow_in, q, 0).rgb; }
  }
  textureStore(field_out, id, vec4f(e.rgb * 0.10 + sum / 6.0 * (0.965 - 0.10 * min(e.w, 1.0)), 1.0));
}

// Eight slabs of fire become point lights for the floor and the ball. Fixed point keeps the sum exact.
struct Slab { weight: atomic<u32>, x: atomic<u32>, y: atomic<u32>, z: atomic<u32>, red: atomic<u32>, green: atomic<u32>, blue: atomic<u32>, pad: u32 }
struct Lamp { position: vec3f, pad: f32, color: vec3f, pad2: f32 }
@group(0) @binding(16) var<storage, read_write> slabs: array<Slab, 8>;
@group(0) @binding(17) var<storage, read_write> lamps_out: array<Lamp, 8>;
@group(0) @binding(18) var<storage, read> lamps: array<Lamp, 8>;

@compute @workgroup_size(4, 4, 4)
fn sum_slabs(@builtin(global_invocation_id) id: vec3u) {
  let e = textureLoad(emission, id, 0).rgb;
  let w = u32(dot(e, vec3f(0.5, 0.4, 0.1)) * 256.0);
  if (w == 0u) { return; }
  let slab = &slabs[id.y * 8u / textureDimensions(emission).y];
  atomicAdd(&(*slab).weight, w);
  atomicAdd(&(*slab).x, w * id.x);
  atomicAdd(&(*slab).y, w * id.y);
  atomicAdd(&(*slab).z, w * id.z);
  let c = vec3u(e * 256.0);
  atomicAdd(&(*slab).red, c.r);
  atomicAdd(&(*slab).green, c.g);
  atomicAdd(&(*slab).blue, c.b);
}
@compute @workgroup_size(8)
fn make_lamps(@builtin(local_invocation_index) i: u32) {
  let w = atomicLoad(&slabs[i].weight);
  let ratio = f32(sim.size.y) / f32(textureDimensions(emission).y);
  let at = vec3f(vec3u(atomicLoad(&slabs[i].x), atomicLoad(&slabs[i].y), atomicLoad(&slabs[i].z)));
  let c = vec3f(vec3u(atomicLoad(&slabs[i].red), atomicLoad(&slabs[i].green), atomicLoad(&slabs[i].blue))) / 256.0;
  lamps_out[i] = Lamp((at / f32(max(w, 1u)) + 0.5) * ratio, 0.0, c * ratio * ratio * 0.45, 0.0);
}

// ---- Picture --------------------------------------------------------------------------------------

@group(0) @binding(19) var glow: texture_3d<f32>;

struct Varying { @builtin(position) position: vec4f, @location(0) ndc: vec2f }
@vertex fn view_vs(@builtin(vertex_index) i: u32) -> Varying {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0;
  return Varying(vec4f(p, 0.0, 1.0), p);
}

fn march(origin: vec3f, dir: vec3f, limit: f32, step: f32, jitter: f32) -> vec4f {
  let size = vec3f(sim.size);
  let inv = 1.0 / select(dir, vec3f(1e-5), abs(dir) < vec3f(1e-5));
  let a = -origin * inv;
  let b = (size - origin) * inv;
  let near = max(max(min(a.x, b.x), min(a.y, b.y)), max(min(a.z, b.z), 0.0));
  let far = min(min(max(a.x, b.x), max(a.y, b.y)), min(max(a.z, b.z), limit));
  var result = vec4f(0.0, 0.0, 0.0, 1.0);
  if (far <= near) { return result; }
  let mu = dot(dir, sim.key.xyz);
  let phase = 0.55 + 0.9 * pow(0.5 + 0.5 * mu, 4.0);
  var t = near + jitter * step;
  for (var i = 0; i < 420; i++) {
    if (t >= far || result.a < 0.01) { break; }
    let uvw = (origin + dir * t) / size;
    let f = textureSampleLevel(field, linear_clamp, uvw, 0.0);
    let edge = smoothstep(vec3f(0.0), vec3f(0.06), min(uvw, 1.0 - uvw));
    let keep = edge.x * edge.z * smoothstep(0.0, 0.16, 1.0 - uvw.y);
    let smoke = max(f.x - 0.02, 0.0) * keep;
    if (smoke > 0.0 || f.y > 0.05) {
      let sigma = smoke * sim.key.w * 1.35;
      let absorbed = exp(-sigma * step);
      let lit = textureSampleLevel(light_volume, linear_clamp, uvw, 0.0).rgb * sim.key_color.rgb * phase
              + textureSampleLevel(glow, linear_clamp, uvw, 0.0).rgb * 0.55 + vec3f(0.020, 0.026, 0.036);
      let color = lit * vec3f(0.62, 0.60, 0.58) * (1.0 - absorbed) + flame_color(f.y) * 0.034 * step * keep;
      result = vec4f(result.rgb + result.a * color, result.a * absorbed);
    }
    t += step;
  }
  return result;
}

fn hit_ball(o: vec3f, d: vec3f) -> f32 {
  let q = o - sim.obstacle.xyz;
  let b = dot(q, d);
  let k = b * b - dot(q, q) + sim.obstacle.w * sim.obstacle.w;
  if (k < 0.0) { return -1.0; }
  return -b - sqrt(k);
}

struct Lit { diffuse: vec3f, specular: vec3f }
fn lamp_light(p: vec3f, n: vec3f, r: vec3f, sharp: f32) -> Lit {
  var out = Lit(vec3f(0.0), vec3f(0.0));
  for (var i = 0u; i < 8u; i++) {
    let to = lamps[i].position - p;
    let d2 = dot(to, to) + 60.0;
    let l = to * inverseSqrt(d2);
    let c = lamps[i].color / d2;
    out.diffuse += c * max(dot(n, l), 0.0);
    out.specular += c * pow(max(dot(r, l), 0.0), sharp) * (sharp + 2.0) * 0.16;
  }
  return out;
}
fn key_shadow(p: vec3f) -> vec3f {
  let size = vec3f(sim.size);
  let t = hit_ball(p, sim.key.xyz);
  if (t > 0.0) { return vec3f(0.0); }
  var depth = 0.0;
  for (var i = 0; i < 72; i++) {
    let q = (p + sim.key.xyz * (f32(i) + 0.5) * 4.0) / size;
    if (all(q > vec3f(0.0)) && all(q < vec3f(1.0))) { depth += textureSampleLevel(field, linear_clamp, q, 0.0).x * 4.0; }
  }
  return exp(-depth * sim.key.w * vec3f(0.8, 0.95, 1.1));
}

fn floor_albedo(p: vec2f) -> vec4f {
  let q = p / 44.0;
  let tile = abs(fract(q) - 0.5);
  let joint = smoothstep(0.485, 0.494, max(tile.x, tile.y));
  let grain = noise3(vec3f(p.x * 0.09, floor(q.x) * 7.0 + floor(q.y) * 13.0, p.y * 0.09)).x * 0.5 + noise3(vec3f(p * 0.55, 3.0).xzy).y * 0.5;
  return vec4f(vec3f(0.15, 0.148, 0.145) * (0.55 + 0.9 * grain) * (1.0 - 0.75 * joint), mix(0.35, 0.75, grain) * (1.0 - joint));
}

fn backdrop(d: vec3f) -> vec3f {
  return mix(vec3f(0.010, 0.012, 0.017), vec3f(0.022, 0.030, 0.045), exp(-abs(d.y - 0.05) * 6.0));
}

fn shade_floor(p: vec3f, d: vec3f) -> vec3f {
  let a = floor_albedo(p.xz);
  let n = vec3f(0.0, 1.0, 0.0);
  let lit = lamp_light(p, n, reflect(d, n), 18.0);
  let from_ball = p - vec3f(sim.obstacle.x, 0.0, sim.obstacle.z);
  let contact = 1.0 - 0.6 * exp(-dot(from_ball, from_ball) / (sim.source.w * sim.source.w * 1.5));
  let c = a.rgb * (lit.diffuse + key_shadow(p) * sim.key_color.rgb * max(sim.key.y, 0.0) * 0.9 + 0.012) + lit.specular * 0.04 * a.a;
  let fade = exp(-length(p.xz - sim.obstacle.xz) * 0.0022);
  return mix(backdrop(d), c * contact, fade);
}

fn shade_surroundings(o: vec3f, d: vec3f) -> vec3f {
  if (d.y < -1e-4) { return shade_floor(o + d * (-o.y / d.y), d); }
  return backdrop(d);
}

@fragment fn view_fs(v: Varying) -> @location(0) vec4f {
  let far = sim.to_world * vec4f(v.ndc, 1.0, 1.0);
  let eye = sim.eye.xyz;
  let dir = normalize(far.xyz / far.w - eye);
  let noise = fract(52.9829189 * fract(dot(floor(v.position.xy), vec2f(0.06711056, 0.00583715))));
  var limit = 1e6;
  var background = backdrop(dir);
  let ball = hit_ball(eye, dir);
  let ground = select(1e6, -eye.y / dir.y, dir.y < -1e-4);
  if (ball > 0.0 && ball < ground) {
    limit = ball;
    let p = eye + dir * ball;
    let n = (p - sim.obstacle.xyz) / sim.obstacle.w;
    let r = reflect(dir, n);
    let fresnel = 0.58 + 0.42 * pow(1.0 - max(-dot(dir, n), 0.0), 5.0);
    let seen = march(p + n * 0.6, r, 1e5, 2.0, noise);
    let tint = vec3f(0.80, 0.82, 0.86);
    let highlight = pow(max(dot(r, sim.key.xyz), 0.0), 700.0) * 26.0 + pow(max(dot(r, sim.key.xyz), 0.0), 30.0) * 0.20;
    let lit = lamp_light(p, n, r, 8.0);
    background = (shade_surroundings(p, r) * seen.a + seen.rgb) * fresnel * tint + sim.key_color.rgb * highlight * key_shadow(p + n) + lit.diffuse * 0.035;
  } else if (ground < 1e6) {
    limit = ground;
    let p = eye + dir * ground;
    let r = reflect(dir, vec3f(0.0, 1.0, 0.0));
    let gloss = floor_albedo(p.xz).a;
    let fresnel = (0.04 + 0.80 * pow(1.0 - max(-dir.y, 0.0), 5.0)) * gloss;
    background = shade_floor(p, dir);
    if (length(p.xz - sim.obstacle.xz) < 420.0) {
      let wobble = (noise3(vec3f(p.x * 0.35, 1.0, p.z * 0.35)) - 0.5) * 0.035;
      let rd = normalize(r + vec3f(wobble.x, 0.0, wobble.z));
      let seen = march(p, rd, 1e5, 2.5, noise);
      var behind = backdrop(rd);
      let tb = hit_ball(p, rd);
      if (tb > 0.0) {
        let q = p + rd * tb;
        behind = lamp_light(q, (q - sim.obstacle.xyz) / sim.obstacle.w, rd, 8.0).diffuse * 0.25 + 0.01;
      }
      background += (behind * seen.a + seen.rgb) * fresnel;
    }
  }
  let volume = march(eye, dir, limit, 0.85, noise);
  return vec4f(background * volume.a + volume.rgb, 1.0);
}
