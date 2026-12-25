/* Stencil values count by their low 8 bits, and a pass starts with a blend constant of zero. The reference compares
 * all the bits of the reference value and refuses to draw before wgpuRenderPassEncoderSetBlendConstant. */
#include "../common/bt.h"

int main(void) {
    Bt bt = bt_open();
    WGPUShaderModule m = bt_shader(&bt, "m",
        "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(vec2f(vec2u(i << 1, i) & vec2u(2)) * 2 - 1, 0, 1); }\n"
        "@fragment fn fs() -> @location(0) vec4f { return vec4f(1); }\n");
    WGPUTexture t = bt_texture(&bt, "color", 1, 1, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTexture s = bt_texture(&bt, "stencil", 1, 1, 1, 1, 1, WGPUTextureFormat_Stencil8, WGPUTextureUsage_RenderAttachment);
    WGPUStencilFaceState face = {.compare = WGPUCompareFunction_Equal, .failOp = WGPUStencilOperation_Keep, .depthFailOp = WGPUStencilOperation_Keep, .passOp = WGPUStencilOperation_Keep};
    WGPUBlendComponent by_constant = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_Constant, .dstFactor = WGPUBlendFactor_Zero};
    WGPUTextureView tv = wgpuTextureCreateView(t, NULL), sv = wgpuTextureCreateView(s, NULL);
    for (int blend = 0; blend < 2; blend++) {
        WGPURenderPipeline p = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
            .vertex = {.module = m, .entryPoint = bt_sv("vs")}, .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .multisample = {.count = 1, .mask = ~0u},
            .depthStencil = &(WGPUDepthStencilState){.format = WGPUTextureFormat_Stencil8, .stencilFront = face, .stencilBack = face, .stencilReadMask = ~0u, .stencilWriteMask = ~0u},
            .fragment = &(WGPUFragmentState){.module = m, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &(WGPUColorTargetState){
                .format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All, .blend = blend ? &(WGPUBlendState){by_constant, by_constant} : NULL}}});
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPURenderPassEncoder r = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &(WGPURenderPassColorAttachment){
            .view = tv, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0.4, 0.4, 0.4, 0.4}},
            .depthStencilAttachment = &(WGPURenderPassDepthStencilAttachment){.view = sv, .stencilLoadOp = WGPULoadOp_Clear, .stencilStoreOp = WGPUStoreOp_Store, .stencilClearValue = 0x102}});
        wgpuRenderPassEncoderSetPipeline(r, p);
        wgpuRenderPassEncoderSetStencilReference(r, 0x10002);
        wgpuRenderPassEncoderDraw(r, 3, 1, 0, 0);
        wgpuRenderPassEncoderEnd(r);
        wgpuRenderPassEncoderRelease(r);
        wgpuRenderPipelineRelease(p);
        bt_submit(&bt, e);
        uint8_t *x = bt_read_texture(&bt, t, 1, 1, 4);
        printf("%s: %d %d %d %d, %d errors\n", blend ? "times an unset constant" : "stencil 0x102 and 0x10002", x[0], x[1], x[2], x[3], bt_errors());
        free(x);
    }
    return bt_errors();
}
