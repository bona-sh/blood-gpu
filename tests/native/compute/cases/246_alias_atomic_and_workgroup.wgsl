@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
alias AtomU = atomic<u32>;
alias WgArr = array<AtomU, 4>;
var<workgroup> wg: WgArr;

@compute @workgroup_size(4)
fn main(@builtin(local_invocation_index) lid: u32) {
    atomicAdd(&wg[lid], input[64u + lid] + 10u);
    workgroupBarrier();
    if (lid == 0u) {
        for (var i = 0u; i < 4u; i++) {
            output[i] = atomicLoad(&wg[i]);
        }
    }
}
