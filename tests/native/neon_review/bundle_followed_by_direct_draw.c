/* Stale p->b.applied[0] across wgpuRenderPassEncoderExecuteBundles followed by a direct draw:
 * reset(p) clears p->b.bg but leaves p->b.applied[0] pointing to bgRed. When the bundle uses
 * L2 ([empty, bgl]) to bind bgGrn at Metal slot 0, the subsequent direct draw with L1 ([bgl])
 * and bgRed takes dyn_only=true, skips rebinding bgRed, and draws GREEN instead of RED. */
#include "../common/bt.h"

static const char *WGSL_A =
    "@group(0) @binding(0) var<uniform> col: vec4f;\n"
    "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"
    "  let p = array<vec2f, 3>(vec2f(-1,-1), vec2f(3,-1), vec2f(-1,3))[i];\n"
    "  return vec4f(p, 0.0, 1.0);\n}\n"
    "@fragment fn fs() -> @location(0) vec4f { return col; }\n";

static const char *WGSL_B =
    "@group(1) @binding(0) var<uniform> col: vec4f;\n"
    "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"
    "  let p = array<vec2f, 3>(vec2f(-1,-1), vec2f(3,-1), vec2f(-1,3))[i];\n"
    "  return vec4f(p, 0.0, 1.0);\n}\n"
    "@fragment fn fs() -> @location(0) vec4f { return col; }\n";

int main(void) {
    Bt bt = bt_open();
    WGPUShaderModule mA = bt_shader(&bt, "mA", WGSL_A);
    WGPUShaderModule mB = bt_shader(&bt, "mB", WGSL_B);

    WGPUBindGroupLayoutEntry e0 = {.binding = 0, .visibility = WGPUShaderStage_Fragment, .buffer = {.type = WGPUBufferBindingType_Uniform}};
    WGPUBindGroupLayout bgl = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 1, .entries = &e0});
    WGPUBindGroupLayout bgl_empty = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 0});
    WGPUBindGroupLayout l1g[1] = {bgl};
    WGPUBindGroupLayout l2g[2] = {bgl_empty, bgl};
    WGPUPipelineLayout L1 = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = 1, .bindGroupLayouts = l1g});
    WGPUPipelineLayout L2 = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = 2, .bindGroupLayouts = l2g});

    WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState fsA = {.module = mA, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &ct};
    WGPUFragmentState fsB = {.module = mB, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &ct};
    WGPURenderPipeline pA = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .layout = L1, .vertex = {.module = mA, .entryPoint = bt_sv("vs")},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .multisample = {.count = 1, .mask = ~0u}, .fragment = &fsA});
    WGPURenderPipeline pB = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .layout = L2, .vertex = {.module = mB, .entryPoint = bt_sv("vs")},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .multisample = {.count = 1, .mask = ~0u}, .fragment = &fsB});

    float red[4] = {1, 0, 0, 1}, green[4] = {0, 1, 0, 1};
    WGPUBuffer uRed = bt_buffer(&bt, "uR", 16, WGPUBufferUsage_Uniform, red);
    WGPUBuffer uGrn = bt_buffer(&bt, "uG", 16, WGPUBufferUsage_Uniform, green);
    WGPUBindGroupEntry eR = {.binding = 0, .buffer = uRed, .size = 16};
    WGPUBindGroupEntry eG = {.binding = 0, .buffer = uGrn, .size = 16};
    WGPUBindGroup bgRed = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = bgl, .entryCount = 1, .entries = &eR});
    WGPUBindGroup bgGrn = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = bgl, .entryCount = 1, .entries = &eG});

    WGPUTextureFormat fmt = WGPUTextureFormat_RGBA8Unorm;
    WGPURenderBundleEncoder be = wgpuDeviceCreateRenderBundleEncoder(bt.device, &(WGPURenderBundleEncoderDescriptor){
        .colorFormatCount = 1, .colorFormats = &fmt, .sampleCount = 1});
    wgpuRenderBundleEncoderSetPipeline(be, pB);
    wgpuRenderBundleEncoderSetBindGroup(be, 1, bgGrn, 0, NULL);
    wgpuRenderBundleEncoderDraw(be, 3, 1, 0, 0);
    WGPURenderBundle bundle = wgpuRenderBundleEncoderFinish(be, NULL);
    wgpuRenderBundleEncoderRelease(be);

    WGPUTexture rt = bt_texture(&bt, "rt", 4, 4, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm,
                                WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView rtv = wgpuTextureCreateView(rt, NULL);

    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    WGPURenderPassColorAttachment ca = {.view = rtv, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
        .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store};
    WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
        .colorAttachmentCount = 1, .colorAttachments = &ca});
    wgpuRenderPassEncoderSetPipeline(rp, pA);
    wgpuRenderPassEncoderSetBindGroup(rp, 0, bgRed, 0, NULL);
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);

    wgpuRenderPassEncoderSetScissorRect(rp, 0, 0, 2, 4);
    wgpuRenderPassEncoderExecuteBundles(rp, 1, &bundle);

    wgpuRenderPassEncoderSetScissorRect(rp, 2, 0, 2, 4);
    wgpuRenderPassEncoderSetPipeline(rp, pA);
    wgpuRenderPassEncoderSetBindGroup(rp, 0, bgRed, 0, NULL);
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);

    wgpuRenderPassEncoderEnd(rp);
    wgpuRenderPassEncoderRelease(rp);
    bt_submit(&bt, enc);

    uint8_t *px = bt_read_texture(&bt, rt, 4, 4, 4);
    printf("left_px:  %u %u %u %u\n", px[0], px[1], px[2], px[3]);
    printf("right_px: %u %u %u %u\n", px[8], px[9], px[10], px[11]);
    free(px);

    wgpuTextureViewRelease(rtv);
    wgpuTextureRelease(rt);
    wgpuRenderBundleRelease(bundle);
    wgpuBindGroupRelease(bgGrn);
    wgpuBindGroupRelease(bgRed);
    wgpuBufferRelease(uGrn);
    wgpuBufferRelease(uRed);
    wgpuRenderPipelineRelease(pB);
    wgpuRenderPipelineRelease(pA);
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
