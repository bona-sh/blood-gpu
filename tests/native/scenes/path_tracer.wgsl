// Megakernel path tracer over a triangle BVH: next-event estimation with multiple importance
// sampling, GGX metals and coated plastics, smooth dielectrics with absorption.

struct Vertex { pos: vec3f, normal: u32 }              // normal: octahedral, 2 x snorm16
struct Triangle { v: vec3u, material: u32 }
struct Node { lo: vec3f, first: u32, hi: vec3f, count: u32 }   // count == 0: inner, children first, first+1
struct Material {
  albedo: vec3f,
  kind: u32,
  emission: vec3f,
  roughness: f32,
  absorption: vec3f,
  ior: f32,
  params: array<vec4f, 2>,      // [0] second checker colour, checker scale; [1] coat F0, unused
}
struct Light { corner: vec3f, area: f32, eu: vec3f, pad0: f32, ev: vec3f, pad1: f32, emission: vec3f, pad2: f32 }
struct Scene {
  camera: mat4x4f,              // columns: right, up, backward, eye
  lens: vec4f,                  // tan(fov/2), aspect, aperture radius, focus distance
  size: vec2u,
  light_count: u32,
  frame: u32,
  lights: array<Light, 4>,
  materials: array<Material, 16>,
}
struct Band { first_row: u32, rows: u32, sample: u32, bounces: u32 }

@group(0) @binding(0) var<uniform> scene: Scene;
@group(0) @binding(1) var<storage, read> vertices: array<Vertex>;
@group(0) @binding(2) var<storage, read> triangles: array<Triangle>;
@group(0) @binding(3) var<storage, read> nodes: array<Node>;
@group(0) @binding(4) var<storage, read_write> accum: array<vec4f>;
@group(1) @binding(0) var<uniform> band: Band;

override GROUP_X: u32 = 8;
override GROUP_Y: u32 = 4;
override MAX_BOUNCES: u32 = 8;
override RAY_EPSILON: f32 = 1e-4;
const PI = 3.14159265358979;
const STACK_SIZE = 32u;
const MATTE = 0u;
const METAL = 1u;
const GLASS = 2u;
const COATED = 3u;
const EMITTER = 4u;

struct Ray { origin: vec3f, dir: vec3f }
struct Hit { t: f32, bary: vec2f, tri: u32 }
struct Surface { pos: vec3f, geo: vec3f, normal: vec3f, material: u32, front: bool }

var<private> rng: u32;

fn pcg(v: u32) -> u32 {
  let s = v * 747796405u + 2891336453u;
  let w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
  return (w >> 22u) ^ w;
}
fn rand() -> f32 {
  rng = pcg(rng);
  return f32(rng >> 8u) / 16777216.0;
}

// Owen-scrambled Sobol points (Burley 2020): every pair of dimensions gets its own shuffled and
// scrambled copy of the same well spread sequence.
fn laine_karras(v: u32, seed: u32) -> u32 {
  var x = v + seed;
  x ^= x * 0x6c50b47cu;
  x ^= x * 0xb82f1e52u;
  x ^= x * 0xc7afe638u;
  x ^= x * 0x8d22f6e6u;
  return x;
}
fn owen(v: u32, seed: u32) -> u32 { return reverseBits(laine_karras(reverseBits(v), seed)); }
fn stratified(seed: u32, dim: u32) -> vec2f {
  let key = pcg(seed + dim * 0x9e3779b9u);
  let index = owen(band.sample, key);
  var y = 0u;
  var direction = 0x80000000u;
  for (var i = index; i != 0u; i >>= 1u) {
    y ^= select(0u, direction, (i & 1u) != 0u);
    direction ^= direction >> 1u;
  }
  let scrambled = vec2u(owen(reverseBits(index), pcg(key ^ 1u)), owen(y, pcg(key ^ 2u)));
  return vec2f(scrambled >> vec2u(8u)) / 16777216.0;
}

fn oct_decode(p: u32) -> vec3f {
  let e = unpack2x16snorm(p);
  var n = vec3f(e, 1.0 - abs(e.x) - abs(e.y));
  let t = max(-n.z, 0.0);
  n = vec3f(n.xy + select(vec2f(t), vec2f(-t), n.xy >= vec2f(0.0)), n.z);
  return normalize(n);
}

fn basis(n: vec3f) -> mat3x3f {
  let s = select(-1.0, 1.0, n.z >= 0.0);
  let a = -1.0 / (s + n.z);
  let b = n.x * n.y * a;
  return mat3x3f(vec3f(1.0 + s * n.x * n.x * a, s * b, -s * n.x), vec3f(b, s + n.y * n.y * a, -n.y), n);
}

fn hit_box(node: ptr<function, Node>, origin: vec3f, inv: vec3f, limit: f32) -> f32 {
  let a = ((*node).lo - origin) * inv;
  let b = ((*node).hi - origin) * inv;
  let lo = min(a, b);
  let hi = max(a, b);
  let near = max(max(lo.x, lo.y), max(lo.z, 0.0));
  let far = min(min(hi.x, hi.y), min(hi.z, limit));
  return select(1e30, near, near <= far);
}

fn hit_triangle(ray: Ray, index: u32, best: ptr<function, Hit>) -> bool {
  let v = triangles[index].v;
  let p0 = vertices[v.x].pos;
  let e1 = vertices[v.y].pos - p0;
  let e2 = vertices[v.z].pos - p0;
  let p = cross(ray.dir, e2);
  let det = dot(e1, p);
  if (abs(det) < 1e-12) { return false; }
  let inv = 1.0 / det;
  let s = ray.origin - p0;
  let u = dot(s, p) * inv;
  if (u < 0.0 || u > 1.0) { return false; }
  let q = cross(s, e1);
  let w = dot(ray.dir, q) * inv;
  if (w < 0.0 || u + w > 1.0) { return false; }
  let t = dot(e2, q) * inv;
  if (t <= 1e-5 || t >= (*best).t) { return false; }
  *best = Hit(t, vec2f(u, w), index);
  return true;
}

fn traverse(ray: Ray, limit: f32, any_hit: bool) -> Hit {
  var best = Hit(limit, vec2f(0.0), 0xffffffffu);
  let inv = 1.0 / select(ray.dir, vec3f(1e-9), abs(ray.dir) < vec3f(1e-9));
  var stack: array<u32, STACK_SIZE>;
  var top = 0u;
  var current = 0u;
  for (var step = 0u; step < 2048u; step++) {
    let first = nodes[current].first;
    let count = nodes[current].count;
    if (count > 0u) {
      for (var i = 0u; i < count; i++) {
        if (hit_triangle(ray, first + i, &best) && any_hit) { return best; }
      }
    } else {
      var a = nodes[first];
      var b = nodes[first + 1u];
      let ta = hit_box(&a, ray.origin, inv, best.t);
      let tb = hit_box(&b, ray.origin, inv, best.t);
      let near = select(first + 1u, first, ta <= tb);
      if (min(ta, tb) < 1e30) {
        if (max(ta, tb) < 1e30 && top < STACK_SIZE) {
          stack[top] = first + first + 1u - near;
          top++;
        }
        current = near;
        continue;
      }
    }
    if (top == 0u) { break; }
    top--;
    current = stack[top];
  }
  return best;
}

fn surface_at(ray: Ray, hit: Hit) -> Surface {
  let tri = triangles[hit.tri];
  let a = vertices[tri.v.x];
  let b = vertices[tri.v.y];
  let c = vertices[tri.v.z];
  var geo = normalize(cross(b.pos - a.pos, c.pos - a.pos));
  let weights = vec3f(1.0 - hit.bary.x - hit.bary.y, hit.bary);
  var normal = normalize(mat3x3f(oct_decode(a.normal), oct_decode(b.normal), oct_decode(c.normal)) * weights);
  let front = dot(geo, ray.dir) < 0.0;
  if (!front) { geo = -geo; }
  if (dot(normal, geo) < 0.0) { normal = -normal; }
  // A shading normal facing away from the viewer would give black specks at silhouettes.
  let facing = dot(normal, ray.dir);
  if (facing > -0.01) { normal = normalize(normal - (facing + 0.01) * ray.dir); }
  return Surface(ray.origin + ray.dir * hit.t, geo, normal, tri.material, front);
}

fn environment(d: vec3f) -> vec3f {
  let up = d.y * 0.5 + 0.5;
  return mix(vec3f(0.030, 0.027, 0.028), vec3f(0.10, 0.13, 0.19), smoothstep(0.3, 1.0, up));
}

fn schlick(f0: vec3f, c: f32) -> vec3f { return f0 + (1.0 - f0) * pow(clamp(1.0 - c, 0.0, 1.0), 5.0); }

fn ggx_d(nh: f32, a: f32) -> f32 {
  let a2 = a * a;
  let d = nh * nh * (a2 - 1.0) + 1.0;
  return a2 / (PI * d * d);
}
fn smith_g1(nx: f32, a: f32) -> f32 {
  let a2 = a * a;
  return 2.0 * nx / (nx + sqrt(a2 + (1.0 - a2) * nx * nx));
}

struct Lobes { diffuse: vec3f, f0: vec3f, alpha: f32, spec_chance: f32 }

fn lobes_of(m: u32, pos: vec3f, n: vec3f, v: vec3f) -> Lobes {
  let mat = &scene.materials[m];
  var albedo = (*mat).albedo;
  let checker = (*mat).params[0];
  if (checker.w > 0.0) {
    let cell = floor(pos.xz * checker.w);
    if ((i32(cell.x) + i32(cell.y)) % 2 != 0) { albedo = checker.rgb; }
    let grout = min(fract(pos.xz * checker.w), 1.0 - fract(pos.xz * checker.w));
    albedo *= mix(0.35, 1.0, smoothstep(0.004, 0.012, min(grout.x, grout.y)));
  }
  let alpha = max((*mat).roughness * (*mat).roughness, 0.0015);
  switch (*mat).kind {
    case METAL: { return Lobes(vec3f(0.0), albedo, alpha, 1.0); }
    case COATED: {
      let f0 = vec3f((*mat).params[1].x);
      let f = schlick(f0, dot(n, v)).x;
      let kd = max(albedo.x, max(albedo.y, albedo.z));
      return Lobes(albedo, f0, alpha, clamp(f / (f + kd * (1.0 - f)), 0.1, 0.9));
    }
    default: { return Lobes(albedo, vec3f(0.0), 1.0, 0.0); }
  }
}

// rgb: reflectance times cosine, a: probability density of sample_lobes() picking `l`.
fn eval_lobes(b: Lobes, n: vec3f, v: vec3f, l: vec3f) -> vec4f {
  let nl = dot(n, l);
  let nv = dot(n, v);
  if (nl <= 0.0 || nv <= 0.0) { return vec4f(0.0); }
  let h = normalize(l + v);
  let nh = clamp(dot(n, h), 0.0, 1.0);
  var value = vec3f(0.0);
  var pdf = 0.0;
  var f = vec3f(0.0);
  if (b.spec_chance > 0.0) {
    f = schlick(b.f0, dot(v, h));
    let d = ggx_d(nh, b.alpha);
    let g1 = smith_g1(nv, b.alpha);
    value += f * (d * g1 * smith_g1(nl, b.alpha) / (4.0 * nv));
    pdf += b.spec_chance * d * g1 / (4.0 * nv);
  }
  value += b.diffuse * (1.0 - f) * (nl / PI);
  pdf += (1.0 - b.spec_chance) * nl / PI;
  return vec4f(value, pdf);
}

fn sample_lobes(b: Lobes, n: vec3f, v: vec3f, u: vec2f, pick: f32) -> vec3f {
  let frame = basis(n);
  let phi = 2.0 * PI * u.x;
  if (pick < b.spec_chance) {
    // Visible normals of a GGX surface (Heitz 2018).
    let local = v * frame;
    let vh = normalize(vec3f(b.alpha * local.xy, local.z));
    let len2 = dot(vh.xy, vh.xy);
    let t1 = select(vec3f(1.0, 0.0, 0.0), vec3f(-vh.y, vh.x, 0.0) * inverseSqrt(max(len2, 1e-20)), len2 > 1e-12);
    let t2 = cross(vh, t1);
    let r = sqrt(u.y);
    let p1 = r * cos(phi);
    let s = 0.5 * (1.0 + vh.z);
    let p2 = (1.0 - s) * sqrt(max(0.0, 1.0 - p1 * p1)) + s * r * sin(phi);
    let nh = p1 * t1 + p2 * t2 + sqrt(max(0.0, 1.0 - p1 * p1 - p2 * p2)) * vh;
    let h = frame * normalize(vec3f(b.alpha * nh.xy, max(1e-6, nh.z)));
    return reflect(-v, h);
  }
  let r = sqrt(u.y);
  return normalize(frame * vec3f(r * cos(phi), r * sin(phi), sqrt(max(0.0, 1.0 - u.y))));
}

fn power_heuristic(a: f32, b: f32) -> f32 { return a * a / max(a * a + b * b, 1e-20); }

fn direct_light(s: Surface, b: Lobes, v: vec3f, u: vec2f, pick: f32) -> vec3f {
  let i = min(u32(pick * f32(scene.light_count)), scene.light_count - 1u);
  let light = &scene.lights[i];
  let to = (*light).corner + (*light).eu * u.x + (*light).ev * u.y - s.pos;
  let dist = length(to);
  let l = to / dist;
  let light_normal = normalize(cross((*light).eu, (*light).ev));
  let cos_light = -dot(l, light_normal);
  if (cos_light <= 0.0 || dot(l, s.geo) <= 0.0) { return vec3f(0.0); }
  let f = eval_lobes(b, s.normal, v, l);
  if (f.a <= 0.0) { return vec3f(0.0); }
  let shadow = Ray(s.pos + s.geo * RAY_EPSILON * max(1.0, length(s.pos)), l);
  if (traverse(shadow, dist * 0.999, true).tri != 0xffffffffu) { return vec3f(0.0); }
  let pdf = dist * dist / (cos_light * (*light).area * f32(scene.light_count));
  return f.rgb * (*light).emission * (power_heuristic(pdf, f.a) / pdf);
}

fn fresnel_dielectric(c: f32, eta: f32) -> f32 {
  let g2 = 1.0 - eta * eta * (1.0 - c * c);
  if (g2 <= 0.0) { return 1.0; }
  let ct = sqrt(g2);
  let rs = (eta * c - ct) / (eta * c + ct);
  let rp = (c - eta * ct) / (c + eta * ct);
  return 0.5 * (rs * rs + rp * rp);
}

fn camera_ray(pixel: vec2u, seed: u32) -> Ray {
  let jitter = stratified(seed, 0u);
  // Tent filter over two pixels.
  let tent = select(1.0 - sqrt(2.0 - 2.0 * jitter), sqrt(2.0 * jitter) - 1.0, jitter < vec2f(0.5));
  let ndc = (vec2f(pixel) + 0.5 + tent) / vec2f(scene.size) * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
  let dir = vec3f(ndc * vec2f(scene.lens.y, 1.0) * scene.lens.x, -1.0) * scene.lens.w;
  let u = stratified(seed, 1u);
  let lens = scene.lens.z * sqrt(u.x) * vec2f(cos(2.0 * PI * u.y), sin(2.0 * PI * u.y));
  let to_world = mat3x3f(scene.camera[0].xyz, scene.camera[1].xyz, scene.camera[2].xyz);
  return Ray(scene.camera[3].xyz + to_world * vec3f(lens, 0.0), normalize(to_world * (dir - vec3f(lens, 0.0))));
}

fn trace_path(pixel: vec2u, seed: u32) -> vec3f {
  var ray = camera_ray(pixel, seed);
  var radiance = vec3f(0.0);
  var throughput = vec3f(1.0);
  var last_pdf = 0.0;          // 0: camera or mirror-like, no light sampling competed with it
  let bounces = min(MAX_BOUNCES, band.bounces);
  for (var bounce = 0u; bounce < bounces; bounce++) {
    let hit = traverse(ray, 1e20, false);
    var add = vec3f(0.0);
    if (hit.tri == 0xffffffffu) {
      add = throughput * environment(ray.dir);
      radiance += add;
      break;
    }
    let s = surface_at(ray, hit);
    let mat = &scene.materials[s.material];
    if ((*mat).kind == EMITTER) {
      if (s.front) {
        var weight = 1.0;
        if (last_pdf > 0.0) {
          let light = scene.lights[u32((*mat).ior)];
          let pdf = hit.t * hit.t / (max(-dot(ray.dir, s.geo), 1e-4) * light.area * f32(scene.light_count));
          weight = power_heuristic(last_pdf, pdf);
        }
        add = throughput * (*mat).emission * weight;
      }
      radiance += min(add, vec3f(select(12.0, 40.0, bounce == 0u)));
      break;
    }
    let v = -ray.dir;
    let offset = s.geo * RAY_EPSILON * max(1.0, length(s.pos));
    if ((*mat).kind == GLASS) {
      if (!s.front) { throughput *= exp(-(*mat).absorption * hit.t); }
      let eta = select((*mat).ior, 1.0 / (*mat).ior, s.front);
      let reflectance = fresnel_dielectric(dot(v, s.normal), eta);
      let out = refract(ray.dir, s.normal, eta);
      if (rand() < reflectance || all(out == vec3f(0.0))) {
        ray = Ray(s.pos + offset, reflect(ray.dir, s.normal));
      } else {
        ray = Ray(s.pos - offset, normalize(out));
      }
      last_pdf = 0.0;
      continue;
    }
    let lobes = lobes_of(s.material, s.pos, s.normal, v);
    let dim = 4u * bounce;
    let u_light = stratified(seed, dim + 2u);
    let u_bsdf = stratified(seed, dim + 3u);
    let pick = stratified(seed, dim + 4u);
    radiance += min(throughput * direct_light(s, lobes, v, u_light, pick.x), vec3f(12.0));
    let l = sample_lobes(lobes, s.normal, v, u_bsdf, pick.y);
    let f = eval_lobes(lobes, s.normal, v, l);
    if (f.a <= 0.0 || dot(l, s.geo) <= 0.0) { break; }
    throughput *= f.rgb / f.a;
    last_pdf = f.a;
    if (bounce > 2u) {
      let keep = clamp(max(throughput.x, max(throughput.y, throughput.z)), 0.05, 0.95);
      if (rand() > keep) { break; }
      throughput /= keep;
    }
    ray = Ray(s.pos + offset, l);
  }
  return radiance;
}

@compute @workgroup_size(GROUP_X, GROUP_Y)
fn trace(@builtin(global_invocation_id) id: vec3u) {
  let pixel = vec2u(id.x, id.y + band.first_row);
  if (pixel.x >= scene.size.x || id.y >= band.rows || pixel.y >= scene.size.y) { return; }
  let index = pixel.y * scene.size.x + pixel.x;
  let seed = pcg(index ^ pcg(scene.frame));
  rng = pcg(seed + band.sample * 0x9e3779b9u);
  let c = trace_path(pixel, seed);
  let ok = all(c >= vec3f(0.0)) && all(c < vec3f(1e6));
  let value = select(vec4f(0.0, 0.0, 0.0, 1.0), vec4f(c, 1.0), ok);
  if (band.sample == 0u) { accum[index] = value; } else { accum[index] += value; }
}

@group(0) @binding(5) var target_image: texture_storage_2d<rgba8unorm, write>;

fn aces(c: vec3f) -> vec3f {
  let in = mat3x3f(vec3f(0.59719, 0.07600, 0.02840), vec3f(0.35458, 0.90834, 0.13383), vec3f(0.04823, 0.01566, 0.83777));
  let out = mat3x3f(vec3f(1.60475, -0.10208, -0.00327), vec3f(-0.53108, 1.10813, -0.07276), vec3f(-0.07367, -0.00605, 1.07602));
  let v = in * c;
  return clamp(out * ((v * (v + 0.0245786) - 0.000090537) / (v * (0.983729 * v + 0.4329510) + 0.238081)), vec3f(0.0), vec3f(1.0));
}

@compute @workgroup_size(8, 8)
fn resolve(@builtin(global_invocation_id) id: vec3u) {
  if (any(id.xy >= scene.size)) { return; }
  let sum = accum[id.y * scene.size.x + id.x];
  let uv = (vec2f(id.xy) + 0.5) / vec2f(scene.size) - 0.5;
  let c = aces(sum.rgb / sum.w * 1.5 * (1.0 - 0.55 * dot(uv, uv)));
  let srgb = select(1.055 * pow(c, vec3f(1.0 / 2.4)) - 0.055, c * 12.92, c <= vec3f(0.0031308));
  textureStore(target_image, vec2i(id.xy), vec4f(srgb, 1.0));
}
