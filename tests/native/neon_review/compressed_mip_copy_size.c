/* CopyTextureToTexture from sub-block compressed mip (BC1 8x8 mip 2 = 2x2) to BC1 4x4 mip 0.
 * Ours clamps copy size to MIN2(2, 4) = 2x2 which is not a multiple of BC1's 4x4 block size;
 * under MTL_DEBUG_LAYER=1, ref exits 0 and ours aborts on Metal API validation. */
#include "../common/bt.h"

static void on_adapter(WGPURequestAdapterStatus s, WGPUAdapter a, WGPUStringView m, void *u1, void *u2) {
    (void)s; (void)m; (void)u2; *(WGPUAdapter *)u1 = a;
}
static void on_device(WGPURequestDeviceStatus s, WGPUDevice d, WGPUStringView m, void *u1, void *u2) {
    (void)s; (void)m; (void)u2; *(WGPUDevice *)u1 = d;
}
static void on_err(WGPUDevice const *d, WGPUErrorType t, WGPUStringView m, void *u1, void *u2) {
    (void)d; (void)u1; (void)u2;
    fprintf(stderr, "err %d: %.*s\n", (int)t, (int)m.length, m.data);
}

int main(void) {
    Bt bt = {0};
    bt.instance = wgpuCreateInstance(NULL);
    wgpuInstanceRequestAdapter(bt.instance, NULL, (WGPURequestAdapterCallbackInfo){
        .mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_adapter, .userdata1 = &bt.adapter});
    while (!bt.adapter) wgpuInstanceProcessEvents(bt.instance);

    WGPUFeatureName feat = WGPUFeatureName_TextureCompressionBC;
    wgpuAdapterRequestDevice(bt.adapter, &(WGPUDeviceDescriptor){
        .requiredFeatureCount = 1, .requiredFeatures = &feat,
        .uncapturedErrorCallbackInfo = {.callback = on_err}}, (WGPURequestDeviceCallbackInfo){
        .mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_device, .userdata1 = &bt.device});
    while (!bt.device) wgpuInstanceProcessEvents(bt.instance);
    bt.queue = wgpuDeviceGetQueue(bt.device);

    WGPUTexture t8 = bt_texture(&bt, "bc8", 8, 8, 1, 3, 1, WGPUTextureFormat_BC1RGBAUnorm,
                                WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst);
    WGPUTexture t4 = bt_texture(&bt, "bc4", 4, 4, 1, 1, 1, WGPUTextureFormat_BC1RGBAUnorm,
                                WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst);
    uint8_t blk[8] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
    WGPUTexelCopyTextureInfo d2 = {.texture = t8, .mipLevel = 2, .aspect = WGPUTextureAspect_All};
    WGPUTexelCopyBufferLayout lay = {.bytesPerRow = 8, .rowsPerImage = 1};
    wgpuQueueWriteTexture(bt.queue, &d2, blk, 8, &lay, &(WGPUExtent3D){4, 4, 1});

    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    WGPUTexelCopyTextureInfo s2 = {.texture = t8, .mipLevel = 2, .aspect = WGPUTextureAspect_All};
    WGPUTexelCopyTextureInfo d0 = {.texture = t4, .mipLevel = 0, .aspect = WGPUTextureAspect_All};
    wgpuCommandEncoderCopyTextureToTexture(e, &s2, &d0, &(WGPUExtent3D){4, 4, 1});
    bt_submit(&bt, e);

    WGPUBuffer rb = bt_buffer(&bt, "rb", 256, WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst, NULL);
    WGPUCommandEncoder e2 = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    WGPUTexelCopyTextureInfo rs = {.texture = t4, .aspect = WGPUTextureAspect_All};
    WGPUTexelCopyBufferInfo rd = {.buffer = rb, .layout = {.bytesPerRow = 256, .rowsPerImage = 1}};
    wgpuCommandEncoderCopyTextureToBuffer(e2, &rs, &rd, &(WGPUExtent3D){4, 4, 1});
    bt_submit(&bt, e2);

    uint8_t *got = bt_read_buffer(&bt, rb, 0, 8);
    printf("bc1_mip2_to_mip0: %02x%02x%02x%02x%02x%02x%02x%02x\n",
           got[0], got[1], got[2], got[3], got[4], got[5], got[6], got[7]);
    free(got);

    wgpuBufferRelease(rb);
    wgpuTextureRelease(t4);
    wgpuTextureRelease(t8);
    wgpuQueueRelease(bt.queue);
    wgpuDeviceRelease(bt.device);
    wgpuAdapterRelease(bt.adapter);
    wgpuInstanceRelease(bt.instance);
    return 0;
}
