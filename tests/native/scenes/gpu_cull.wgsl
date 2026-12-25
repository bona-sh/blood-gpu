// Two-phase occlusion culling. Phase 0 draws what was visible last frame; its depth becomes a Hi-Z pyramid;
// phase 1 tests everything against it and draws what phase 0 missed.
// Lists are built with count / prefix sum / scatter, so their order never depends on thread timing.
struct Inst { pos: vec3f, scale: f32, yaw: f32, kind: u32, tint: u32, shade: f32 }
struct Mesh { index_count: u32, first_index: u32, base_vertex: i32, radius: f32, middle: f32, a: f32, b: f32, c: f32 }
struct Cull {
    view: mat4x4f,
    planes: array<vec4f, 6>,
    eye: vec4f,
    proj: vec4f,          // proj[0][0], proj[1][1], proj[2][2], proj[3][2]
    lod: vec4f,
    count: u32, phase: u32, occlusion: u32, groups: u32,
}
const BUCKETS = 12u;      // 4 kinds x 3 levels of detail
const NONE = 0xffu;

@group(0) @binding(0) var<uniform> cull: Cull;
@group(0) @binding(1) var<storage, read> insts: array<Inst>;
@group(0) @binding(2) var<storage, read> meshes: array<Mesh>;
@group(0) @binding(3) var<storage, read_write> seen: array<u32>;        // visible at the end of the last frame
@group(0) @binding(4) var<storage, read_write> bucket_of: array<u32>;
@group(0) @binding(5) var<storage, read_write> offsets: array<u32>;     // [bucket][workgroup]
@group(0) @binding(6) var<storage, read_write> args: array<u32>;        // 5 words per draw, phase 1 after phase 0
@group(0) @binding(7) var<storage, read_write> list: array<u32>;
@group(0) @binding(8) var hiz: texture_2d<f32>;

fn in_frustum(c: vec3f, r: f32) -> bool {
    for (var i = 0; i < 6; i++) { if (dot(cull.planes[i], vec4f(c, 1.0)) < -r) { return false; } }
    return true;
}
// Screen rectangle of a sphere in view space (Mara and McGuire 2013); false when it touches the near plane.
fn hidden(c: vec3f, r: f32) -> bool {
    let v = (cull.view * vec4f(c, 1.0)).xyz;
    let z = -v.z;
    if (z - r < 0.5) { return false; }
    let near = -cull.proj.z + cull.proj.w / (z - r);   // depth of the closest point
    let k = z * z - r * r;
    let tx = sqrt(v.x * v.x + k);
    let ty = sqrt(v.y * v.y + k);
    let x0 = (tx * v.x - z * r) / (tx * z + v.x * r) * cull.proj.x;
    let x1 = (tx * v.x + z * r) / (tx * z - v.x * r) * cull.proj.x;
    let y0 = (ty * v.y - z * r) / (ty * z + v.y * r) * cull.proj.y;
    let y1 = (ty * v.y + z * r) / (ty * z - v.y * r) * cull.proj.y;
    let lo = clamp(vec2f(x0, -y1) * 0.5 + 0.5, vec2f(0.0), vec2f(1.0));
    let hi = clamp(vec2f(x1, -y0) * 0.5 + 0.5, vec2f(0.0), vec2f(1.0));
    let size = vec2f(textureDimensions(hiz));
    let span = max((hi.x - lo.x) * size.x, (hi.y - lo.y) * size.y);
    let mip = min(u32(ceil(log2(max(span, 1.0)))), textureNumLevels(hiz) - 1u);
    let top = vec2i(textureDimensions(hiz, mip)) - 1;
    let a = clamp(vec2i(lo * vec2f(top + 1)), vec2i(0), top);
    let b = clamp(vec2i(hi * vec2f(top + 1)), vec2i(0), top);
    let d = max(max(textureLoad(hiz, a, mip).x, textureLoad(hiz, b, mip).x),
                max(textureLoad(hiz, vec2i(a.x, b.y), mip).x, textureLoad(hiz, vec2i(b.x, a.y), mip).x));
    return near > d;
}

var<workgroup> counts: array<atomic<u32>, BUCKETS>;
var<workgroup> mine: array<u32, 256>;

@compute @workgroup_size(256)
fn mark(@builtin(global_invocation_id) id: vec3u, @builtin(local_invocation_index) li: u32, @builtin(workgroup_id) wg: vec3u) {
    // not every implementation clears workgroup memory, and a wrong count here can keep the GPU busy for ever
    if (li < BUCKETS) { atomicStore(&counts[li], 0u); }
    workgroupBarrier();
    let i = id.x;
    var bucket = NONE;
    if (i < cull.count) {
        let s = insts[i];
        let dist = distance(s.pos, cull.eye.xyz);
        let lod = u32(dist > cull.lod.x) + u32(dist > cull.lod.y);
        let m = meshes[s.kind * 3u];
        let c = s.pos + vec3f(0.0, m.middle * s.scale, 0.0);
        let r = m.radius * s.scale;
        let inside = in_frustum(c, r) && dist < cull.lod.z;
        let early = inside && seen[i] != 0u;
        if (cull.phase == 0u) {
            if (early) { bucket = s.kind * 3u + lod; }
        } else {
            let visible = inside && (cull.occlusion == 0u || !hidden(c, r));
            if (visible && !early) { bucket = s.kind * 3u + lod; }
            seen[i] = u32(visible);
        }
        bucket_of[i] = bucket;
    }
    if (bucket < BUCKETS) { atomicAdd(&counts[bucket], 1u); }
    workgroupBarrier();
    if (li < BUCKETS) { offsets[li * cull.groups + wg.x] = atomicLoad(&counts[li]); }
}

var<workgroup> totals: array<u32, BUCKETS>;

@compute @workgroup_size(BUCKETS)
fn scan(@builtin(local_invocation_index) b: u32) {
    var sum = 0u;
    for (var g = 0u; g < cull.groups; g++) {
        let n = offsets[b * cull.groups + g];
        offsets[b * cull.groups + g] = sum;
        sum += n;
    }
    totals[b] = sum;
    workgroupBarrier();
    var base = cull.phase * cull.count;
    for (var k = 0u; k < b; k++) { base += totals[k]; }
    for (var g = 0u; g < cull.groups; g++) { offsets[b * cull.groups + g] += base; }
    let m = meshes[b];
    let at = (cull.phase * BUCKETS + b) * 5u;
    args[at] = m.index_count;
    args[at + 1u] = sum;
    args[at + 2u] = m.first_index;
    args[at + 3u] = bitcast<u32>(m.base_vertex);
    args[at + 4u] = base;
}

@compute @workgroup_size(256)
fn scatter(@builtin(global_invocation_id) id: vec3u, @builtin(local_invocation_index) li: u32, @builtin(workgroup_id) wg: vec3u) {
    var b = NONE;
    if (id.x < cull.count) { b = bucket_of[id.x]; }
    mine[li] = b;
    workgroupBarrier();
    if (b >= BUCKETS) { return; }
    var rank = 0u;
    for (var k = 0u; k < li; k++) { rank += u32(mine[k] == b); }
    list[offsets[b * cull.groups + wg.x] + rank] = id.x;
}

// ---- depth pyramid ----
@group(0) @binding(9) var scene_depth: texture_depth_multisampled_2d;
@group(0) @binding(10) var finer: texture_2d<f32>;
@group(0) @binding(11) var coarser: texture_storage_2d<r32float, write>;

@compute @workgroup_size(8, 8)
fn hiz_first(@builtin(global_invocation_id) id: vec3u) {
    let size = textureDimensions(coarser);
    if (any(id.xy >= size)) { return; }
    let full = textureDimensions(scene_depth);
    let lo = id.xy * full / size;
    let hi = min(((id.xy + 1u) * full + size - 1u) / size, full);
    var d = 0.0;
    for (var y = lo.y; y < hi.y; y++) {
        for (var x = lo.x; x < hi.x; x++) {
            for (var s = 0; s < 4; s++) { d = max(d, textureLoad(scene_depth, vec2u(x, y), s)); }
        }
    }
    textureStore(coarser, id.xy, vec4f(d, 0.0, 0.0, 0.0));
}
@compute @workgroup_size(8, 8)
fn hiz_next(@builtin(global_invocation_id) id: vec3u) {
    let size = textureDimensions(coarser);
    if (any(id.xy >= size)) { return; }
    let top = textureDimensions(finer) - 1u;
    let p = id.xy * 2u;
    let d = max(max(textureLoad(finer, min(p, top), 0).x, textureLoad(finer, min(p + vec2u(1u, 0u), top), 0).x),
                max(textureLoad(finer, min(p + vec2u(0u, 1u), top), 0).x, textureLoad(finer, min(p + 1u, top), 0).x));
    textureStore(coarser, id.xy, vec4f(d, 0.0, 0.0, 0.0));
}
