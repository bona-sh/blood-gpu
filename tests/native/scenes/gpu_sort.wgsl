// Radix sort (4 bits a pass) of key/payload pairs, multi-level prefix sum and bitonic sort.

struct Params {
  count: u32, shift: u32, blocks: u32, mode: u32,
  source: u32, parent: u32, has_parent: u32, panel: u32,
  k: u32, j: u32, seed: u32, plot_mode: u32,
  plot_size: vec2u, image_size: vec2u,
}
struct Stats {
  inversions: atomic<u32>, xor_keys: atomic<u32>, sum_keys: atomic<u32>, lowest: atomic<u32>, highest: atomic<u32>,
  digits: array<array<atomic<u32>, 16>, 8>,
}

@group(0) @binding(0) var<storage, read> source: array<vec2u>;
@group(0) @binding(1) var<storage, read_write> dest: array<vec2u>;
@group(0) @binding(2) var<storage, read_write> sums: array<u32>;
@group(0) @binding(3) var<storage, read_write> stats: Stats;
@group(0) @binding(4) var<storage, read_write> plot: array<atomic<u32>>;
@group(1) @binding(0) var<uniform> params: Params;

const LANES = 256u;
const PER_LANE = 4u;
const BLOCK = LANES * PER_LANE;
const RADIX = 16u;
const BITONIC_BLOCK = 1024u;

var<workgroup> histogram: array<atomic<u32>, RADIX>;
var<workgroup> lane_sums: array<u32, LANES>;
var<workgroup> block_total: u32;
var<workgroup> pairs: array<vec2u, BLOCK>;
var<workgroup> digit_start: array<u32, RADIX>;
var<workgroup> keys: array<u32, BITONIC_BLOCK>;
var<private> held: array<vec2u, PER_LANE>;

fn pcg(v: u32) -> u32 {
  let s = v * 747796405u + 2891336453u;
  let w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
  return (w >> 22u) ^ w;
}

// ---- Input ----------------------------------------------------------------------------------

fn make_key(i: u32) -> u32 {
  let r = pcg(i ^ params.seed);
  switch params.mode {
    case 0u: { return r; }
    case 1u: { return (r >> 28u) * 0x0f0f0f0fu + 0x08080808u; }
    case 2u: {
      // Roughly normal floats; flipping bits makes their unsigned order the numeric order.
      let r2 = pcg(r);
      let sum = (r & 0xffffu) + (r >> 16u) + (r2 & 0xffffu) + (r2 >> 16u);
      let bits = bitcast<u32>(f32(i32(sum) - 131070) / 8192.0);
      return bits ^ (u32(bitcast<i32>(bits) >> 31u) | 0x80000000u);
    }
    default: {
      let phase = extractBits(i * 6u, 9u, 13u);
      let t = min(phase, 8191u - phase);
      let smooth_step = ((t * t) >> 12u) * (12288u - 2u * t) >> 12u;
      return min(smooth_step, 4095u) * 900000u + 200000000u + (r >> 5u) + countOneBits(r) * 1000000u;
    }
  }
}

@compute @workgroup_size(LANES)
fn generate(@builtin(global_invocation_id) id: vec3u) {
  if (id.x < params.count) { dest[id.x] = vec2u(make_key(id.x), id.x); }
}
@compute @workgroup_size(LANES)
fn copy_keys(@builtin(global_invocation_id) id: vec3u) {
  if (id.x < params.count) { sums[id.x] = source[id.x].x & params.k; }
}

// ---- Prefix sum -----------------------------------------------------------------------------

// Exclusive scan of lane_sums; the total goes to block_total.
fn scan_lanes(lane: u32) {
  for (var d = 1u; d < LANES; d <<= 1u) {
    workgroupBarrier();
    if (((lane + 1u) & (2u * d - 1u)) == 0u) { lane_sums[lane] += lane_sums[lane - d]; }
  }
  workgroupBarrier();
  if (lane == LANES - 1u) {
    block_total = lane_sums[lane];
    lane_sums[lane] = 0u;
  }
  for (var d = LANES / 2u; d > 0u; d >>= 1u) {
    workgroupBarrier();
    if (((lane + 1u) & (2u * d - 1u)) == 0u) {
      let left = lane_sums[lane - d];
      lane_sums[lane - d] = lane_sums[lane];
      lane_sums[lane] += left;
    }
  }
  workgroupBarrier();
}

fn load_sum(i: u32) -> u32 {
  if (i >= params.count) { return 0u; }
  return sums[params.source + i];
}

@compute @workgroup_size(LANES)
fn scan_reduce(@builtin(local_invocation_index) lane: u32, @builtin(workgroup_id) group: vec3u) {
  lane_sums[lane] = load_sum(group.x * LANES + lane);
  scan_lanes(lane);
  if (lane == 0u) { sums[params.parent + group.x] = block_total; }
}

@compute @workgroup_size(LANES)
fn scan_spread(@builtin(local_invocation_index) lane: u32, @builtin(workgroup_id) group: vec3u) {
  let i = group.x * LANES + lane;
  lane_sums[lane] = load_sum(i);
  scan_lanes(lane);
  var base = 0u;
  if (params.has_parent != 0u) { base = sums[params.parent + group.x]; }
  if (i < params.count) { sums[params.source + i] = base + lane_sums[lane]; }
}

// ---- Radix sort -----------------------------------------------------------------------------

@compute @workgroup_size(LANES)
fn radix_count(@builtin(local_invocation_index) lane: u32, @builtin(workgroup_id) group: vec3u) {
  // not every implementation clears workgroup memory
  if (lane < RADIX) { atomicStore(&histogram[lane], 0u); }
  workgroupBarrier();
  for (var i = 0u; i < PER_LANE; i++) {
    let at = group.x * BLOCK + lane * PER_LANE + i;
    if (at < params.count) { atomicAdd(&histogram[extractBits(source[at].x, params.shift, 4u)], 1u); }
  }
  workgroupBarrier();
  if (lane < RADIX) { sums[lane * params.blocks + group.x] = atomicLoad(&histogram[lane]); }
}

fn local_digit(i: u32) -> u32 { return (pairs[i].x >> params.shift) & 15u; }

@compute @workgroup_size(LANES)
fn radix_scatter(@builtin(local_invocation_index) lane: u32, @builtin(workgroup_id) group: vec3u) {
  let first = lane * PER_LANE;
  for (var i = 0u; i < PER_LANE; i++) { pairs[first + i] = source[group.x * BLOCK + first + i]; }
  // Four stable one-bit splits sort the block by this pass's digit.
  for (var bit = params.shift; bit < params.shift + 4u; bit++) {
    workgroupBarrier();
    var zeros = 0u;
    for (var i = 0u; i < PER_LANE; i++) {
      held[i] = pairs[first + i];
      zeros += 1u - ((held[i].x >> bit) & 1u);
    }
    lane_sums[lane] = zeros;
    scan_lanes(lane);
    var before = lane_sums[lane];
    let total = workgroupUniformLoad(&block_total);
    for (var i = 0u; i < PER_LANE; i++) {
      if (((held[i].x >> bit) & 1u) == 0u) {
        pairs[before] = held[i];
        before++;
      } else {
        pairs[total + first + i - before] = held[i];
      }
    }
  }
  workgroupBarrier();
  for (var i = first; i < first + PER_LANE; i++) {
    let digit = local_digit(i);
    var starts = i == 0u;
    if (!starts) { starts = local_digit(i - 1u) != digit; }
    if (starts) { digit_start[digit] = i; }
  }
  workgroupBarrier();
  for (var i = first; i < first + PER_LANE; i++) {
    let digit = local_digit(i);
    dest[sums[digit * params.blocks + group.x] + i - digit_start[digit]] = pairs[i];
  }
}

// ---- Bitonic sort of the keys, in place in `sums` ---------------------------------------------

fn order_local(a: u32, b: u32) {
  let x = keys[a];
  let y = keys[b];
  if (x > y) { keys[a] = y; keys[b] = x; }
}
fn order_storage(a: u32, b: u32) {
  let x = sums[a];
  let y = sums[b];
  sums[a] = min(x, y);
  sums[b] = max(x, y);
}

@compute @workgroup_size(LANES)
fn bitonic_block(@builtin(local_invocation_index) lane: u32, @builtin(workgroup_id) group: vec3u) {
  let base = group.x * BITONIC_BLOCK;
  for (var i = lane; i < BITONIC_BLOCK; i += LANES) { keys[i] = sums[base + i]; }
  for (var k = 2u; k <= BITONIC_BLOCK; k <<= 1u) {
    workgroupBarrier();
    for (var i = lane; i < BITONIC_BLOCK / 2u; i += LANES) {
      let block = i / (k / 2u) * k;
      let off = i % (k / 2u);
      order_local(block + off, block + k - 1u - off);
    }
    for (var j = k / 2u; j > 1u; j >>= 1u) {
      workgroupBarrier();
      for (var i = lane; i < BITONIC_BLOCK / 2u; i += LANES) {
        let a = insertBits(i << 1u, i, 0u, firstTrailingBit(j) - 1u) & ~(j / 2u);
        order_local(a, a + j / 2u);
      }
    }
  }
  workgroupBarrier();
  for (var i = lane; i < BITONIC_BLOCK; i += LANES) { sums[base + i] = keys[i]; }
}

@compute @workgroup_size(LANES)
fn bitonic_flip(@builtin(global_invocation_id) id: vec3u) {
  let half = params.k / 2u;
  let block = id.x / half * params.k;
  let off = id.x % half;
  order_storage(block + off, block + params.k - 1u - off);
}
@compute @workgroup_size(LANES)
fn bitonic_step(@builtin(global_invocation_id) id: vec3u) {
  let half = params.j / 2u;
  let a = id.x / half * params.j + id.x % half;
  order_storage(a, a + half);
}
// The remaining steps stay inside one 512-key block, so storage barriers are enough.
@compute @workgroup_size(LANES)
fn bitonic_finish(@builtin(local_invocation_index) lane: u32, @builtin(workgroup_id) group: vec3u) {
  let base = group.x * 2u * LANES;
  for (var half = LANES; half > 0u; half >>= 1u) {
    let a = base + lane / half * half * 2u + lane % half;
    order_storage(a, a + half);
    storageBarrier();
  }
}

// ---- Checks and picture -----------------------------------------------------------------------

@compute @workgroup_size(LANES)
fn check(@builtin(global_invocation_id) id: vec3u) {
  if (id.x >= params.count) { return; }
  let here = source[id.x];
  if (id.x > 0u) {
    let last = source[id.x - 1u];
    if (last.x > here.x || (last.x == here.x && last.y >= here.y)) { atomicAdd(&stats.inversions, 1u); }
  }
  atomicXor(&stats.xor_keys, here.x);
  atomicAdd(&stats.sum_keys, here.x);
  atomicMin(&stats.lowest, here.x);
  atomicMax(&stats.highest, here.x);
  for (var d = 0u; d < 8u; d++) { atomicAdd(&stats.digits[d][(here.x >> (4u * d)) & 15u], 1u); }
}

fn plot_height(key: u32) -> f32 {
  if (params.plot_mode == 2u) {
    let bits = select(~key, key ^ 0x80000000u, (key & 0x80000000u) != 0u);
    return bitcast<f32>(bits) / 26.0 + 0.5;
  }
  return f32(key >> 8u) / 16777216.0;
}

@compute @workgroup_size(LANES)
fn scatter_plot(@builtin(global_invocation_id) id: vec3u) {
  if (id.x >= params.count) { return; }
  let size = params.plot_size;
  let x = min(u32(f32(id.x) / f32(params.count) * f32(size.x)), size.x - 1u);
  let y = min(u32(clamp(1.0 - plot_height(source[id.x].x), 0.0, 1.0) * f32(size.y)), size.y - 1u);
  let cell = vec2u(params.panel % 4u, params.panel / 4u) * size + vec2u(x, y);
  atomicAdd(&plot[cell.y * params.image_size.x + cell.x], 1u);
}

@group(0) @binding(5) var image: texture_storage_2d<rgba8unorm, write>;

fn hue(h: f32) -> vec3f { return clamp(abs(fract(h + vec3f(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0) - 1.0, vec3f(0.0), vec3f(1.0)); }

@compute @workgroup_size(8, 8)
fn show(@builtin(global_invocation_id) id: vec3u) {
  if (any(id.xy >= params.image_size)) { return; }
  let cell = id.xy % params.plot_size;
  let hits = atomicLoad(&plot[id.y * params.image_size.x + id.x]);
  let average = f32(params.count) / f32(params.plot_size.x * params.plot_size.y);
  let density = 1.0 - exp(-f32(hits) / average * 0.45);
  let height = 1.0 - f32(cell.y) / f32(params.plot_size.y);
  var c = vec3f(0.022, 0.026, 0.040) + mix(hue(0.02 + 0.80 * height), vec3f(1.0), 0.15) * density;
  let grid = cell * vec2u(4u) % params.plot_size;
  if (any(grid < vec2u(4u)) && hits == 0u) { c += 0.022; }
  if (any(cell < vec2u(2u)) || any(cell >= params.plot_size - vec2u(2u))) { c = vec3f(0.18, 0.20, 0.26); }
  textureStore(image, id.xy, vec4f(pow(clamp(c, vec3f(0.0), vec3f(1.0)), vec3f(1.0 / 2.2)), 1.0));
}
