/* 3D texture attachment rendered with storeOp = Discard is forced to MTLStoreActionStore
 * and never tracked as discarded (render.m:64,96). Reading back slice 0 returns RED (255,0,0,255)
 * instead of zeroes (0,0,0,0) as on the official library. */
#include "../common/bt.h"

int main(void) {
    Bt bt = bt_open();
    WGPUTexture t = wgpuDeviceCreateTexture(bt.device, &(WGPUTextureDescriptor){
        .label = bt_sv("t3d"),
        .usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc,
        .dimension = WGPUTextureDimension_3D,
        .size = {4, 4, 2},
        .format = WGPUTextureFormat_RGBA8Unorm,
        .mipLevelCount = 1,
        .sampleCount = 1,
    });
    WGPUTextureView tv = wgpuTextureCreateView(t, NULL);

    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    WGPURenderPassColorAttachment ca0 = {.view = tv, .depthSlice = 0,
        .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Discard, .clearValue = {1.0, 0.0, 0.0, 1.0}};
    WGPURenderPassEncoder rp0 = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
        .colorAttachmentCount = 1, .colorAttachments = &ca0});
    wgpuRenderPassEncoderEnd(rp0);
    wgpuRenderPassEncoderRelease(rp0);

    WGPURenderPassColorAttachment ca1 = {.view = tv, .depthSlice = 1,
        .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0.0, 1.0, 0.0, 1.0}};
    WGPURenderPassEncoder rp1 = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
        .colorAttachmentCount = 1, .colorAttachments = &ca1});
    wgpuRenderPassEncoderEnd(rp1);
    wgpuRenderPassEncoderRelease(rp1);
    bt_submit(&bt, enc);

    WGPUBuffer rb = bt_buffer(&bt, "rb", 256 * 4 * 2, WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst, NULL);
    WGPUCommandEncoder e2 = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    WGPUTexelCopyTextureInfo src = {.texture = t, .aspect = WGPUTextureAspect_All};
    WGPUTexelCopyBufferInfo dst = {.buffer = rb, .layout = {.bytesPerRow = 256, .rowsPerImage = 4}};
    wgpuCommandEncoderCopyTextureToBuffer(e2, &src, &dst, &(WGPUExtent3D){4, 4, 2});
    bt_submit(&bt, e2);

    uint8_t *px = bt_read_buffer(&bt, rb, 0, 256 * 4 * 2);
    printf("slice0_discarded: %u %u %u %u\n", px[0], px[1], px[2], px[3]);
    printf("slice1_stored:    %u %u %u %u\n", px[1024], px[1025], px[1026], px[1027]);
    free(px);

    wgpuBufferRelease(rb);
    wgpuTextureViewRelease(tv);
    wgpuTextureRelease(t);
    wgpuQueueRelease(bt.queue);
    wgpuDeviceRelease(bt.device);
    wgpuAdapterRelease(bt.adapter);
    wgpuInstanceRelease(bt.instance);
    return 0;
}
