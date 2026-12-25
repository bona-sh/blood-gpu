/* Ending a pass that never began or was ended, copying a texture of another device and filtering integers are errors. */
#include "../common/bt.h"

static int said(const char *what, int before) {
    printf("%s: %d\n", what, bt_errors() - before);
    return bt_errors();
}

static void finish(WGPUCommandEncoder e) {
    WGPUCommandBuffer b = wgpuCommandEncoderFinish(e, NULL);
    if (b) wgpuCommandBufferRelease(b);
}

int main(void) {
    Bt bt = bt_open(), two = bt_open();
    int n = bt_errors();
    WGPUTexture t = bt_texture(&bt, "t", 4, 4, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst);
    WGPUTexture foreign = bt_texture(&two, "foreign", 4, 4, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst);
    WGPURenderPassColorAttachment color = {.view = wgpuTextureCreateView(t, NULL), .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store};
    WGPURenderPassDescriptor good = {.colorAttachmentCount = 1, .colorAttachments = &color}, bad = {0};

    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    finish(e);
    n = said("empty encoder finished", n);
    WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
    n = said("compute pass on a finished encoder", n);
    wgpuComputePassEncoderEnd(c);
    n = said("its end", n);
    WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(e, &good);
    n = said("render pass on a finished encoder", n);
    wgpuRenderPassEncoderEnd(p);
    n = said("its end", n);

    wgpuComputePassEncoderRelease(c); wgpuRenderPassEncoderRelease(p); wgpuCommandEncoderRelease(e);
    e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    p = wgpuCommandEncoderBeginRenderPass(e, &bad);
    n = said("render pass without attachments", n);
    wgpuRenderPassEncoderEnd(p);
    n = said("its end", n);
    wgpuRenderPassEncoderEnd(p);
    n = said("its second end", n);
    finish(e);
    n = said("finishing its encoder", n);
    finish(e);
    n = said("finishing it again", n);

    wgpuRenderPassEncoderRelease(p); wgpuCommandEncoderRelease(e);
    e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    p = wgpuCommandEncoderBeginRenderPass(e, &good);
    c = wgpuCommandEncoderBeginComputePass(e, NULL);
    n = said("compute pass inside a render pass", n);
    wgpuComputePassEncoderEnd(c);
    n = said("its end", n);
    wgpuRenderPassEncoderEnd(p);
    n = said("the end of the outer pass", n);
    finish(e);
    n = said("finishing their encoder", n);
    wgpuComputePassEncoderRelease(c); wgpuRenderPassEncoderRelease(p); wgpuCommandEncoderRelease(e);

    for (int into = 0; into < 2; into++) {
        e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPUTexelCopyTextureInfo a = {.texture = into ? t : foreign, .aspect = WGPUTextureAspect_All}, b = {.texture = into ? foreign : t, .aspect = WGPUTextureAspect_All};
        wgpuCommandEncoderCopyTextureToTexture(e, &a, &b, &(WGPUExtent3D){4, 4, 1});
        finish(e);
        n = said(into ? "copy to a texture of another device" : "copy from a texture of another device", n);
        wgpuCommandEncoderRelease(e);
    }

    WGPUShaderModule m = bt_shader(&bt, "gather",
        "@group(0) @binding(0) var t: texture_2d<u32>;\n@group(0) @binding(1) var s: sampler;\n@group(0) @binding(2) var<storage, read_write> o: vec4u;\n"
        "@compute @workgroup_size(1) fn cs() { o = textureGather(0, t, s, vec2f(0.5)); }\n");
    for (int filtering = 0; filtering < 2; filtering++) {
        WGPUBindGroupLayoutEntry l[3] = {
            {.binding = 0, .visibility = WGPUShaderStage_Compute, .texture = {.sampleType = WGPUTextureSampleType_Uint, .viewDimension = WGPUTextureViewDimension_2D}},
            {.binding = 1, .visibility = WGPUShaderStage_Compute, .sampler = {.type = filtering ? WGPUSamplerBindingType_Filtering : WGPUSamplerBindingType_NonFiltering}},
            {.binding = 2, .visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_Storage}}};
        WGPUBindGroupLayout g = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 3, .entries = l});
        WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = 1, .bindGroupLayouts = &g});
        WGPUComputePipeline gather = bt_compute(&bt, "gather", m, "cs", pl);
        n = said(filtering ? "integers with a filtering sampler" : "integers with a non-filtering sampler", n);
        wgpuComputePipelineRelease(gather); wgpuPipelineLayoutRelease(pl); wgpuBindGroupLayoutRelease(g);
    }
    WGPUComputePipeline gather = bt_compute(&bt, "gather", m, "cs", NULL);
    said("integers with an automatic layout", n);
    wgpuComputePipelineRelease(gather);
    return 0;
}
