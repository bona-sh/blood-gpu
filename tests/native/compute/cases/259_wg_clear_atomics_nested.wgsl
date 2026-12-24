// dispatch: 2 1 1
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
struct MixA {
    a: atomic<u32>,
    b: array<atomic<i32>, 2>,
    c: u32,
}
var<workgroup> au: atomic<u32>;
var<workgroup> ai: atomic<i32>;
var<workgroup> arr_au: array<atomic<u32>, 4>;
var<workgroup> arr2_ai: array<array<atomic<i32>, 2>, 2>;
var<workgroup> s_a: MixA;

@compute @workgroup_size(4)
fn main(@builtin(workgroup_id) wid: vec3<u32>, @builtin(local_invocation_index) lid: u32) {
    atomicAdd(&au, 1u);
    atomicAdd(&ai, -2i);
    atomicAdd(&arr_au[lid], lid + 1u);
    atomicAdd(&arr2_ai[lid / 2u][lid % 2u], i32(lid) - 1i);
    atomicAdd(&s_a.a, 3u);
    atomicAdd(&s_a.b[lid % 2u], 5i);
    workgroupBarrier();
    if (lid == 0u) {
        let base = wid.x * 16u;
        output[base + 0u] = atomicLoad(&au);
        output[base + 1u] = bitcast<u32>(atomicLoad(&ai));
        output[base + 2u] = atomicLoad(&arr_au[0]) + atomicLoad(&arr_au[3]);
        output[base + 3u] = bitcast<u32>(atomicLoad(&arr2_ai[0][0]) + atomicLoad(&arr2_ai[1][1]));
        output[base + 4u] = atomicLoad(&s_a.a);
        output[base + 5u] = bitcast<u32>(atomicLoad(&s_a.b[0]) + atomicLoad(&s_a.b[1]));
        output[base + 6u] = s_a.c;
    }
}
