// dispatch: 2 1 1
enable f16;
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<workgroup> wg_u: u32;
var<workgroup> wg_v: vec3<u32>;
var<workgroup> wg_m: mat3x3<f32>;
var<workgroup> wg_h: vec4<f16>;

@compute @workgroup_size(32)
fn main(@builtin(workgroup_id) wid: vec3<u32>, @builtin(local_invocation_index) lid: u32) {
    if (lid == 15u) {
        let base = wid.x * 8u;
        output[base + 0u] = wg_u;
        output[base + 1u] = wg_v.x + wg_v.y + wg_v.z;
        output[base + 2u] = bitcast<u32>(wg_m[0].x + wg_m[1].y + wg_m[2].z);
        output[base + 3u] = bitcast<u32>(wg_h.xy) + bitcast<u32>(wg_h.zw);
    }
    workgroupBarrier();
    if (lid == 0u) {
        wg_u = 0xdeadbeefu;
        wg_v = vec3<u32>(1u, 2u, 3u);
        wg_m[2].z = 99.0f;
        wg_h = vec4<f16>(1.0h);
    }
}
