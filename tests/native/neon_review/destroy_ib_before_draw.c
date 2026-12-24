/* Destroying an index buffer after SetIndexBuffer and before DrawIndexed (without submitting).
 * Ref records cleanly and exits 0; ours nulls b->mtl on destroy and segfaults inside DrawIndexed. */
#include "../common/bt.h"

static const char *WGSL =
    "@vertex fn vs(@location(0) p: vec2f) -> @builtin(position) vec4f { return vec4f(p, 0.0, 1.0); }\n"
    "@fragment fn fs() -> @location(0) vec4f { return vec4f(1.0, 0.0, 0.0, 1.0); }\n";

int main(void) {
    Bt bt = bt_open();
    WGPUShaderModule m = bt_shader(&bt, "s", WGSL);
    WGPUTexture tex = bt_texture(&bt, "rt", 4, 4, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm,
                                 WGPUTextureUsage_RenderAttachment);
    WGPUTextureView view = wgpuTextureCreateView(tex, NULL);
    WGPUVertexAttribute attr = {.format = WGPUVertexFormat_Float32x2, .offset = 0, .shaderLocation = 0};
    WGPUVertexBufferLayout vbl = {.arrayStride = 8, .stepMode = WGPUVertexStepMode_Vertex, .attributeCount = 1, .attributes = &attr};
    WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState fs = {.module = m, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &ct};
    WGPURenderPipeline pipe = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .vertex = {.module = m, .entryPoint = bt_sv("vs"), .bufferCount = 1, .buffers = &vbl},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
        .multisample = {.count = 1, .mask = ~0u}, .fragment = &fs});

    float verts[6] = {-1, -1, 3, -1, -1, 3};
    uint16_t idx[4] = {0, 1, 2, 0};
    WGPUBuffer vb = bt_buffer(&bt, "vb", sizeof verts, WGPUBufferUsage_Vertex, verts);
    WGPUBuffer ib = bt_buffer(&bt, "ib", sizeof idx, WGPUBufferUsage_Index, idx);

    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    WGPURenderPassColorAttachment ca = {.view = view, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
        .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store};
    WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
        .colorAttachmentCount = 1, .colorAttachments = &ca});
    wgpuRenderPassEncoderSetPipeline(rp, pipe);
    wgpuRenderPassEncoderSetVertexBuffer(rp, 0, vb, 0, sizeof verts);
    wgpuRenderPassEncoderSetIndexBuffer(rp, ib, WGPUIndexFormat_Uint16, 0, sizeof idx);
    wgpuBufferDestroy(ib);
    wgpuRenderPassEncoderDrawIndexed(rp, 3, 1, 0, 0, 0);
    wgpuRenderPassEncoderEnd(rp);
    wgpuRenderPassEncoderRelease(rp);
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, NULL);
    wgpuCommandBufferRelease(cb);
    wgpuCommandEncoderRelease(enc);
    printf("destroy_ib_no_submit: survived\n");

    wgpuBufferRelease(ib);
    wgpuBufferRelease(vb);
    wgpuRenderPipelineRelease(pipe);
    wgpuTextureViewRelease(view);
    wgpuTextureRelease(tex);
    wgpuShaderModuleRelease(m);
    wgpuQueueRelease(bt.queue);
    wgpuDeviceRelease(bt.device);
    wgpuAdapterRelease(bt.adapter);
    wgpuInstanceRelease(bt.instance);
    return 0;
}
