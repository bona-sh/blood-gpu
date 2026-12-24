// Compute features: workgroup memory, atomics, barriers, overrides, storage textures, runtime arrays.

@id(10) override GROUP: u32 = 64u;
override BINS: u32 = 16u;
override SCALE: f32 = 2.0 * 1.5;
override DOUBLE_BINS: u32 = BINS * 2u;

struct Particle {
    position: vec3<f32>,
    life: f32,
    velocity: vec3<f32>,
    seed: u32,
}

struct Params {
    count: u32,
    dt: f32,
    bounds: vec2<f32>,
}

struct Counters {
    alive: atomic<u32>,
    dead: atomic<i32>,
    bins: array<atomic<u32>, 16>,
}

struct Tail {
    header: vec4<u32>,
    items: array<vec3<f32>>,
}

@group(0) @binding(0) var<uniform> params: Params;
@group(0) @binding(1) var<storage, read_write> particles: array<Particle>;
@group(0) @binding(2) var<storage, read_write> counters: Counters;
@group(0) @binding(3) var<storage, read_write> tail: Tail;
@group(0) @binding(4) var<storage, read> source: array<u32>;
@group(0) @binding(5) var<storage, read_write> sums: array<u32>;

@group(1) @binding(0) var input_image: texture_2d<f32>;
@group(1) @binding(1) var output_image: texture_storage_2d<rgba16float, write>;
@group(1) @binding(2) var depth_image: texture_depth_2d;
@group(1) @binding(3) var layers: texture_storage_2d_array<rgba8unorm, write>;
@group(1) @binding(4) var volume: texture_3d<f32>;
@group(1) @binding(5) var ms_image: texture_multisampled_2d<f32>;
@group(1) @binding(6) var ids: texture_2d<u32>;
@group(1) @binding(7) var linear_sampler: sampler;
@group(1) @binding(8) var accum: texture_storage_2d<r32float, read_write>;

var<workgroup> scratch: array<u32, GROUP>;
var<workgroup> histogram: array<atomic<u32>, DOUBLE_BINS>;
var<workgroup> total: atomic<u32>;
var<workgroup> shared_max: f32;

fn hash(v: u32) -> u32 {
    var x = v * 747796405u + 2891336453u;
    x = ((x >> ((x >> 28u) + 4u)) ^ x) * 277803737u;
    return (x >> 22u) ^ x;
}

fn next(state: ptr<function, u32>) -> f32 {
    *state = hash(*state);
    return f32(*state) / 4294967295.0;
}

@compute @workgroup_size(GROUP)
fn simulate(@builtin(global_invocation_id) id: vec3<u32>, @builtin(local_invocation_index) local: u32) {
    let i = id.x;
    if i >= params.count { return; }
    var p = particles[i];
    p.velocity.y -= 9.81 * params.dt;
    p.position += p.velocity * params.dt * SCALE;
    p.life -= params.dt;
    if p.life <= 0.0 {
        var seed = p.seed;
        p.position = vec3<f32>(next(&seed), next(&seed), next(&seed)) * 2.0 - 1.0;
        p.velocity = vec3<f32>(0.0);
        p.life = 1.0 + next(&seed);
        p.seed = seed;
        atomicAdd(&counters.dead, 1);
    } else {
        atomicAdd(&counters.alive, 1u);
    }
    particles[i] = p;
    particles[i].velocity[local % 3u] *= 0.99;
    atomicAdd(&counters.bins[hash(i) % 16u], 1u);
    tail.items[i] = p.position;
}

@compute @workgroup_size(GROUP, 1, 1)
fn prefix_sum(
    @builtin(workgroup_id) group: vec3<u32>,
    @builtin(local_invocation_id) local: vec3<u32>,
) {
    let base = group.x * GROUP;
    scratch[local.x] = source[base + local.x];
    workgroupBarrier();
    for (var step = 1u; step < GROUP; step <<= 1u) {
        var value = 0u;
        if (local.x & step) != 0u {
            value = scratch[(local.x | (step - 1u)) - step];
        }
        workgroupBarrier();
        scratch[local.x] += value;
        workgroupBarrier();
    }
    sums[base + local.x] = scratch[local.x];
    let previous = atomicMax(&total, scratch[local.x]);
    if previous == 0u {
        storageBarrier();
    }
}

@compute @workgroup_size(8, 8)
fn histogram_main(@builtin(global_invocation_id) id: vec3<u32>, @builtin(local_invocation_index) index: u32) {
    let size = textureDimensions(input_image);
    if all(id.xy < size) {
        let c = textureLoad(input_image, id.xy, 0).rgb;
        let luma = dot(c, vec3<f32>(0.2126, 0.7152, 0.0722));
        let bin = min(u32(luma * f32(BINS)), BINS - 1u);
        atomicAdd(&histogram[bin], 1u);
    }
    workgroupBarrier();
    if index < BINS {
        atomicAdd(&counters.bins[index], atomicLoad(&histogram[index]));
    }
}

@compute @workgroup_size(8, 8)
fn images(@builtin(global_invocation_id) id: vec3<u32>) {
    let size = textureDimensions(output_image);
    let uv = (vec2<f32>(id.xy) + 0.5) / vec2<f32>(size);
    let texel = vec2<i32>(id.xy);
    var color = textureSampleLevel(input_image, linear_sampler, uv, 0.0);
    color += textureLoad(volume, vec3<u32>(id.xy, id.x % 4u), 0);
    color += textureLoad(ms_image, texel, 1);
    color.r += textureLoad(depth_image, texel, 0);
    color.g += f32(textureLoad(ids, texel - vec2<i32>(1, 1), 0).x);
    let old = textureLoad(accum, texel);
    textureStore(accum, texel, old + vec4<f32>(color.r));
    textureStore(output_image, id.xy, color);
    textureStore(layers, id.xy, id.z, vec4<f32>(color.rgb, 1.0));
}
