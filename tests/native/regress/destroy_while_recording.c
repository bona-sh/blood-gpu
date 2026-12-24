/* One thread destroys buffers and textures at the moment another records with them. */
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include "../common/bt.h"

enum { N = 64, ROUNDS = 40 };
static WGPUBuffer buffers[N];
static WGPUTexture textures[N];
static _Atomic int turn;

static void *destroyer(void *unused) {
    (void)unused;
    for (int r = 1; r <= ROUNDS; r++) {
        while (atomic_load(&turn) != r) sched_yield();
        for (int i = 0; i < N; i++) {
            wgpuBufferDestroy(buffers[i]);
            wgpuTextureDestroy(textures[i]);
        }
        atomic_store(&turn, -r);
    }
    return NULL;
}

static void ignore(WGPUDevice const *d, WGPUErrorType t, WGPUStringView m, void *a, void *b) { (void)d; (void)t; (void)m; (void)a; (void)b; }
static void got(WGPURequestDeviceStatus s, WGPUDevice d, WGPUStringView m, void *a, void *b) { (void)s; (void)m; (void)b; *(WGPUDevice *)a = d; }

int main(void) {
    Bt bt = bt_open();
    WGPUDevice d = NULL;
    wgpuAdapterRequestDevice(bt.adapter, &(WGPUDeviceDescriptor){.uncapturedErrorCallbackInfo = {.callback = ignore}}, (WGPURequestDeviceCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = got, .userdata1 = &d});
    while (!d) wgpuInstanceProcessEvents(bt.instance);
    bt.device = d;
    WGPUBuffer target = bt_buffer(&bt, "target", 256, WGPUBufferUsage_CopyDst | WGPUBufferUsage_CopySrc, NULL);
    pthread_t thread;
    pthread_create(&thread, NULL, destroyer, NULL);
    for (int r = 1; r <= ROUNDS; r++) {
        for (int i = 0; i < N; i++) {
            buffers[i] = bt_buffer(&bt, "b", 256, WGPUBufferUsage_CopyDst | WGPUBufferUsage_CopySrc | WGPUBufferUsage_Vertex, NULL);
            textures[i] = bt_texture(&bt, "t", 4, 4, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst | WGPUTextureUsage_RenderAttachment);
        }
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(d, NULL);
        atomic_store(&turn, r);
        for (int i = 0; i < N; i++) {
            wgpuCommandEncoderCopyBufferToBuffer(e, buffers[i], 0, target, 0, 256);
            wgpuCommandEncoderClearBuffer(e, buffers[i], 0, 256);
            WGPUTextureView v = wgpuTextureCreateView(textures[i], &(WGPUTextureViewDescriptor){.format = WGPUTextureFormat_RGBA8Unorm, .dimension = WGPUTextureViewDimension_2DArray, .mipLevelCount = 1, .arrayLayerCount = 1, .usage = WGPUTextureUsage_TextureBinding});
            wgpuTextureViewRelease(v);
        }
        WGPUCommandBuffer c = wgpuCommandEncoderFinish(e, NULL);
        while (atomic_load(&turn) != -r) sched_yield();
        if (c) wgpuCommandBufferRelease(c);
        wgpuCommandEncoderRelease(e);
        for (int i = 0; i < N; i++) {
            wgpuBufferRelease(buffers[i]);
            wgpuTextureRelease(textures[i]);
        }
    }
    pthread_join(thread, NULL);
    printf("survived\n");
    return 0;
}
