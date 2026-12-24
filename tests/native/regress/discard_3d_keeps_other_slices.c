/* Discarding one slice of a 3D texture must leave a slice stored before it alone. */
#include "../common/bt.h"

int main(void) {
    Bt bt = bt_open();
    WGPUTexture t = wgpuDeviceCreateTexture(bt.device, &(WGPUTextureDescriptor){
        .usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc, .dimension = WGPUTextureDimension_3D,
        .size = {4, 4, 3}, .format = WGPUTextureFormat_RGBA8Unorm, .mipLevelCount = 1, .sampleCount = 1});
    WGPUTextureView v = wgpuTextureCreateView(t, NULL);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    for (uint32_t z = 0; z < 2; z++) {
        WGPURenderPassColorAttachment a = {.view = v, .depthSlice = z, .loadOp = WGPULoadOp_Clear, .storeOp = z ? WGPUStoreOp_Discard : WGPUStoreOp_Store,
            .clearValue = {z ? 1.0 : 0.0, z ? 0.0 : 1.0, 0.0, 1.0}};
        WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &a});
        wgpuRenderPassEncoderEnd(p);
        wgpuRenderPassEncoderRelease(p);
    }
    WGPUBuffer b = bt_buffer(&bt, "out", 256 * 4 * 3, WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst, NULL);
    wgpuCommandEncoderCopyTextureToBuffer(e, &(WGPUTexelCopyTextureInfo){.texture = t, .aspect = WGPUTextureAspect_All},
        &(WGPUTexelCopyBufferInfo){.buffer = b, .layout = {.bytesPerRow = 256, .rowsPerImage = 4}}, &(WGPUExtent3D){4, 4, 3});
    bt_submit(&bt, e);
    uint8_t *px = bt_read_buffer(&bt, b, 0, 256 * 4 * 3);
    const char *name[] = {"stored", "discarded", "untouched"};
    for (int z = 0; z < 3; z++) printf("%s: %u %u %u %u\n", name[z], px[1024 * z], px[1024 * z + 1], px[1024 * z + 2], px[1024 * z + 3]);
    free(px);
    wgpuBufferRelease(b);
    wgpuTextureViewRelease(v);
    wgpuTextureRelease(t);
    return 0;
}
