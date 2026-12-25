/* Conflicting uses of one resource in a pass are found even when another pass or a bundle used it in between. */
#include "../common/bt.h"

static Bt bt;

static WGPURenderPassEncoder render(WGPUCommandEncoder e, WGPUTexture t) {
    WGPUTextureView v = wgpuTextureCreateView(t, NULL);
    WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &(WGPURenderPassColorAttachment){
        .view = v, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store}});
    wgpuTextureViewRelease(v);
    return p;
}
static WGPURenderBundle bundle_with(WGPUBindGroup g) {
    WGPURenderBundleEncoder b = wgpuDeviceCreateRenderBundleEncoder(bt.device, &(WGPURenderBundleEncoderDescriptor){.colorFormatCount = 1, .colorFormats = (WGPUTextureFormat[]){WGPUTextureFormat_R32Float}, .sampleCount = 1});
    wgpuRenderBundleEncoderSetBindGroup(b, 0, g, 0, NULL);
    WGPURenderBundle made = wgpuRenderBundleEncoderFinish(b, NULL);
    wgpuRenderBundleEncoderRelease(b);
    return made;
}
static void finish(const char *what, WGPUCommandEncoder e) {
    int before = bt_errors();
    WGPUCommandBuffer c = wgpuCommandEncoderFinish(e, NULL);
    printf("%s: %s\n", what, bt_errors() > before ? "refused" : "accepted");
    if (c) wgpuCommandBufferRelease(c);
    wgpuCommandEncoderRelease(e);
}

int main(void) {
    bt = bt_open();
    WGPUTexture target = bt_texture(&bt, "target", 4, 4, 1, 1, 1, WGPUTextureFormat_R32Float, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding);
    WGPUTexture other = bt_texture(&bt, "other", 4, 4, 1, 1, 1, WGPUTextureFormat_R32Float, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding);
    WGPUBindGroupLayout tl = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 1, .entries = &(WGPUBindGroupLayoutEntry){
        .visibility = WGPUShaderStage_Fragment, .texture = {.sampleType = WGPUTextureSampleType_UnfilterableFloat, .viewDimension = WGPUTextureViewDimension_2D}}});
    WGPUTextureView read_view = wgpuTextureCreateView(target, NULL);
    WGPUBindGroup reads = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = tl, .entryCount = 1, .entries = &(WGPUBindGroupEntry){.textureView = read_view}});
    WGPUBindGroupLayout sl = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 1, .entries = &(WGPUBindGroupLayoutEntry){
        .visibility = WGPUShaderStage_Fragment, .buffer = {.type = WGPUBufferBindingType_Storage}}});

    for (int into = 0; into < 2; into++) {
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPURenderPassEncoder p = render(e, into ? target : other);
        WGPURenderBundle b = bundle_with(reads);
        wgpuRenderPassEncoderExecuteBundles(p, 1, &b);
        wgpuRenderBundleRelease(b);
        wgpuRenderPassEncoderEnd(p);
        wgpuRenderPassEncoderRelease(p);
        finish(into ? "bundle made in the pass reads its target" : "bundle made in the pass reads another texture", e);
    }

    /* Many buffers in two passes recorded in turns: vertex data in both, one of them also storage in the second. */
    enum { N = 100 };
    WGPUBuffer b[N];
    for (int i = 0; i < N; i++) b[i] = bt_buffer(&bt, "buffer", 256, WGPUBufferUsage_Vertex | WGPUBufferUsage_Storage, NULL);
    WGPUCommandEncoder e[2];
    WGPURenderPassEncoder p[2];
    for (int k = 0; k < 2; k++) { e[k] = wgpuDeviceCreateCommandEncoder(bt.device, NULL); p[k] = render(e[k], k ? other : target); }
    for (int i = 0; i < N; i++) wgpuRenderPassEncoderSetVertexBuffer(p[1], 0, b[i], 0, 256);
    for (int i = 0; i < N; i++) wgpuRenderPassEncoderSetVertexBuffer(p[0], 0, b[i], 0, 256);
    WGPUBindGroup writes = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = sl, .entryCount = 1, .entries = &(WGPUBindGroupEntry){.buffer = b[42], .size = 256}});
    wgpuRenderPassEncoderSetBindGroup(p[1], 0, writes, 0, NULL);
    for (int k = 0; k < 2; k++) { wgpuRenderPassEncoderEnd(p[k]); wgpuRenderPassEncoderRelease(p[k]); }
    finish("first pass, vertex buffers only", e[0]);
    finish("second pass, one of them also written", e[1]);
    return 0;
}
