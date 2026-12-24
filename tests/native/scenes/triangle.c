/* The smallest scene: clear, one triangle, read back. Checks the test setup itself. */
#include "../common/bt.h"
static const char *WGSL =
    "struct V { @builtin(position) p: vec4f, @location(0) c: vec3f }\n"
    "@vertex fn vs(@builtin(vertex_index) i: u32) -> V {\n"
    "  let x = array<vec2f, 3>(vec2f(0.0, 0.8), vec2f(-0.8, -0.8), vec2f(0.8, -0.8))[i];\n"
    "  return V(vec4f(x, 0.0, 1.0), vec3f(f32(i == 0u), f32(i == 1u), f32(i == 2u)));\n}\n"
    "@fragment fn fs(v: V) -> @location(0) vec4f { return vec4f(v.c, 1.0); }\n";
int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1024, 1024, 1, 1);
    Bt bt = bt_open();
    WGPUShaderModule m = bt_shader(&bt, "triangle", WGSL);
    WGPUTexture t = bt_texture(&bt, "target", a.width, a.height, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView v = wgpuTextureCreateView(t, NULL);
    WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState fs = {.module = m, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &ct};
    WGPURenderPipelineDescriptor pd = {.vertex = {.module = m, .entryPoint = bt_sv("vs")}, .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
                                       .multisample = {.count = 1, .mask = ~0u}, .fragment = &fs};
    WGPURenderPipeline p = wgpuDeviceCreateRenderPipeline(bt.device, &pd);
    double t0 = bt_now_ms();
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    WGPURenderPassColorAttachment ca = {.view = v, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0.02, 0.03, 0.05, 1}};
    WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &ca});
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(rp);
    wgpuRenderPassEncoderRelease(rp);
    bt_submit(&bt, e);
    double t1 = bt_now_ms();
    bt_wait(&bt);
    double t2 = bt_now_ms();
    void *px = bt_read_texture(&bt, t, a.width, a.height, 4);
    bt_save_rgba8(&a, px, a.width, a.height);
    free(px);
    wgpuRenderPipelineRelease(p); wgpuTextureViewRelease(v); wgpuTextureRelease(t); wgpuShaderModuleRelease(m);
    return bt_finish(&bt, "triangle", &a, t1 - t0, t2 - t0, 1, 0);
}
