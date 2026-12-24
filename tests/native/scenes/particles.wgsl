// One million particles: curl noise and moving attractors, order-preserving culling, additive HDR streaks.

struct Particle { pos: vec3f, age: f32, vel: vec3f, seed: u32 }
struct Attractor { pos: vec3f, strength: f32, axis: vec3f, swirl: f32 }
struct Sprite { center: vec4f, axis: u32, across: u32, color: u32, energy: f32 }   // two axes: 2 x f16 each
struct Frame {
  view_proj: mat4x4f,
  view: mat4x4f,
  viewport: vec2f,
  time: f32,
  dt: f32,
  count: u32,
  blocks: u32,
  focus: f32,
  aperture: f32,
  attractors: array<Attractor, 4>,
  palette: array<array<vec4f, 3>, 4>,
}
struct Indirect { draw: array<u32, 4>, dispatch: array<u32, 3>, visible: u32 }

@group(0) @binding(0) var<uniform> frame: Frame;
@group(0) @binding(1) var<storage, read_write> particles: array<Particle>;
@group(0) @binding(2) var<storage, read_write> block_counts: array<u32>;
@group(0) @binding(3) var<storage, read_write> visible: array<u32>;
@group(0) @binding(4) var<storage, read_write> indirect: Indirect;
@group(0) @binding(5) var<storage, read_write> sprites: array<Sprite>;

const LANES = 256u;
const TAU = 6.28318530718;
override NOISE_SCALE: f32 = 0.55;
override NOISE_SPEED: f32 = 1.35;

fn pcg3d(p: vec3u) -> vec3u {
  var v = p * 1664525u + 1013904223u;
  v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
  v ^= v >> vec3u(16u);
  v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
  return v;
}
fn unit3(p: vec3u) -> vec3f { return vec3f(pcg3d(p) >> vec3u(8u)) / 16777216.0; }

// Gradient noise returning only its derivative.
fn noise_gradient(p: vec3f, channel: u32) -> vec3f {
  let cell = floor(p);
  let f = p - cell;
  let u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
  let du = 30.0 * f * f * (f * (f - 2.0) + 1.0);
  var g: array<vec3f, 8>;
  var v: array<f32, 8>;
  for (var i = 0u; i < 8u; i++) {
    let corner = vec3u(i & 1u, (i >> 1u) & 1u, i >> 2u);
    let h = unit3(bitcast<vec3u>(vec3i(cell)) + corner + vec3u(channel * 7919u, 0u, 0u));
    g[i] = h * 2.0 - 1.0;
    v[i] = dot(g[i], f - vec3f(corner));
  }
  let gx0 = mix(mix(g[0], g[1], u.x), mix(g[2], g[3], u.x), u.y);
  let gx1 = mix(mix(g[4], g[5], u.x), mix(g[6], g[7], u.x), u.y);
  let dx = mix(mix(v[1] - v[0], v[3] - v[2], u.y), mix(v[5] - v[4], v[7] - v[6], u.y), u.z);
  let dy = mix(mix(v[2] - v[0], v[3] - v[1], u.x), mix(v[6] - v[4], v[7] - v[5], u.x), u.z);
  let dz = mix(mix(v[4] - v[0], v[5] - v[1], u.x), mix(v[6] - v[2], v[7] - v[3], u.x), u.y);
  return mix(gx0, gx1, u.z) + du * vec3f(dx, dy, dz);
}

fn curl(p: vec3f) -> vec3f {
  let a = noise_gradient(p, 0u);
  let b = noise_gradient(p, 1u);
  let c = noise_gradient(p, 2u);
  return vec3f(c.y - b.z, a.z - c.x, b.x - a.y);
}

fn perpendicular(axis: vec3f) -> vec3f {
  return normalize(cross(axis, select(vec3f(0.0, 1.0, 0.0), vec3f(1.0, 0.0, 0.0), abs(axis.y) > 0.9)));
}

// Restart on a thin ring around the particle's own attractor.
fn respawn(p: ptr<function, Particle>, index: u32, round: u32) {
  let r = unit3(vec3u(index, round, 17u));
  let r2 = unit3(vec3u(index, round, 91u));
  let home = &frame.attractors[(*p).seed & 3u];
  let side = perpendicular((*home).axis);
  let other = cross((*home).axis, side);
  let angle = TAU * r.x;
  let out = side * cos(angle) + other * sin(angle);
  let radius = 1.5 + 0.35 * r.y * r.y;
  (*p).pos = (*home).pos + out * radius + (*home).axis * (r.z - 0.5) * 0.08;
  (*p).vel = cross((*home).axis, out) * (*home).swirl * 0.8 + (r2 - 0.5) * 0.15;
  (*p).age = -r2.x * 0.5;
}
fn lifetime(seed: u32) -> f32 { return 2.2 + 4.5 * f32(seed >> 16u) / 65536.0; }

@compute @workgroup_size(LANES)
fn initialise(@builtin(global_invocation_id) id: vec3u) {
  if (id.x >= frame.count) { return; }
  var p: Particle;
  p.seed = (pcg3d(vec3u(id.x, 3u, 5u)).x & 0xfffffffcu) | (id.x & 3u);
  respawn(&p, id.x, 0u);
  p.age = f32(pcg3d(vec3u(id.x, 9u, 2u)).y >> 8u) / 16777216.0 * lifetime(p.seed) * 0.95;
  particles[id.x] = p;
}

@compute @workgroup_size(LANES)
fn simulate(@builtin(global_invocation_id) id: vec3u) {
  if (id.x >= frame.count) { return; }
  var p = particles[id.x];
  p.age += frame.dt;
  if (p.age > lifetime(p.seed)) {
    respawn(&p, id.x, u32(frame.time * 60.0 + 0.5) + 1u);
  }
  var accel = vec3f(0.0);
  for (var i = 0u; i < 4u; i++) {
    let a = frame.attractors[i];
    let to = a.pos - p.pos;
    let d2 = dot(to, to) + 0.12;
    let inv = inverseSqrt(d2);
    accel += to * (a.strength * inv * inv * inv);
    accel += cross(a.axis, -to) * (a.swirl * inv * inv * 0.55);
  }
  let q = p.pos * NOISE_SCALE + vec3f(0.0, 0.0, frame.time * 0.12);
  let flow = (curl(q) + 0.5 * curl(q * 2.13 + 5.0)) * NOISE_SPEED;
  p.vel += (accel + (flow - p.vel) * 0.85) * frame.dt;
  let speed = length(p.vel);
  p.vel *= min(1.0, 7.0 / max(speed, 1e-4));
  p.pos += p.vel * frame.dt;
  particles[id.x] = p;
}

// ---- Culling that keeps the order, so additive blending sums in the same order every run ------

var<workgroup> marks: array<u32, LANES>;

fn on_screen(p: Particle) -> bool {
  let c = frame.view_proj * vec4f(p.pos, 1.0);
  return p.age > 0.0 && c.w > 0.1 && all(abs(c.xy) < vec2f(c.w * 1.05));
}

@compute @workgroup_size(LANES)
fn cull_count(@builtin(global_invocation_id) id: vec3u, @builtin(local_invocation_index) lane: u32, @builtin(workgroup_id) group: vec3u) {
  marks[lane] = 0u;
  if (id.x < frame.count) { marks[lane] = select(0u, 1u, on_screen(particles[id.x])); }
  for (var half = LANES / 2u; half > 0u; half >>= 1u) {
    workgroupBarrier();
    if (lane < half) { marks[lane] += marks[lane + half]; }
  }
  workgroupBarrier();
  if (lane == 0u) { block_counts[group.x] = marks[0]; }
}

var<workgroup> chunk: array<u32, LANES>;
const CHUNK = 32u;     // 256 lanes x 32 block counts: enough for 2 million particles

@compute @workgroup_size(LANES)
fn cull_scan(@builtin(local_invocation_index) lane: u32) {
  var sum = 0u;
  for (var i = 0u; i < CHUNK; i++) {
    let at = lane * CHUNK + i;
    if (at < frame.blocks) { let n = block_counts[at]; block_counts[at] = sum; sum += n; }
  }
  chunk[lane] = sum;
  for (var d = 1u; d < LANES; d <<= 1u) {
    workgroupBarrier();
    let add = select(0u, chunk[max(lane, d) - d], lane >= d);
    workgroupBarrier();
    chunk[lane] += add;
  }
  workgroupBarrier();
  let before = chunk[lane] - sum;
  for (var i = 0u; i < CHUNK; i++) {
    let at = lane * CHUNK + i;
    if (at < frame.blocks) { block_counts[at] += before; }
  }
  if (lane == LANES - 1u) {
    let total = chunk[lane];
    indirect = Indirect(array<u32, 4>(4u, total, 0u, 0u), array<u32, 3>((total + LANES - 1u) / LANES, 1u, 1u), total);
  }
}

@compute @workgroup_size(LANES)
fn cull_write(@builtin(global_invocation_id) id: vec3u, @builtin(local_invocation_index) lane: u32, @builtin(workgroup_id) group: vec3u) {
  var mine = 0u;
  if (id.x < frame.count) { mine = select(0u, 1u, on_screen(particles[id.x])); }
  marks[lane] = mine;
  for (var d = 1u; d < LANES; d <<= 1u) {
    workgroupBarrier();
    let add = select(0u, marks[max(lane, d) - d], lane >= d);
    workgroupBarrier();
    marks[lane] += add;
  }
  if (mine == 1u) { visible[block_counts[group.x] + marks[lane] - 1u] = id.x; }
}

// ---- Sprites, one per visible particle (dispatched indirectly) ----------------------------------

fn palette(which: u32, t: f32) -> vec3f {
  let row = &frame.palette[which];
  let x = clamp(t, 0.0, 1.0) * 2.0;
  return mix(mix((*row)[0].rgb, (*row)[1].rgb, min(x, 1.0)), (*row)[2].rgb, max(x - 1.0, 0.0));
}

@compute @workgroup_size(LANES)
fn build_sprites(@builtin(global_invocation_id) id: vec3u) {
  if (id.x >= indirect.visible) { return; }
  let p = particles[visible[id.x]];
  let center = frame.view_proj * vec4f(p.pos, 1.0);
  let tail = frame.view_proj * vec4f(p.pos - p.vel * 0.016, 1.0);
  let pixels = 0.5 * frame.viewport;
  let streak = (center.xy / center.w - tail.xy / tail.w) * pixels;
  let blur = abs(center.w - frame.focus) / center.w * frame.aperture * frame.viewport.y;
  let radius = max(0.65, 0.0035 * frame.viewport.y / center.w) + blur;
  let len = length(streak);
  let dir = select(vec2f(1.0, 0.0), streak / max(len, 1e-6), len > 1e-3);
  let along = radius + len * 0.5;
  let life = lifetime(p.seed);
  let fade = smoothstep(0.0, 0.4, p.age) * (1.0 - smoothstep(life * 0.7, life, p.age));
  let speed = length(p.vel);
  let tint = palette(p.seed & 3u, speed * 0.22 + 0.10 * f32((p.seed >> 8u) & 255u) / 255.0);
  var s: Sprite;
  s.center = center;
  s.axis = pack2x16float(dir * along / pixels);
  s.across = pack2x16float(vec2f(-dir.y, dir.x) * radius / pixels);
  s.color = pack4x8unorm(vec4f(sqrt(tint), 1.0));
  s.energy = fade * (0.10 + 0.05 * speed * speed) / (along * radius);
  sprites[id.x] = s;
}

// ---- Drawing --------------------------------------------------------------------------------------

@group(0) @binding(0) var<storage, read> drawn: array<Sprite>;
struct Varying { @builtin(position) position: vec4f, @location(0) corner: vec2f, @location(1) @interpolate(flat) color: vec3f }

@vertex fn sprite_vs(@builtin(vertex_index) v: u32, @builtin(instance_index) i: u32) -> Varying {
  let s = &drawn[i];
  let corner = vec2f(f32(v & 1u), f32(v >> 1u)) * 2.0 - 1.0;
  let offset = unpack2x16float((*s).axis) * corner.x + unpack2x16float((*s).across) * corner.y;
  let c = (*s).center;
  let tint = unpack4x8unorm((*s).color).rgb;
  return Varying(vec4f(c.xy + offset * c.w, c.z, c.w), corner, tint * tint * (*s).energy);
}
@fragment fn sprite_fs(v: Varying) -> @location(0) vec4f {
  let r2 = dot(v.corner, v.corner);
  if (r2 > 1.0) { discard; }
  let fall = 1.0 - r2;
  return vec4f(v.color * fall * fall, 0.0);
}
