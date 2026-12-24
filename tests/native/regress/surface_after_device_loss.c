/* A surface whose device is destroyed says so, keeps nothing alive, and works again with another device. */
#include "../common/bt.h"
#include <objc/message.h>
#include <objc/runtime.h>

static WGPUSurfaceConfiguration config(Bt *bt, uint32_t w, WGPUPresentMode mode) {
    return (WGPUSurfaceConfiguration){.device = bt->device, .format = WGPUTextureFormat_BGRA8Unorm, .usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc,
        .width = w, .height = 32, .alphaMode = WGPUCompositeAlphaMode_Auto, .presentMode = mode};
}
/* Presents a cleared frame; returns its first byte, or the negative status. */
static int frame(Bt *bt, WGPUSurface s, double blue) {
    WGPUSurfaceTexture st = {0};
    wgpuSurfaceGetCurrentTexture(s, &st);
    if (!st.texture) return -(int)st.status;
    WGPUTextureView v = wgpuTextureCreateView(st.texture, NULL);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt->device, NULL);
    WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1,
        .colorAttachments = &(WGPURenderPassColorAttachment){.view = v, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0, 0, blue, 1}}});
    wgpuRenderPassEncoderEnd(p);
    wgpuRenderPassEncoderRelease(p);
    bt_submit(bt, e);
    uint8_t *px = bt_read_texture(bt, st.texture, wgpuTextureGetWidth(st.texture), 32, 4);
    int got = px[0];
    free(px);
    wgpuSurfacePresent(s);
    wgpuTextureViewRelease(v);
    wgpuTextureRelease(st.texture);
    return got;
}

int main(void) {
    id layer = ((id(*)(id, SEL))objc_msgSend)((id)objc_getClass("CAMetalLayer"), sel_registerName("new"));
    Bt a = bt_open();
    WGPUSurfaceSourceMetalLayer source = {.chain = {.sType = WGPUSType_SurfaceSourceMetalLayer}, .layer = layer};
    WGPUSurface s = wgpuInstanceCreateSurface(a.instance, &(WGPUSurfaceDescriptor){.nextInChain = &source.chain});
    WGPUSurfaceConfiguration c = config(&a, 64, WGPUPresentMode_Fifo);
    wgpuSurfaceConfigure(s, &c);
    int one = frame(&a, s, 1), two = frame(&a, s, 0.2);
    printf("before: %d %d\n", one, two);
    fflush(stdout);

    /* An image is still acquired when the device goes away. */
    WGPUSurfaceTexture st = {0};
    wgpuSurfaceGetCurrentTexture(s, &st);
    wgpuDeviceDestroy(a.device);
    if (st.texture) wgpuTextureRelease(st.texture);
    WGPUSurfaceTexture lost = {0};
    wgpuSurfaceGetCurrentTexture(s, &lost);
    printf("destroyed: status %d, %s\n", (int)lost.status, lost.texture ? "a texture" : "no texture");
    fflush(stdout);

    Bt b = bt_open();
    c = config(&b, 96, WGPUPresentMode_Immediate);
    wgpuSurfaceConfigure(s, &c);
    wgpuQueueRelease(a.queue);
    wgpuDeviceRelease(a.device);
    one = frame(&b, s, 1);
    two = frame(&b, s, 0.2);
    printf("another device: %d %d, %d errors\n", one, two, bt_errors());
    wgpuSurfaceRelease(s);
    ((void(*)(id, SEL))objc_msgSend)(layer, sel_registerName("release"));
    return bt_errors();
}
