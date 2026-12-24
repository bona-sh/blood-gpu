/* Immediates set inside a render bundle must not leak into direct draws recorded after wgpuRenderPassEncoderExecuteBundles. */
#include "../common/bt.h"

static const char *WGSL =
    "var<immediate> col: vec4f;\n"
    "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"
    "  let p = array<vec2f, 3>(vec2f(-1,-1), vec2f(3,-1), vec2f(-1,3))[i];\n"
    "  return vec4f(p, 0.0, 1.0);\n"
    "}\n"
    "@fragment fn fs() -> @location(0) vec4f { return col; }\n";

static void on_dev(WGPURequestDeviceStatus s, WGPUDevice d, WGPUStringView m, void *u1, void *u2) {
    (void)s; (void)m; (void)u2;
    *(WGPUDevice *)u1 = d;
}

int main(void) {
    Bt bt = bt_open();
    WGPUFeatureName feat = (WGPUFeatureName)WGPUNativeFeature_Immediates;
    WGPULimits lim = WGPU_LIMITS_INIT;
    wgpuAdapterGetLimits(bt.adapter, &lim);
    lim.maxImmediateSize = 16;
    WGPUDevice dev = NULL;
    wgpuAdapterRequestDevice(bt.adapter, &(WGPUDeviceDescriptor){
        .requiredFeatureCount = 1, .requiredFeatures = &feat, .requiredLimits = &lim},
        (WGPURequestDeviceCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_dev, .userdata1 = &dev});
    while (!dev) wgpuInstanceProcessEvents(bt.instance);
    wgpuQueueRelease(bt.queue);
    wgpuDeviceRelease(bt.device);
    bt.device = dev;
    bt.queue = wgpuDeviceGetQueue(dev);

    WGPUShaderModule m = bt_shader(&bt, "m", WGSL);
    WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(dev, &(WGPUPipelineLayoutDescriptor){.immediateSize = 16});
    WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState fs = {.module = m, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &ct};
    WGPURenderPipeline pipe = wgpuDeviceCreateRenderPipeline(dev, &(WGPURenderPipelineDescriptor){
        .layout = pl, .vertex = {.module = m, .entryPoint = bt_sv("vs")},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .multisample = {.count = 1, .mask = ~0u}, .fragment = &fs});

    float red[4] = {1, 0, 0, 1}, green[4] = {0, 1, 0, 1};
    WGPUTextureFormat fmt = WGPUTextureFormat_RGBA8Unorm;
    WGPURenderBundleEncoder be = wgpuDeviceCreateRenderBundleEncoder(dev, &(WGPURenderBundleEncoderDescriptor){
        .colorFormatCount = 1, .colorFormats = &fmt, .sampleCount = 1});
    wgpuRenderBundleEncoderSetPipeline(be, pipe);
    wgpuRenderBundleEncoderSetImmediates(be, 0, red, sizeof red);
    wgpuRenderBundleEncoderDraw(be, 3, 1, 0, 0);
    WGPURenderBundle bundle = wgpuRenderBundleEncoderFinish(be, NULL);
    wgpuRenderBundleEncoderRelease(be);

    WGPUTexture rt = bt_texture(&bt, "rt", 4, 4, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm,
                                WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView rtv = wgpuTextureCreateView(rt, NULL);
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(dev, NULL);
    WGPURenderPassColorAttachment ca = {.view = rtv, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
        .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0, 0, 1, 1}};
    WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
        .colorAttachmentCount = 1, .colorAttachments = &ca});

    wgpuRenderPassEncoderSetPipeline(rp, pipe);
    wgpuRenderPassEncoderSetImmediates(rp, 0, green, sizeof green);
    wgpuRenderPassEncoderSetScissorRect(rp, 0, 0, 2, 4);
    wgpuRenderPassEncoderExecuteBundles(rp, 1, &bundle);

    wgpuRenderPassEncoderSetScissorRect(rp, 2, 0, 2, 4);
    wgpuRenderPassEncoderSetPipeline(rp, pipe);
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(rp);
    wgpuRenderPassEncoderRelease(rp);
    bt_submit(&bt, enc);

    uint8_t *px = bt_read_texture(&bt, rt, 4, 4, 4);
    printf("left:  %u %u %u %u\n", px[0], px[1], px[2], px[3]);
    printf("right: %u %u %u %u\n", px[8], px[9], px[10], px[11]);
    free(px);

    wgpuTextureViewRelease(rtv);
    wgpuTextureRelease(rt);
    wgpuRenderBundleRelease(bundle);
    wgpuRenderPipelineRelease(pipe);
    wgpuPipelineLayoutRelease(pl);
    wgpuShaderModuleRelease(m);
    wgpuQueueRelease(bt.queue);
    wgpuDeviceRelease(bt.device);
    wgpuAdapterRelease(bt.adapter);
    wgpuInstanceRelease(bt.instance);
    return bt_errors();
}
