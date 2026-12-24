/* Stale b->applied[0] when switching pipeline layouts L1 ([bgl]) -> L2 ([empty, bgl]) with
 * SetBindGroup(0, NULL) -> L1 ([bgl]) inside one compute pass.
 * L2's group 1 overwrites Metal buffer slots 0..1; switching back to L1 sees applied[0] == bgA,
 * takes dyn_only=true, skips rebinding bgA, and silently overwrites dstB instead of dstA. */
#include "../common/bt.h"

static const char *WGSL_A =
    "@group(0) @binding(0) var<storage, read> src: array<u32>;\n"
    "@group(0) @binding(1) var<storage, read_write> dst: array<u32>;\n"
    "@compute @workgroup_size(1) fn main() { dst[0] = src[0] + 100u; }\n";

static const char *WGSL_B =
    "@group(1) @binding(0) var<storage, read> src: array<u32>;\n"
    "@group(1) @binding(1) var<storage, read_write> dst: array<u32>;\n"
    "@compute @workgroup_size(1) fn main() { dst[0] = src[0] + 200u; }\n";

int main(void) {
    Bt bt = bt_open();
    WGPUShaderModule mA = bt_shader(&bt, "mA", WGSL_A);
    WGPUShaderModule mB = bt_shader(&bt, "mB", WGSL_B);

    WGPUBindGroupLayoutEntry ents[2] = {
        {.binding = 0, .visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_ReadOnlyStorage}},
        {.binding = 1, .visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_Storage}},
    };
    WGPUBindGroupLayout bgl = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){
        .entryCount = 2, .entries = ents});
    WGPUBindGroupLayout bgl_empty = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){
        .entryCount = 0});

    WGPUBindGroupLayout l1g[1] = {bgl};
    WGPUBindGroupLayout l2g[2] = {bgl_empty, bgl};
    WGPUPipelineLayout L1 = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){
        .bindGroupLayoutCount = 1, .bindGroupLayouts = l1g});
    WGPUPipelineLayout L2 = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){
        .bindGroupLayoutCount = 2, .bindGroupLayouts = l2g});

    WGPUComputePipeline pA = bt_compute(&bt, "pA", mA, "main", L1);
    WGPUComputePipeline pB = bt_compute(&bt, "pB", mB, "main", L2);

    uint32_t vA = 11, vB = 22, zero = 0;
    WGPUBuffer srcA = bt_buffer(&bt, "sA", 16, WGPUBufferUsage_Storage, &vA);
    WGPUBuffer dstA = bt_buffer(&bt, "dA", 16, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, &zero);
    WGPUBuffer srcB = bt_buffer(&bt, "sB", 16, WGPUBufferUsage_Storage, &vB);
    WGPUBuffer dstB = bt_buffer(&bt, "dB", 16, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, &zero);

    WGPUBindGroupEntry gAe[2] = {{.binding = 0, .buffer = srcA, .size = 16}, {.binding = 1, .buffer = dstA, .size = 16}};
    WGPUBindGroupEntry gBe[2] = {{.binding = 0, .buffer = srcB, .size = 16}, {.binding = 1, .buffer = dstB, .size = 16}};
    WGPUBindGroup bgA = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = bgl, .entryCount = 2, .entries = gAe});
    WGPUBindGroup bgB = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = bgl, .entryCount = 2, .entries = gBe});

    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    WGPUComputePassEncoder cp = wgpuCommandEncoderBeginComputePass(enc, NULL);
    wgpuComputePassEncoderSetPipeline(cp, pA);
    wgpuComputePassEncoderSetBindGroup(cp, 0, bgA, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(cp, 1, 1, 1);

    wgpuComputePassEncoderSetPipeline(cp, pB);
    wgpuComputePassEncoderSetBindGroup(cp, 0, NULL, 0, NULL);
    wgpuComputePassEncoderSetBindGroup(cp, 1, bgB, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(cp, 1, 1, 1);

    wgpuComputePassEncoderSetPipeline(cp, pA);
    wgpuComputePassEncoderSetBindGroup(cp, 0, bgA, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(cp, 1, 1, 1);
    wgpuComputePassEncoderEnd(cp);
    wgpuComputePassEncoderRelease(cp);
    bt_submit(&bt, enc);

    uint32_t *rA = bt_read_buffer(&bt, dstA, 0, 4);
    uint32_t *rB = bt_read_buffer(&bt, dstB, 0, 4);
    printf("layout_switch_null_bg0: dstA=%u dstB=%u\n", *rA, *rB);
    free(rA);
    free(rB);

    wgpuBindGroupRelease(bgB);
    wgpuBindGroupRelease(bgA);
    wgpuBufferRelease(dstB);
    wgpuBufferRelease(srcB);
    wgpuBufferRelease(dstA);
    wgpuBufferRelease(srcA);
    wgpuComputePipelineRelease(pB);
    wgpuComputePipelineRelease(pA);
    wgpuPipelineLayoutRelease(L2);
    wgpuPipelineLayoutRelease(L1);
    wgpuBindGroupLayoutRelease(bgl_empty);
    wgpuBindGroupLayoutRelease(bgl);
    wgpuShaderModuleRelease(mB);
    wgpuShaderModuleRelease(mA);
    wgpuQueueRelease(bt.queue);
    wgpuDeviceRelease(bt.device);
    wgpuAdapterRelease(bt.adapter);
    wgpuInstanceRelease(bt.instance);
    return 0;
}
