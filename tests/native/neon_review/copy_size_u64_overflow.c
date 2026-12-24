/* 64-bit integer overflow in linear texture copy bounds check:
 * bytesPerRow=0x01000000, rowsPerImage=0x80000000, depthOrArrayLayers=513 =>
 * image = 2^55, (z - 1) * image = 512 * 2^55 = 2^64 == 0 (mod 2^64).
 * Ref rejects both CopyBufferToTexture and QueueWriteTexture with Validation Error.
 * Ours accepts CopyBufferToTexture and segfaults in QueueWriteTexture reading data + 2^55. */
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
    WGPUTexture t = bt_texture(&bt, "t_arr", 1, 1, 513, 1, 1, WGPUTextureFormat_RGBA8Unorm,
                               WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst);
    WGPUBuffer b = bt_buffer(&bt, "b", 16, WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst, NULL);

    wgpuDevicePushErrorScope(bt.device, WGPUErrorFilter_Validation);
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    WGPUTexelCopyBufferInfo src = {.buffer = b, .layout = {.bytesPerRow = 0x01000000u, .rowsPerImage = 0x80000000u}};
    WGPUTexelCopyTextureInfo dst = {.texture = t, .aspect = WGPUTextureAspect_All};
    wgpuCommandEncoderCopyBufferToTexture(enc, &src, &dst, &(WGPUExtent3D){1, 1, 513});
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, NULL);
    wgpuCommandBufferRelease(cb);
    wgpuCommandEncoderRelease(enc);
    printf("cbt_u64_overflow: err=%d\n", (int)end_scope(&bt));
    fflush(stdout);

    uint8_t data[16] = {0};
    wgpuDevicePushErrorScope(bt.device, WGPUErrorFilter_Validation);
    WGPUTexelCopyBufferLayout lay = {.bytesPerRow = 0x01000000u, .rowsPerImage = 0x80000000u};
    wgpuQueueWriteTexture(bt.queue, &dst, data, sizeof data, &lay, &(WGPUExtent3D){1, 1, 513});
    printf("qwt_u64_overflow: err=%d\n", (int)end_scope(&bt));

    wgpuBufferRelease(b);
    wgpuTextureRelease(t);
    wgpuQueueRelease(bt.queue);
    wgpuDeviceRelease(bt.device);
    wgpuAdapterRelease(bt.adapter);
    wgpuInstanceRelease(bt.instance);
    return 0;
}
