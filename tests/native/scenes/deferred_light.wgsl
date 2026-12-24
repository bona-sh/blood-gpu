// ---- tiled light culling: one workgroup per 16x16 tile ----
@group(1) @binding(11) var<storage, read> lights: array<Light>;
@group(1) @binding(12) var<storage, read_write> tile_bits: array<u32>;     // 32 words per tile, one bit per light
@group(1) @binding(13) var<storage, read_write> stats: array<atomic<u32>, 20>; // total, maximum, busy tiles, sky tiles, 16-bin histogram
@group(1) @binding(14) var<storage, read> tile_bits_in: array<u32>;
@group(1) @binding(15) var lit_out: texture_storage_2d<rgba16float, write>;

const TILE = 16u;
var<workgroup> near_bits: atomic<u32>;
var<workgroup> far_bits: atomic<u32>;
var<workgroup> found: array<atomic<u32>, 32>;
struct Box { lo: vec3f, hi: vec3f, empty: u32 }
var<workgroup> box: Box;

@compute @workgroup_size(16, 16)
fn cull_lights(@builtin(global_invocation_id) id: vec3u, @builtin(workgroup_id) tile: vec3u, @builtin(local_invocation_index) li: u32,
               @builtin(num_workgroups) tiles: vec3u) {
    // not every implementation clears workgroup memory
    if (li == 0u) {
        atomicStore(&near_bits, 0xffffffffu);
        atomicStore(&far_bits, 0u);
    }
    if (li < 32u) { atomicStore(&found[li], 0u); }
    workgroupBarrier();
    let size = vec2u(frame.size);
    if (all(id.xy < size)) {
        let d = textureLoad(g_depth, id.xy, 0);
        if (d < 1.0) {
            // the bits of positive floats sort like the floats
            atomicMin(&near_bits, bitcast<u32>(d));
            atomicMax(&far_bits, bitcast<u32>(d));
        }
    }
    workgroupBarrier();
    if (li == 0u) {
        let far = atomicLoad(&far_bits);
        if (far == 0u) { box = Box(vec3f(), vec3f(), 1u); }
        else {
            let d0 = bitcast<f32>(atomicLoad(&near_bits));
            let d1 = bitcast<f32>(far);
            let u0 = vec2f(tile.xy * TILE) / frame.size;
            let u1 = vec2f((tile.xy + 1u) * TILE) / frame.size;
            var lo = vec3f(1e9);
            var hi = vec3f(-1e9);
            for (var i = 0u; i < 8u; i++) {
                let uv = vec2f(select(u0.x, u1.x, (i & 1u) != 0u), select(u0.y, u1.y, (i & 2u) != 0u));
                let p = view_at(uv, select(d0, d1, (i & 4u) != 0u));
                lo = min(lo, p);
                hi = max(hi, p);
            }
            box = Box(lo, hi, 0u);
        }
    }
    let b = workgroupUniformLoad(&box);
    if (b.empty == 0u) {
        for (var i = li; i < frame.light_count; i += TILE * TILE) {
            let l = lights[i];
            let c = (frame.view * vec4f(l.pos, 1.0)).xyz;
            let gap = c - clamp(c, b.lo, b.hi);
            if (dot(gap, gap) < l.radius * l.radius) { atomicOr(&found[i / 32u], 1u << (i % 32u)); }
        }
    }
    workgroupBarrier();
    if (li < 32u) { tile_bits[(tile.y * tiles.x + tile.x) * 32u + li] = atomicLoad(&found[li]); }
    if (li == 0u) {
        var n = 0u;
        for (var i = 0u; i < 32u; i++) { n += countOneBits(atomicLoad(&found[i])); }
        atomicAdd(&stats[0], n);
        atomicMax(&stats[1], n);
        if (n > 0u) { atomicAdd(&stats[2], 1u); }
        if (b.empty != 0u) { atomicAdd(&stats[3], 1u); }
        atomicAdd(&stats[4u + min(n / 4u, 15u)], 1u);
    }
}

fn night_sky(dir: vec3f) -> vec3f {
    let up = max(dir.y, 0.0);
    var c = mix(vec3f(0.115, 0.070, 0.085), vec3f(0.006, 0.010, 0.026), 1.0 - exp(-5.0 * up));
    if (dir.y > 0.02) {
        let q = dir.xz / (dir.y + 0.15);
        let cloud = smoothstep(0.42, 0.75, tfbm(q * 0.05 + 0.5, 8, 5, 5u));
        c = mix(c, vec3f(0.060, 0.044, 0.060), cloud * 0.8);
        let m = dot(dir, frame.moon.xyz);
        c += vec3f(1.6, 1.7, 1.9) * smoothstep(0.99935, 0.9995, m) * (1.0 - 0.7 * cloud) + vec3f(0.10, 0.12, 0.17) * pow(max(m, 0.0), 160.0);
    }
    return c;
}

@compute @workgroup_size(8, 8)
fn light_pixels(@builtin(global_invocation_id) id: vec3u) {
    let size = vec2u(frame.size);
    if (any(id.xy >= size)) { return; }
    let uv = (vec2f(id.xy) + 0.5) / frame.size;
    let depth = textureLoad(g_depth, id.xy, 0);
    let clip = frame.inv_view_proj * vec4f(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
    let world = clip.xyz / clip.w;
    let ray = world - frame.eye.xyz;
    let dist = length(ray);
    let dir = ray / dist;
    if (depth >= 1.0) {
        textureStore(lit_out, id.xy, vec4f(night_sky(dir), 1.0));
        return;
    }
    let ar = textureLoad(g_albedo, id.xy, 0);
    let nm = textureLoad(g_normal, id.xy, 0);
    let ao = textureLoad(ao_in, id.xy, 0).x;
    var s: Surface;
    s.albedo = ar.rgb;
    s.rough = max(ar.a, 0.06);
    s.metal = nm.a;
    s.n = normalize(nm.xyz * 2.0 - 1.0);
    s.v = -dir;
    var c = direct_light(s, frame.moon.xyz) * vec3f(0.10, 0.13, 0.20) * ao;
    let ambient = mix(vec3f(0.050, 0.040, 0.036), vec3f(0.040, 0.048, 0.075), s.n.y * 0.5 + 0.5);
    c += s.albedo * ambient * ao * 1.6;
    let fr = f_schlick(vec3f(0.04), max(dot(s.n, s.v), 0.0));
    c += night_sky(reflect(dir, s.n)) * fr * (1.0 - s.rough) * ao;

    let across = (size.x + TILE - 1u) / TILE;
    let tile = (id.y / TILE * across + id.x / TILE) * 32u;
    for (var w = 0u; w < 32u; w++) {
        var bits = tile_bits_in[tile + w];
        for (var guard = 0u; guard < 32u && bits != 0u; guard++) {
            let l = lights[w * 32u + firstTrailingBit(bits)];
            bits &= bits - 1u;
            let d = l.pos - world;
            let d2 = dot(d, d);
            let k = d2 / (l.radius * l.radius);
            if (k < 1.0) {
                let fade = (1.0 - k * k) * (1.0 - k * k) / (d2 + 0.6);
                c += direct_light(s, d / sqrt(d2)) * l.color * fade * mix(ao, 1.0, 0.4);
            }
        }
    }
    c += textureLoad(g_emissive, id.xy, 0).rgb;
    // light haze that thickens towards the ground
    let haze = 1.0 - exp(-dist * 0.0032 * exp(-max(world.y, 0.0) * 0.02));
    c = mix(c, vec3f(0.105, 0.070, 0.085), haze);
    textureStore(lit_out, id.xy, vec4f(c, 1.0));
}
