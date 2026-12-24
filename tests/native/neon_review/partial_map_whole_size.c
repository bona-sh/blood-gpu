/* wgpuBufferGetConstMappedRange with WGPU_WHOLE_MAP_SIZE on a partially-mapped buffer [16..48)
 * of a 64-byte buffer. Ref computes size = buffer.size - offset (40) which exceeds the mapped
 * range end (48) and rejects; ours clamps WGPU_WHOLE_MAP_SIZE to map_end - offset (resource.m:129). */
#include "../common/bt.h"

static void on_map(WGPUMapAsyncStatus s, WGPUStringView m, void *u1, void *u2) {
    (void)m; (void)u2; *(int *)u1 = (int)s;
}

int main(void) {
    Bt bt = bt_open();
    uint32_t data[16];
    for (uint32_t i = 0; i < 16; i++) data[i] = 100 + i;
    WGPUBuffer b = bt_buffer(&bt, "b", 64, WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, data);
    wgpuQueueSubmit(bt.queue, 0, NULL);
    bt_wait(&bt);

    int st = -1;
    wgpuBufferMapAsync(b, WGPUMapMode_Read, 16, 32, (WGPUBufferMapCallbackInfo){
        .mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_map, .userdata1 = &st});
    while (st < 0) wgpuDevicePoll(bt.device, true, NULL);

    const uint32_t *p = wgpuBufferGetConstMappedRange(b, 24, WGPU_WHOLE_MAP_SIZE);
    printf("partial_whole_size: nonnull=%d\n", p != NULL);
    wgpuBufferUnmap(b);

    wgpuBufferRelease(b);
    wgpuQueueRelease(bt.queue);
    wgpuDeviceRelease(bt.device);
    wgpuAdapterRelease(bt.adapter);
    wgpuInstanceRelease(bt.instance);
    return 0;
}
