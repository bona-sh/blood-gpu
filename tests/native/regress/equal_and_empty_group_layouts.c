/* An empty layout in a pipeline layout asks for nothing, whatever is bound there; and groups of an automatic layout
 * that are declared alike can be exchanged. */
#include "../common/bt.h"

int main(void) {
    Bt bt = bt_open();
    const uint32_t v[2] = {3, 40};
    WGPUBuffer a = bt_buffer(&bt, "a", 16, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst, NULL), b = bt_buffer(&bt, "b", 16, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst, NULL);
    wgpuQueueWriteBuffer(bt.queue, a, 0, &v[0], 4);
    wgpuQueueWriteBuffer(bt.queue, b, 0, &v[1], 4);
    WGPUBuffer out = bt_buffer(&bt, "out", 16, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, NULL);
    WGPUShaderModule m = bt_shader(&bt, "m",
        "@group(1) @binding(0) var<uniform> x: vec4u;\n@group(2) @binding(0) var<uniform> y: vec4u;\n@group(3) @binding(0) var<storage, read_write> o: array<u32>;\n"
        "@compute @workgroup_size(1) fn cs() { o[0] = x.x * 100 + y.x; }\n");

    for (int automatic = 0; automatic < 2; automatic++) {
        WGPUPipelineLayout layout = NULL;
        WGPUBindGroupLayoutEntry u = {.visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_Uniform}}, s = {.visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_Storage}};
        WGPUBindGroupLayout ul = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 1, .entries = &u});
        if (!automatic) {
            WGPUBindGroupLayout sl = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 1, .entries = &s});
            WGPUBindGroupLayout none = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){0});
            layout = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = 4, .bindGroupLayouts = (WGPUBindGroupLayout[]){none, ul, ul, sl}});
            wgpuBindGroupLayoutRelease(sl); wgpuBindGroupLayoutRelease(none);
        }
        WGPUComputePipeline p = bt_compute(&bt, "p", m, "cs", layout);
        WGPUBindGroup g[4];
        WGPUBindGroupLayout of[4] = {NULL};
        for (uint32_t i = 1; i < 4; i++) of[i] = wgpuComputePipelineGetBindGroupLayout(p, i);
        g[0] = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = ul, .entryCount = 1, .entries = &(WGPUBindGroupEntry){.buffer = a, .size = 16}});
        g[1] = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = of[2], .entryCount = 1, .entries = &(WGPUBindGroupEntry){.buffer = a, .size = 16}});
        g[2] = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = of[1], .entryCount = 1, .entries = &(WGPUBindGroupEntry){.buffer = b, .size = 16}});
        g[3] = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = of[3], .entryCount = 1, .entries = &(WGPUBindGroupEntry){.buffer = out, .size = 16}});
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
        wgpuComputePassEncoderSetPipeline(c, p);
        for (uint32_t i = 0; i < 4; i++) wgpuComputePassEncoderSetBindGroup(c, i, g[i], 0, NULL);
        wgpuComputePassEncoderDispatchWorkgroups(c, 1, 1, 1);
        wgpuComputePassEncoderEnd(c);
        wgpuComputePassEncoderRelease(c);
        bt_submit(&bt, e);
        uint32_t *r = bt_read_buffer(&bt, out, 0, 16);
        printf("%s layout: %u, %d errors\n", automatic ? "automatic" : "explicit", r[0], bt_errors());
        free(r);
        for (int i = 0; i < 4; i++) { wgpuBindGroupRelease(g[i]); if (of[i]) wgpuBindGroupLayoutRelease(of[i]); }
        wgpuComputePipelineRelease(p); wgpuBindGroupLayoutRelease(ul);
        if (layout) wgpuPipelineLayoutRelease(layout);
    }
    return bt_errors();
}
