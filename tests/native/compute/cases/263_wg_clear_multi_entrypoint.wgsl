@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
override UNUSED_N: u32 = 16u;
var<workgroup> wg_other: array<atomic<u32>, UNUSED_N>;
var<workgroup> wg_main: array<u32, 4>;

@compute @workgroup_size(4)
fn other(@builtin(local_invocation_index) lid: u32) {
    atomicAdd(&wg_other[lid], 1u);
    workgroupBarrier();
    output[lid] = atomicLoad(&wg_other[lid]);
}

@compute @workgroup_size(4)
fn main(@builtin(local_invocation_index) lid: u32) {
    let v = wg_main[lid];
    workgroupBarrier();
    wg_main[lid] = input[64u + lid] + 5u;
    workgroupBarrier();
    output[lid] = v + wg_main[(lid + 1u) % 4u];
}
