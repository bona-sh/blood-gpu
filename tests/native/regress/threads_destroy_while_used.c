/* Threads destroy buffers and textures that other threads bind, record, write, map and submit at that moment. Each such use
 * may work or raise an error about the destroyed object, but never anything else, and the device goes on working.
 * (The official library ends the process when a command buffer with a destroyed buffer is submitted.) */
#include "../common/bt.h"
#include <pthread.h>
#include <stdatomic.h>
#include <unistd.h>

enum { WORKERS = 6, ROUNDS = 400, SLOTS = 4, N = 64 };
static Bt bt;                         /* its device is not used */
static WGPUDevice device;
static WGPUQueue queue;
static WGPUComputePipeline pipeline;
static WGPUBindGroupLayout layout;
static atomic_bool stop;
static atomic_int other_errors, callbacks, maps, bad_maps;

typedef struct { WGPUBuffer data, map; WGPUTexture tex; } Slot;
static Slot slots[SLOTS];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static void on_error(WGPUDevice const *d, WGPUErrorType t, WGPUStringView m, void *u1, void *u2) {
    (void)d; (void)u1; (void)u2;
    char text[1000];
    snprintf(text, sizeof text, "%.*s", (int)m.length, m.data);
    if (t == WGPUErrorType_Validation && (strstr(text, "destroyed") || strstr(text, "is invalid") || strstr(text, "mapped") || strstr(text, "map pending"))) return;
    if (atomic_fetch_add(&other_errors, 1) < 5) fprintf(stderr, "error %d: %s\n", (int)t, text);
}
static void on_device(WGPURequestDeviceStatus s, WGPUDevice d, WGPUStringView m, void *u1, void *u2) { (void)s; (void)m; (void)u2; *(WGPUDevice *)u1 = d; }
static void on_map(WGPUMapAsyncStatus s, WGPUStringView m, void *u1, void *u2) { (void)m; (void)u1; (void)u2; atomic_fetch_add(&callbacks, 1); if (s != WGPUMapAsyncStatus_Success && s != WGPUMapAsyncStatus_Aborted && s != WGPUMapAsyncStatus_Error) atomic_fetch_add(&bad_maps, 1); }

static Slot make(void) {
    return (Slot){
        wgpuDeviceCreateBuffer(device, &(WGPUBufferDescriptor){.label = bt_sv("data"), .size = N * 4, .usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst | WGPUBufferUsage_CopySrc}),
        wgpuDeviceCreateBuffer(device, &(WGPUBufferDescriptor){.label = bt_sv("map"), .size = N * 4, .usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst}),
        wgpuDeviceCreateTexture(device, &(WGPUTextureDescriptor){.label = bt_sv("texture"), .usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst | WGPUTextureUsage_RenderAttachment, .dimension = WGPUTextureDimension_2D, .size = {16, 16, 1}, .format = WGPUTextureFormat_RGBA8Unorm, .mipLevelCount = 1, .sampleCount = 1})};
}
static void drop(Slot s) { wgpuBufferRelease(s.data); wgpuBufferRelease(s.map); wgpuTextureRelease(s.tex); }

static void *poll_thread(void *arg) {
    (void)arg;
    while (!atomic_load(&stop)) { wgpuDevicePoll(device, false, NULL); usleep(20); }
    return NULL;
}

static void *work(void *arg) {
    uint32_t seed = (uint32_t)(uintptr_t)arg * 977 + 5, words[N] = {0};
    static const uint8_t texels[16 * 16 * 4];
    for (int r = 0; r < ROUNDS; r++) {
        uint32_t k = bt_rand(&seed) % SLOTS;
        pthread_mutex_lock(&lock);
        Slot s = slots[k];
        wgpuBufferAddRef(s.data); wgpuBufferAddRef(s.map); wgpuTextureAddRef(s.tex);
        pthread_mutex_unlock(&lock);
        if (bt_rand(&seed) % 4 == 0) { /* destroyed while others hold the same ones, then replaced */
            wgpuBufferDestroy(s.data); wgpuTextureDestroy(s.tex); wgpuBufferDestroy(s.map);
            Slot n = make();
            pthread_mutex_lock(&lock);
            Slot old = slots[k];
            slots[k] = n;
            pthread_mutex_unlock(&lock);
            drop(old);
        } else {
            wgpuQueueWriteBuffer(queue, s.data, 0, words, sizeof words);
            wgpuQueueWriteTexture(queue, &(WGPUTexelCopyTextureInfo){.texture = s.tex, .aspect = WGPUTextureAspect_All}, texels, sizeof texels, &(WGPUTexelCopyBufferLayout){.bytesPerRow = 64, .rowsPerImage = 16}, &(WGPUExtent3D){16, 16, 1});
            WGPUTextureView v = wgpuTextureCreateView(s.tex, NULL);
            WGPUBindGroup g = wgpuDeviceCreateBindGroup(device, &(WGPUBindGroupDescriptor){.layout = layout, .entryCount = 2, .entries = (WGPUBindGroupEntry[]){{.binding = 0, .buffer = s.data, .size = WGPU_WHOLE_SIZE}, {.binding = 1, .textureView = v}}});
            WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(device, NULL);
            WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
            wgpuComputePassEncoderSetPipeline(c, pipeline);
            wgpuComputePassEncoderSetBindGroup(c, 0, g, 0, NULL);
            wgpuComputePassEncoderDispatchWorkgroups(c, 1, 1, 1);
            wgpuComputePassEncoderEnd(c);
            wgpuComputePassEncoderRelease(c);
            WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1,
                .colorAttachments = &(WGPURenderPassColorAttachment){.view = v, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = r % 2 ? WGPULoadOp_Clear : WGPULoadOp_Load, .storeOp = r % 3 ? WGPUStoreOp_Store : WGPUStoreOp_Discard}});
            wgpuRenderPassEncoderEnd(p);
            wgpuRenderPassEncoderRelease(p);
            wgpuCommandEncoderCopyBufferToBuffer(e, s.data, 0, s.map, 0, sizeof words);
            if (r % 5) {
                WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
                wgpuQueueSubmit(queue, 1, &cb);
                wgpuCommandBufferRelease(cb);
            }
            wgpuCommandEncoderRelease(e);
            if (r % 2) {
                atomic_fetch_add(&maps, 1);
                wgpuBufferMapAsync(s.map, WGPUMapMode_Read, 0, sizeof words, (WGPUBufferMapCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_map});
                if (r % 3 == 0) wgpuDevicePoll(device, true, NULL);
                wgpuBufferUnmap(s.map);
            }
            wgpuBindGroupRelease(g); wgpuTextureViewRelease(v);
        }
        drop(s);
    }
    return NULL;
}

int main(void) {
    alarm(100);
    bt = bt_open();
    wgpuAdapterRequestDevice(bt.adapter, &(WGPUDeviceDescriptor){.uncapturedErrorCallbackInfo = {.callback = on_error}}, (WGPURequestDeviceCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_device, .userdata1 = &device});
    while (!device) wgpuInstanceProcessEvents(bt.instance);
    queue = wgpuDeviceGetQueue(device);
    Bt b = {.instance = bt.instance, .adapter = bt.adapter, .device = device, .queue = queue};
    WGPUShaderModule m = bt_shader(&b, "destroy", "@group(0) @binding(0) var<storage, read_write> b: array<u32>;\n@group(0) @binding(1) var t: texture_2d<f32>;\n"
        "@compute @workgroup_size(64) fn cs(@builtin(local_invocation_index) i: u32) { b[i] += i + u32(textureLoad(t, vec2u(i % 16u, 0u), 0).a); }\n");
    pipeline = bt_compute(&b, "destroy", m, "cs", NULL);
    layout = wgpuComputePipelineGetBindGroupLayout(pipeline, 0);
    for (int i = 0; i < SLOTS; i++) slots[i] = make();
    pthread_t poller, t[WORKERS];
    pthread_create(&poller, NULL, poll_thread, NULL);
    for (uintptr_t i = 0; i < WORKERS; i++) pthread_create(&t[i], NULL, work, (void *)i);
    for (int i = 0; i < WORKERS; i++) pthread_join(t[i], NULL);
    atomic_store(&stop, true);
    pthread_join(poller, NULL);
    for (int i = 0; i < SLOTS; i++) drop(slots[i]);
    wgpuDevicePoll(device, true, NULL);

    /* The device must still give right answers. */
    Slot s = make();
    WGPUTextureView v = wgpuTextureCreateView(s.tex, NULL);
    uint32_t in[N];
    for (uint32_t i = 0; i < N; i++) in[i] = i * 3;
    wgpuQueueWriteBuffer(queue, s.data, 0, in, sizeof in);
    WGPUBindGroup g = wgpuDeviceCreateBindGroup(device, &(WGPUBindGroupDescriptor){.layout = layout, .entryCount = 2, .entries = (WGPUBindGroupEntry[]){{.binding = 0, .buffer = s.data, .size = WGPU_WHOLE_SIZE}, {.binding = 1, .textureView = v}}});
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(device, NULL);
    WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
    wgpuComputePassEncoderSetPipeline(c, pipeline);
    wgpuComputePassEncoderSetBindGroup(c, 0, g, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(c, 1, 1, 1);
    wgpuComputePassEncoderEnd(c);
    wgpuComputePassEncoderRelease(c);
    bt_submit(&b, e);
    uint32_t *got = bt_read_buffer(&b, s.data, 0, sizeof in);
    int wrong = 0;
    for (uint32_t i = 0; i < N; i++) wrong += got[i] != i * 4;
    free(got);
    wgpuBindGroupRelease(g); wgpuTextureViewRelease(v); drop(s);
    printf("other errors %d, map callbacks %s, wrong %d\n", other_errors, callbacks == maps && !bad_maps ? "all" : "NOT ALL", wrong);
    bool bad = other_errors || callbacks != maps || bad_maps || wrong;
    wgpuComputePipelineRelease(pipeline); wgpuBindGroupLayoutRelease(layout); wgpuShaderModuleRelease(m);
    wgpuQueueRelease(queue); wgpuDeviceRelease(device);
    wgpuQueueRelease(bt.queue); wgpuDeviceRelease(bt.device); wgpuAdapterRelease(bt.adapter); wgpuInstanceRelease(bt.instance);
    return bad;
}
