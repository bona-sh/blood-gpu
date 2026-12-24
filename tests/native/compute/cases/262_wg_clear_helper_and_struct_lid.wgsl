@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<workgroup> hidden: array<atomic<u32>, 4>;
struct CIn {
    @builtin(local_invocation_id) lid: vec3<u32>,
}
fn touch(i: u32) -> u32 {
    return atomicAdd(&hidden[i], i + 1u);
}

@compute @workgroup_size(4)
fn main(cin: CIn) {
    let old = touch(cin.lid.x);
    workgroupBarrier();
    output[cin.lid.x] = old + atomicLoad(&hidden[cin.lid.x]);
}
