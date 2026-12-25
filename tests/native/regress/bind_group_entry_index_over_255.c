/* A bind group layout with more than 255 entries must not truncate entry indices to 8 bits when passing buffer sizes
 * for arrayLength() or checking late minimum binding sizes. */
#include "../common/bt.h"

int main(void) {
    Bt bt = bt_open();
    enum { N = 257 };
    WGPUBindGroupLayoutEntry le[N];
    memset(le, 0, sizeof le);
    for (uint32_t i = 0; i < 256; i++) {
        le[i].binding = i;
        le[i].visibility = WGPUShaderStage_None;
        le[i].buffer.type = WGPUBufferBindingType_Uniform;
    }
    le[256].binding = 256;
    le[256].visibility = WGPUShaderStage_Compute;
    le[256].buffer.type = WGPUBufferBindingType_Storage;

    WGPUBindGroupLayout bgl = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){
        .entryCount = N, .entries = le});
    WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){
        .bindGroupLayoutCount = 1, .bindGroupLayouts = &bgl});

    WGPUShaderModule sm = bt_shader(&bt, "s",
        "@group(0) @binding(256) var<storage, read_write> out: array<u32>;\n"
        "@compute @workgroup_size(1) fn cs() { out[0] = arrayLength(&out); }\n");
    WGPUComputePipeline pipe = bt_compute(&bt, "p", sm, "cs", pl);

    WGPUBuffer small_u = bt_buffer(&bt, "u", 16, WGPUBufferUsage_Uniform, NULL);
    WGPUBuffer big_s = bt_buffer(&bt, "s", 256, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, NULL);

    WGPUBindGroupEntry ge[N];
    memset(ge, 0, sizeof ge);
    for (uint32_t i = 0; i < 256; i++) {
        ge[i].binding = i;
        ge[i].buffer = small_u;
        ge[i].size = 16;
    }
    ge[256].binding = 256;
    ge[256].buffer = big_s;
    ge[256].size = 256;

    WGPUBindGroup bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = bgl, .entryCount = N, .entries = ge});

    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    WGPUComputePassEncoder cp = wgpuCommandEncoderBeginComputePass(enc, NULL);
    wgpuComputePassEncoderSetPipeline(cp, pipe);
    wgpuComputePassEncoderSetBindGroup(cp, 0, bg, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(cp, 1, 1, 1);
    wgpuComputePassEncoderEnd(cp);
    wgpuComputePassEncoderRelease(cp);
    bt_submit(&bt, enc);

    uint32_t *r = bt_read_buffer(&bt, big_s, 0, 16);
    printf("arrayLength: %u\n", r[0]);
    free(r);

    wgpuBindGroupRelease(bg);
    wgpuBufferRelease(big_s);
    wgpuBufferRelease(small_u);
    wgpuComputePipelineRelease(pipe);
    wgpuShaderModuleRelease(sm);
    wgpuPipelineLayoutRelease(pl);
    wgpuBindGroupLayoutRelease(bgl);
    wgpuQueueRelease(bt.queue);
    wgpuDeviceRelease(bt.device);
    wgpuAdapterRelease(bt.adapter);
    wgpuInstanceRelease(bt.instance);
    return bt_errors();
}
