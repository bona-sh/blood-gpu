/* Threads create, record and submit on one device and share a pipeline, a texture and bind groups. Nobody but one
 * more thread polls; it runs the map callbacks of all others. One thread finishes and submits what another recorded. */
#include "../common/bt.h"
#include <pthread.h>
#include <stdatomic.h>
#include <unistd.h>

enum { WORKERS = 5, ROUNDS = 60, N = 256, SIDE = 16 };
static Bt bt;
static WGPUComputePipeline sum;
static WGPURenderPipeline fill;
static WGPUTexture target;
static WGPUBuffer factor;
static WGPUBindGroupLayout layout;
static atomic_bool stop;
static atomic_int wrong, mapped, handed_over;

static const char WGSL[] =
    "@group(0) @binding(0) var<uniform> k: u32;\n@group(0) @binding(1) var<storage, read_write> b: array<u32>;\n"
    "@compute @workgroup_size(64) fn cs(@builtin(global_invocation_id) i: vec3u) { b[i.x] = b[i.x] * k + i.x; }\n"
    "@vertex fn vs(@builtin(vertex_index) i: u32, @builtin(instance_index) n: u32) -> @builtin(position) vec4f { return vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, f32(n) / 256.0, 1.0); }\n"
    "@fragment fn fs(@builtin(position) p: vec4f) -> @location(0) vec4f { return vec4f(p.z, 0.0, 1.0, 1.0); }\n";

typedef struct { atomic_int done; } Mapping;
static void on_map(WGPUMapAsyncStatus s, WGPUStringView m, void *u1, void *u2) {
    (void)m; (void)u2;
    atomic_store(&((Mapping *)u1)->done, s == WGPUMapAsyncStatus_Success ? 1 : 2);
}
static void *poll_thread(void *arg) {
    (void)arg;
    while (!atomic_load(&stop)) { wgpuDevicePoll(bt.device, false, NULL); wgpuInstanceProcessEvents(bt.instance); usleep(50); }
    return NULL;
}

/* One command buffer passed from the threads that record to the one that submits. */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static WGPUCommandEncoder box;
static uint64_t given, taken;
static void hand_over(WGPUCommandEncoder e) {
    pthread_mutex_lock(&lock);
    while (box) pthread_cond_wait(&changed, &lock);
    box = e;
    uint64_t mine = ++given;
    pthread_cond_broadcast(&changed);
    while (taken < mine) pthread_cond_wait(&changed, &lock);
    pthread_mutex_unlock(&lock);
}
static void *submit_thread(void *arg) {
    (void)arg;
    pthread_mutex_lock(&lock);
    for (;;) {
        while (!box && !atomic_load(&stop)) pthread_cond_wait(&changed, &lock);
        if (!box) break;
        bt_submit(&bt, box);
        box = NULL;
        taken++;
        atomic_fetch_add(&handed_over, 1);
        pthread_cond_broadcast(&changed);
    }
    pthread_mutex_unlock(&lock);
    return NULL;
}

static void *work(void *arg) {
    uint32_t id = (uint32_t)(uintptr_t)arg, start[N];
    for (uint32_t r = 0; r < ROUNDS; r++) {
        for (uint32_t i = 0; i < N; i++) start[i] = i * 3 + r + id * 1000;
        WGPUBuffer data = wgpuDeviceCreateBuffer(bt.device, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst, .size = sizeof start, .mappedAtCreation = r % 2});
        if (r % 2) { memcpy(wgpuBufferGetMappedRange(data, 0, sizeof start), start, sizeof start); wgpuBufferUnmap(data); }
        else wgpuQueueWriteBuffer(bt.queue, data, 0, start, sizeof start);
        uint32_t texels = SIDE * SIDE * 4, size = sizeof start + 256 * SIDE;
        WGPUBuffer back = bt_buffer(&bt, "back", size, WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, NULL);
        WGPUBindGroup g = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = layout, .entryCount = 2,
            .entries = (WGPUBindGroupEntry[]){{.binding = 0, .buffer = factor, .size = 4}, {.binding = 1, .buffer = data, .size = WGPU_WHOLE_SIZE}}});
        WGPUTextureView v = wgpuTextureCreateView(target, &(WGPUTextureViewDescriptor){.format = WGPUTextureFormat_RGBA8Unorm, .dimension = WGPUTextureViewDimension_2D, .baseArrayLayer = id, .arrayLayerCount = 1, .mipLevelCount = 1, .aspect = WGPUTextureAspect_All});

        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
        wgpuComputePassEncoderSetPipeline(c, sum);
        wgpuComputePassEncoderSetBindGroup(c, 0, g, 0, NULL);
        wgpuComputePassEncoderDispatchWorkgroups(c, N / 64, 1, 1);
        wgpuComputePassEncoderDispatchWorkgroups(c, N / 64, 1, 1);
        wgpuComputePassEncoderEnd(c);
        wgpuComputePassEncoderRelease(c);
        WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1,
            .colorAttachments = &(WGPURenderPassColorAttachment){.view = v, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store}});
        wgpuRenderPassEncoderSetPipeline(p, fill);
        wgpuRenderPassEncoderDraw(p, 3, 1, 0, r * WORKERS % 250 + id);
        wgpuRenderPassEncoderEnd(p);
        wgpuRenderPassEncoderRelease(p);
        wgpuCommandEncoderCopyBufferToBuffer(e, data, 0, back, 0, sizeof start);
        wgpuCommandEncoderCopyTextureToBuffer(e, &(WGPUTexelCopyTextureInfo){.texture = target, .origin = {0, 0, id}, .aspect = WGPUTextureAspect_All},
            &(WGPUTexelCopyBufferInfo){.buffer = back, .layout = {.offset = sizeof start, .bytesPerRow = 256, .rowsPerImage = SIDE}}, &(WGPUExtent3D){SIDE, SIDE, 1});
        /* All of it is still in use by the GPU, or not even submitted. */
        wgpuBindGroupRelease(g);
        wgpuTextureViewRelease(v);
        wgpuBufferRelease(data);
        if (r % 4 == 3) hand_over(e); else bt_submit(&bt, e);

        Mapping m = {0};
        wgpuBufferMapAsync(back, WGPUMapMode_Read, 0, size, (WGPUBufferMapCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_map, .userdata1 = &m});
        while (!atomic_load(&m.done)) usleep(20);
        const uint32_t *got = m.done == 1 ? wgpuBufferGetConstMappedRange(back, 0, size) : NULL;
        bool ok = got != NULL;
        for (uint32_t i = 0; ok && i < N; i++) ok = got[i] == (start[i] * 7 + i) * 7 + i;
        uint8_t red = (uint8_t)((float)(r * WORKERS % 250 + id) / 256.0f * 255.0f + 0.5f);
        for (uint32_t i = 0; ok && i < texels; i += 4) {
            const uint8_t *t = (const uint8_t *)got + sizeof start + i / 4 / SIDE * 256 + i / 4 % SIDE * 4;
            ok = t[0] == red && t[1] == 0 && t[2] == 255 && t[3] == 255;
        }
        if (ok) atomic_fetch_add(&mapped, 1); else atomic_fetch_add(&wrong, 1);
        if (got) wgpuBufferUnmap(back);
        wgpuBufferRelease(back);
    }
    return NULL;
}

int main(void) {
    alarm(60);
    bt = bt_open();
    WGPUShaderModule m = bt_shader(&bt, "threads", WGSL);
    sum = bt_compute(&bt, "sum", m, "cs", NULL);
    layout = wgpuComputePipelineGetBindGroupLayout(sum, 0);
    fill = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){.vertex = {.module = m, .entryPoint = bt_sv("vs")}, .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .multisample = {.count = 1, .mask = ~0u},
        .fragment = &(WGPUFragmentState){.module = m, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &(WGPUColorTargetState){.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All}}});
    uint32_t seven = 7;
    factor = bt_buffer(&bt, "factor", 4, WGPUBufferUsage_Uniform, &seven);
    target = bt_texture(&bt, "target", SIDE, SIDE, WORKERS, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    pthread_t poller, submitter, t[WORKERS];
    pthread_create(&poller, NULL, poll_thread, NULL);
    pthread_create(&submitter, NULL, submit_thread, NULL);
    for (uintptr_t i = 0; i < WORKERS; i++) pthread_create(&t[i], NULL, work, (void *)i);
    for (int i = 0; i < WORKERS; i++) pthread_join(t[i], NULL);
    pthread_mutex_lock(&lock);
    atomic_store(&stop, true);
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
    pthread_join(submitter, NULL);
    pthread_join(poller, NULL);
    printf("rounds right: %d wrong: %d submitted by another thread: %d errors: %d\n", mapped, wrong, handed_over, bt_errors());
    wgpuTextureRelease(target); wgpuBufferRelease(factor); wgpuBindGroupLayoutRelease(layout); wgpuRenderPipelineRelease(fill); wgpuComputePipelineRelease(sum); wgpuShaderModuleRelease(m);
    return wrong || bt_errors();
}
