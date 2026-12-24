// override: A=4
// override: B=3
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
override A: u32 = 2u;
override B: u32 = 2u;
var<workgroup> wg: array<atomic<u32>, A * B + 2u>;

@compute @workgroup_size(14)
fn main(@builtin(local_invocation_index) lid: u32) {
    atomicAdd(&wg[lid], lid * 2u + 1u);
    workgroupBarrier();
    output[lid] = atomicLoad(&wg[lid]);
}
