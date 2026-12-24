#include "b_util.h"

WGPUBindGroup b_group(Bt *bt, WGPUBindGroupLayout l, const WGPUBindGroupEntry *e, size_t n) {
    return wgpuDeviceCreateBindGroup(bt->device, &(WGPUBindGroupDescriptor){.layout = l, .entryCount = n, .entries = e});
}
WGPUBindGroup b_cgroup(Bt *bt, WGPUComputePipeline p, uint32_t g, const WGPUBindGroupEntry *e, size_t n) {
    WGPUBindGroupLayout l = wgpuComputePipelineGetBindGroupLayout(p, g);
    WGPUBindGroup b = b_group(bt, l, e, n);
    wgpuBindGroupLayoutRelease(l);
    return b;
}
WGPUBindGroup b_rgroup(Bt *bt, WGPURenderPipeline p, uint32_t g, const WGPUBindGroupEntry *e, size_t n) {
    WGPUBindGroupLayout l = wgpuRenderPipelineGetBindGroupLayout(p, g);
    WGPUBindGroup b = b_group(bt, l, e, n);
    wgpuBindGroupLayoutRelease(l);
    return b;
}

WGPUBindGroupLayout b_dynamic_uniform_layout(Bt *bt, WGPUShaderStage stages, uint64_t size) {
    WGPUBindGroupLayoutEntry e = {.binding = 0, .visibility = stages,
                                  .buffer = {.type = WGPUBufferBindingType_Uniform, .hasDynamicOffset = true, .minBindingSize = size}};
    return wgpuDeviceCreateBindGroupLayout(bt->device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 1, .entries = &e});
}
WGPUPipelineLayout b_pipeline_layout(Bt *bt, const WGPUBindGroupLayout *l, size_t n) {
    return wgpuDeviceCreatePipelineLayout(bt->device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = n, .bindGroupLayouts = l});
}

static double g_slowest;
static void report_slowest(void) { fprintf(stderr, "slowest submission: %.1f ms\n", g_slowest); }

double b_submit(Bt *bt, WGPUCommandEncoder enc) {
    static WGPUSubmissionIndex ring[3];
    static uint64_t count;
    static int timing = -1;
    if (timing < 0) {
        const char *v = getenv("BT_TIMING");
        timing = v && *v == '1';
        if (timing) atexit(report_slowest);
    }
    double t0 = bt_now_ms();
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, NULL);
    double t = bt_now_ms(), cpu = t - t0;
    if (count >= B_COUNT(ring)) wgpuDevicePoll(bt->device, true, &ring[count % B_COUNT(ring)]);
    t0 = bt_now_ms();
    ring[count++ % B_COUNT(ring)] = wgpuQueueSubmitForIndex(bt->queue, 1, &cb);
    wgpuCommandBufferRelease(cb);
    wgpuCommandEncoderRelease(enc);
    cpu += bt_now_ms() - t0;
    if (timing) {
        bt_wait(bt);
        t = bt_now_ms() - t;
        if (t > g_slowest) g_slowest = t;
    }
    return cpu;
}

WGPUTexture b_texture3d(Bt *bt, const char *label, uint32_t w, uint32_t h, uint32_t d, WGPUTextureFormat f, WGPUTextureUsage usage) {
    return wgpuDeviceCreateTexture(bt->device, &(WGPUTextureDescriptor){.label = bt_sv(label), .usage = usage, .dimension = WGPUTextureDimension_3D,
        .size = {w, h, d}, .format = f, .mipLevelCount = 1, .sampleCount = 1});
}
WGPUTextureView b_view(WGPUTexture t, WGPUTextureViewDimension dim, uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers) {
    return wgpuTextureCreateView(t, &(WGPUTextureViewDescriptor){.format = wgpuTextureGetFormat(t), .dimension = dim, .baseMipLevel = mip,
        .mipLevelCount = mips ? mips : WGPU_MIP_LEVEL_COUNT_UNDEFINED, .baseArrayLayer = layer,
        .arrayLayerCount = layers ? layers : WGPU_ARRAY_LAYER_COUNT_UNDEFINED, .aspect = WGPUTextureAspect_All});
}
WGPUSampler b_sampler(Bt *bt, WGPUAddressMode address, WGPUFilterMode filter, uint16_t anisotropy) {
    return wgpuDeviceCreateSampler(bt->device, &(WGPUSamplerDescriptor){.addressModeU = address, .addressModeV = address, .addressModeW = address,
        .magFilter = filter, .minFilter = filter, .mipmapFilter = filter == WGPUFilterMode_Linear ? WGPUMipmapFilterMode_Linear : WGPUMipmapFilterMode_Nearest,
        .lodMaxClamp = 32, .maxAnisotropy = anisotropy ? anisotropy : 1});
}

WGPUComputePipeline b_compute_const(Bt *bt, const char *label, WGPUShaderModule m, const char *entry, WGPUPipelineLayout l,
                                    const WGPUConstantEntry *constants, size_t n) {
    return wgpuDeviceCreateComputePipeline(bt->device, &(WGPUComputePipelineDescriptor){.label = bt_sv(label), .layout = l,
        .compute = {.module = m, .entryPoint = bt_sv(entry), .constantCount = n, .constants = constants}});
}

WGPURenderPipeline b_fullscreen(Bt *bt, const char *label, WGPUShaderModule m, const char *vs, const char *fs, WGPUTextureFormat f) {
    WGPUColorTargetState ct = {.format = f, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState fr = {.module = m, .entryPoint = bt_sv(fs), .targetCount = 1, .targets = &ct};
    return wgpuDeviceCreateRenderPipeline(bt->device, &(WGPURenderPipelineDescriptor){.label = bt_sv(label), .vertex = {.module = m, .entryPoint = bt_sv(vs)},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .multisample = {.count = 1, .mask = ~0u}, .fragment = &fr});
}

WGPURenderPassEncoder b_begin_color(WGPUCommandEncoder e, WGPUTextureView v, WGPULoadOp load) {
    WGPURenderPassColorAttachment ca = {.view = v, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = load, .storeOp = WGPUStoreOp_Store, .clearValue = {0, 0, 0, 1}};
    return wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &ca});
}

void b_dispatch(WGPUCommandEncoder e, WGPUComputePipeline p, const WGPUBindGroup *g, uint32_t n, uint32_t x, uint32_t y, uint32_t z) {
    WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
    wgpuComputePassEncoderSetPipeline(c, p);
    for (uint32_t i = 0; i < n; i++) wgpuComputePassEncoderSetBindGroup(c, i, g[i], 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(c, x, y, z);
    wgpuComputePassEncoderEnd(c);
    wgpuComputePassEncoderRelease(c);
}
