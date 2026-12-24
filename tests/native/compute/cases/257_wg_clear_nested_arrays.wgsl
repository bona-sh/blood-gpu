// dispatch: 2 1 1
@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;
var<workgroup> a2: array<array<u32, 4>, 4>;
var<workgroup> a3: array<array<array<u32, 2>, 3>, 2>;

@compute @workgroup_size(16)
fn main(@builtin(workgroup_id) wid: vec3<u32>, @builtin(local_invocation_index) lid: u32) {
    let s = a2[lid / 4u][lid % 4u] + a3[lid & 1u][(lid / 2u) % 3u][(lid / 6u) & 1u];
    output[wid.x * 16u + lid] = s + 1u;
    workgroupBarrier();
    a2[lid / 4u][lid % 4u] = 0x1234u + lid;
    a3[lid & 1u][(lid / 2u) % 3u][(lid / 6u) & 1u] = 0x5678u;
}
