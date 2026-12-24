// override: COUNT=12
// dispatch: 2
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

override COUNT: u32 = 4u;

var<workgroup> scratch: array<u32, COUNT>;

@compute @workgroup_size(4)
fn main(@builtin(local_invocation_index) i: u32, @builtin(workgroup_id) group: vec3<u32>) {
    for (var k = i; k < COUNT; k += 4u) { scratch[k] = k * k + group.x * 100u; }
    workgroupBarrier();
    for (var k = i; k < COUNT; k += 4u) {
        output[group.x * 64u + k] = scratch[COUNT - 1u - k] + 1u;
    }
}
