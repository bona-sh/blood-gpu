/* Switching from a pipeline with vertex pulling (sizes in buffer slot 0) to one with vertex immediates (also slot 0)
 * and back must re-upload the vertex buffer sizes instead of reusing stale slot-cache state. */
#include "../common/bt.h"

static const char *WGSL_VB =
    "@vertex fn vs(@location(0) pos: vec2f) -> @builtin(position) vec4f { return vec4f(pos, 0.0, 1.0); }\n"
    "@fragment fn fs() -> @location(0) vec4f { return vec4f(0.0, 1.0, 0.0, 1.0); }\n";

static const char *WGSL_IMM =
    "var<immediate> k: vec4f;\n"
    "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"
    "  let p = array<vec2f, 3>(vec2f(-1,-1), vec2f(3,-1), vec2f(-1,3))[i];\n"
    "  return vec4f(p, 0.0, 1.0) + k * 0.0;\n"
    "}\n"
    "@fragment fn fs() -> @location(0) vec4f { return vec4f(1.0, 0.0, 0.0, 1.0); }\n";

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

    WGPUShaderModule mA = bt_shader(&bt, "mA", WGSL_VB);
    WGPUShaderModule mB = bt_shader(&bt, "mB", WGSL_IMM);
    WGPUVertexAttribute attr = {.format = WGPUVertexFormat_Float32x2, .offset = 0, .shaderLocation = 0};
    WGPUVertexBufferLayout vbl = {.arrayStride = 8, .stepMode = WGPUVertexStepMode_Vertex, .attributeCount = 1, .attributes = &attr};
    WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState fsA = {.module = mA, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &ct};
    WGPUFragmentState fsB = {.module = mB, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &ct};

    WGPUPipelineLayout lA = wgpuDeviceCreatePipelineLayout(dev, &(WGPUPipelineLayoutDescriptor){0});
    WGPUPipelineLayout lB = wgpuDeviceCreatePipelineLayout(dev, &(WGPUPipelineLayoutDescriptor){.immediateSize = 16});
    WGPURenderPipeline pA = wgpuDeviceCreateRenderPipeline(dev, &(WGPURenderPipelineDescriptor){
        .layout = lA, .vertex = {.module = mA, .entryPoint = bt_sv("vs"), .bufferCount = 1, .buffers = &vbl},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .multisample = {.count = 1, .mask = ~0u}, .fragment = &fsA});
    WGPURenderPipeline pB = wgpuDeviceCreateRenderPipeline(dev, &(WGPURenderPipelineDescriptor){
        .layout = lB, .vertex = {.module = mB, .entryPoint = bt_sv("vs")},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .multisample = {.count = 1, .mask = ~0u}, .fragment = &fsB});

    float verts[6] = {-1, -1, 3, -1, -1, 3};
    WGPUBuffer vb = bt_buffer(&bt, "vb", sizeof verts, WGPUBufferUsage_Vertex, verts);
    WGPUTexture rt = bt_texture(&bt, "rt", 4, 4, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm,
                                WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView rtv = wgpuTextureCreateView(rt, NULL);

    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(dev, NULL);
    WGPURenderPassColorAttachment ca = {.view = rtv, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
        .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0, 0, 1, 1}};
    WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
        .colorAttachmentCount = 1, .colorAttachments = &ca});

    wgpuRenderPassEncoderSetPipeline(rp, pA);
    wgpuRenderPassEncoderSetVertexBuffer(rp, 0, vb, 0, sizeof verts);
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);

    float zeros[4] = {0, 0, 0, 0};
    wgpuRenderPassEncoderSetPipeline(rp, pB);
    wgpuRenderPassEncoderSetImmediates(rp, 0, zeros, sizeof zeros);
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);

    wgpuRenderPassEncoderSetPipeline(rp, pA);
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);

    wgpuRenderPassEncoderEnd(rp);
    wgpuRenderPassEncoderRelease(rp);
    bt_submit(&bt, enc);

    uint8_t *px = bt_read_texture(&bt, rt, 4, 4, 4);
    printf("px: %u %u %u %u\n", px[0], px[1], px[2], px[3]);
    free(px);

    wgpuTextureViewRelease(rtv);
    wgpuTextureRelease(rt);
    wgpuBufferRelease(vb);
    wgpuRenderPipelineRelease(pB);
    wgpuRenderPipelineRelease(pA);
    wgpuPipelineLayoutRelease(lB);
    wgpuPipelineLayoutRelease(lA);
    wgpuShaderModuleRelease(mB);
    wgpuShaderModuleRelease(mA);
    wgpuQueueRelease(bt.queue);
    wgpuDeviceRelease(bt.device);
    wgpuAdapterRelease(bt.adapter);
    wgpuInstanceRelease(bt.instance);
    return bt_errors();
}
