/* A vertex buffer layout with a non-undefined step mode and zero attributes still requires a buffer of sufficient
 * size to be bound at draw time. */
#include "../common/bt.h"

static void on_pop(WGPUPopErrorScopeStatus s, WGPUErrorType t, WGPUStringView m, void *u1, void *u2) {
    (void)s; (void)m; (void)u2;
    *(WGPUErrorType *)u1 = t;
}
static WGPUErrorType end_scope(Bt *bt) {
    WGPUErrorType t = (WGPUErrorType)999;
    wgpuDevicePopErrorScope(bt->device, (WGPUPopErrorScopeCallbackInfo){
        .mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_pop, .userdata1 = &t});
    while ((int)t == 999) wgpuInstanceProcessEvents(bt->instance);
    return t;
}

int main(void) {
    Bt bt = bt_open();
    WGPUShaderModule m = bt_shader(&bt, "v", "@vertex fn vs() -> @builtin(position) vec4f { return vec4f(); }\n");
    WGPUVertexBufferLayout vbl = {.stepMode = WGPUVertexStepMode_Vertex, .arrayStride = 16, .attributeCount = 0};
    WGPUDepthStencilState ds = {.format = WGPUTextureFormat_Depth32Float, .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Always};
    WGPURenderPipeline p = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .vertex = {.module = m, .entryPoint = bt_sv("vs"), .bufferCount = 1, .buffers = &vbl},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .depthStencil = &ds, .multisample = {.count = 1, .mask = ~0u}});
    WGPUTexture dt = bt_texture(&bt, "dt", 4, 4, 1, 1, 1, WGPUTextureFormat_Depth32Float, WGPUTextureUsage_RenderAttachment);
    WGPUTextureView dtv = wgpuTextureCreateView(dt, NULL);
    WGPUBuffer tiny = bt_buffer(&bt, "tiny", 4, WGPUBufferUsage_Vertex, NULL);

    for (int bind = 0; bind < 2; bind++) {
        wgpuDevicePushErrorScope(bt.device, WGPUErrorFilter_Validation);
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPURenderPassDepthStencilAttachment da = {.view = dtv, .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Store, .depthClearValue = 1.0f};
        WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){.depthStencilAttachment = &da});
        wgpuRenderPassEncoderSetPipeline(rp, p);
        if (bind) wgpuRenderPassEncoderSetVertexBuffer(rp, 0, tiny, 0, 4);
        wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
        wgpuRenderPassEncoderEnd(rp);
        wgpuRenderPassEncoderRelease(rp);
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, NULL);
        wgpuCommandBufferRelease(cb);
        wgpuCommandEncoderRelease(enc);
        printf("%s: err=%d\n", bind ? "small_4b" : "unbound", (int)end_scope(&bt));
    }

    wgpuBufferRelease(tiny);
    wgpuTextureViewRelease(dtv);
    wgpuTextureRelease(dt);
    wgpuRenderPipelineRelease(p);
    wgpuShaderModuleRelease(m);
    wgpuQueueRelease(bt.queue);
    wgpuDeviceRelease(bt.device);
    wgpuAdapterRelease(bt.adapter);
    wgpuInstanceRelease(bt.instance);
    return 0;
}
