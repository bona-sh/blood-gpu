/* Workgroup memory starts at zero in every workgroup, whatever ran before. One shader fills it with garbage, the next
 * counts what it finds there. The reference never clears it: an M1 finds garbage in every workgroup, an M4 happens not to. */
#include "../common/bt.h"
static const char *SRC =
"@group(0) @binding(0) var<storage, read_write> o: array<atomic<u32>, 8>;\n"
"var<workgroup> dirt: array<atomic<u32>, 1024>;\n"
"@compute @workgroup_size(256) fn dirty(@builtin(local_invocation_index) i: u32) { for (var k = i; k < 1024u; k += 256u) { atomicStore(&dirt[k], 0xdeadbeefu); } workgroupBarrier(); atomicAdd(&o[7], atomicLoad(&dirt[1023u - i]) & 1u); }\n"
"var<workgroup> a: atomic<u32>;\nvar<workgroup> arr: array<atomic<u32>, 32>;\nstruct Box { lo: vec3f, hi: vec3f, empty: u32 }\nvar<workgroup> box: Box;\nvar<workgroup> plain: array<u32, 64>;\n"
"@compute @workgroup_size(16, 16) fn check(@builtin(local_invocation_index) i: u32) {\n"
"  if (atomicLoad(&a) != 0u) { atomicAdd(&o[0], 1u); }\n"
"  if (atomicLoad(&arr[i % 32u]) != 0u) { atomicAdd(&o[1], 1u); }\n"
"  if (box.empty != 0u || any(box.lo != vec3f())) { atomicAdd(&o[2], 1u); }\n"
"  if (plain[i % 64u] != 0u) { atomicAdd(&o[3], 1u); }\n"
"  workgroupBarrier();\n  if (i == 5u) { atomicAdd(&a, 1u); }\n  atomicOr(&arr[i / 32u], 1u << (i % 32u));\n workgroupBarrier();\n"
"  if (atomicLoad(&a) != 1u) { atomicAdd(&o[4], 1u); }\n  if (i < 8u && atomicLoad(&arr[i]) != 0xffffffffu) { atomicAdd(&o[5], 1u); } if (i >= 8u && i < 32u && atomicLoad(&arr[i]) != 0u) { atomicAdd(&o[6], 1u); }\n}\n";
int main(void) {
    Bt bt = bt_open();
    WGPUShaderModule m = bt_shader(&bt, "zero", SRC);
    WGPUBuffer b = bt_buffer(&bt, "out", 32, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, NULL);
    const char *names[2] = {"dirty", "check"};
    WGPUBindGroupLayoutEntry le = {.binding = 0, .visibility = WGPUShaderStage_Compute, .buffer.type = WGPUBufferBindingType_Storage};
    WGPUBindGroupLayout l = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 1, .entries = &le});
    WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = 1, .bindGroupLayouts = &l});
    WGPUBindGroupEntry ge = {.binding = 0, .buffer = b, .size = 32};
    WGPUBindGroup g = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = l, .entryCount = 1, .entries = &ge});
    for (int r = 0; r < 4; r++) for (int k = 0; k < 2; k++) {
        WGPUComputePipeline p = bt_compute(&bt, names[k], m, names[k], pl);
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
        wgpuComputePassEncoderSetPipeline(c, p); wgpuComputePassEncoderSetBindGroup(c, 0, g, 0, NULL);
        wgpuComputePassEncoderDispatchWorkgroups(c, 64, 16, 1); wgpuComputePassEncoderEnd(c);
        wgpuComputePassEncoderRelease(c); wgpuComputePipelineRelease(p);
        bt_submit(&bt, e);
    }
    uint32_t *v = bt_read_buffer(&bt, b, 0, 32);
    printf("not zero at start: atomic %u, atomic array %u, struct %u, array %u\n", v[0], v[1], v[2], v[3]);
    printf("wrong after use: atomic %u, atomic array %u, rest of it %u\n", v[4], v[5], v[6]);
    printf("%d errors\n", bt_errors());
    return bt_errors() != 0;
}
