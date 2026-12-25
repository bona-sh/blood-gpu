// dispatch: 2 1 1
// override: N=8
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
override N: u32 = 4u;
var<workgroup> wg_u: array<u32, N>;
var<workgroup> wg_a: array<atomic<u32>, N>;
var<workgroup> wg_2d: array<array<u32, 2>, N>;

@compute @workgroup_size(8)
fn main(@builtin(workgroup_id) wid: vec3<u32>, @builtin(local_invocation_index) lid: u32) {
    let before = wg_u[lid] + wg_2d[lid][0] + wg_2d[lid][1];
    atomicAdd(&wg_a[lid], lid + 10u);
    workgroupBarrier();
    output[wid.x * 16u + lid] = before + atomicLoad(&wg_a[lid]);
    wg_u[lid] = 0x999u;
    wg_2d[lid][1] = 0x888u;
}
