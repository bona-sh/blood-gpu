/* As threads_destroy_while_used, for what a draw takes from buffers and query sets: vertices, indices, indirect
 * arguments, bundles that keep them, query results; and copies between textures and buffers.
 * (The official library ends the process when a command buffer with a destroyed object is submitted.) */
#include "../common/bt.h"
#include <pthread.h>
#include <stdatomic.h>
#include <unistd.h>

enum { WORKERS = 6, ROUNDS = 500, SLOTS = 3 };
static Bt bt, dev;
static WGPURenderPipeline pipeline;
static WGPUComputePipeline cs;
static atomic_bool stop;
static atomic_int other_errors;
typedef struct { WGPUBuffer vb, ib, args, ub; WGPUTexture tex; WGPUQuerySet qs; WGPURenderBundle bundle; WGPUBindGroup g; } Slot;
static Slot slots[SLOTS];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static void on_error(WGPUDevice const *d, WGPUErrorType t, WGPUStringView m, void *u1, void *u2) {
    (void)d; (void)u1; (void)u2;
    char text[1500];
    snprintf(text, sizeof text, "%.*s", (int)m.length, m.data);
    if (t == WGPUErrorType_Validation && (strstr(text, "destroyed") || strstr(text, "is invalid"))) return;
    if (atomic_fetch_add(&other_errors, 1) < 5) fprintf(stderr, "error %d: %s\n", (int)t, text);
}
static void on_device(WGPURequestDeviceStatus s, WGPUDevice d, WGPUStringView m, void *u1, void *u2) { (void)s; (void)m; (void)u2; *(WGPUDevice *)u1 = d; }

static Slot make(void) {
    static const float v[6] = {-1, -1, 3, -1, -1, 3};
    static const uint32_t i[3] = {0, 1, 2}, a[16] = {3, 1, 0, 0, 0, 0, 0, 0, 1, 1, 1}, u[4] = {0};
    Slot s = {bt_buffer(&dev, "vb", sizeof v, WGPUBufferUsage_Vertex, v), bt_buffer(&dev, "ib", sizeof i, WGPUBufferUsage_Index, i), bt_buffer(&dev, "args", sizeof a, WGPUBufferUsage_Indirect | WGPUBufferUsage_Storage, a),
        bt_buffer(&dev, "ub", 4096 + sizeof u, WGPUBufferUsage_Uniform | WGPUBufferUsage_QueryResolve | WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst, NULL),
        bt_texture(&dev, "tex", 16, 16, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst),
        wgpuDeviceCreateQuerySet(dev.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 2}), NULL, NULL};
    WGPUBindGroupLayout l = wgpuRenderPipelineGetBindGroupLayout(pipeline, 0);
    s.g = wgpuDeviceCreateBindGroup(dev.device, &(WGPUBindGroupDescriptor){.layout = l, .entryCount = 1, .entries = &(WGPUBindGroupEntry){.buffer = s.ub, .size = 16}});
    wgpuBindGroupLayoutRelease(l);
    WGPURenderBundleEncoder b = wgpuDeviceCreateRenderBundleEncoder(dev.device, &(WGPURenderBundleEncoderDescriptor){.colorFormatCount = 1, .colorFormats = (WGPUTextureFormat[]){WGPUTextureFormat_RGBA8Unorm}, .sampleCount = 1});
    wgpuRenderBundleEncoderSetPipeline(b, pipeline);
    wgpuRenderBundleEncoderSetBindGroup(b, 0, s.g, 0, NULL);
    wgpuRenderBundleEncoderSetVertexBuffer(b, 0, s.vb, 0, WGPU_WHOLE_SIZE);
    wgpuRenderBundleEncoderSetIndexBuffer(b, s.ib, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
    wgpuRenderBundleEncoderDrawIndexed(b, 3, 1, 0, 0, 0);
    wgpuRenderBundleEncoderDrawIndexedIndirect(b, s.args, 0);
    s.bundle = wgpuRenderBundleEncoderFinish(b, NULL);
    wgpuRenderBundleEncoderRelease(b);
    return s;
}
static void hold(Slot s) { wgpuBufferAddRef(s.vb); wgpuBufferAddRef(s.ib); wgpuBufferAddRef(s.args); wgpuBufferAddRef(s.ub); wgpuTextureAddRef(s.tex); wgpuQuerySetAddRef(s.qs); wgpuRenderBundleAddRef(s.bundle); wgpuBindGroupAddRef(s.g); }
static void drop(Slot s) { wgpuBufferRelease(s.vb); wgpuBufferRelease(s.ib); wgpuBufferRelease(s.args); wgpuBufferRelease(s.ub); wgpuTextureRelease(s.tex); wgpuQuerySetRelease(s.qs); wgpuRenderBundleRelease(s.bundle); wgpuBindGroupRelease(s.g); }

static void record(Slot s, uint32_t how, bool submit) {
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(dev.device, NULL);
    WGPUTextureView v = wgpuTextureCreateView(s.tex, NULL);
    WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .occlusionQuerySet = how & 1 ? s.qs : NULL,
        .colorAttachments = &(WGPURenderPassColorAttachment){.view = v, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = how & 2 ? WGPULoadOp_Clear : WGPULoadOp_Load, .storeOp = WGPUStoreOp_Store}});
    if (how & 4) wgpuRenderPassEncoderExecuteBundles(p, 1, &s.bundle);
    wgpuRenderPassEncoderSetPipeline(p, pipeline);
    wgpuRenderPassEncoderSetBindGroup(p, 0, s.g, 0, NULL);
    wgpuRenderPassEncoderSetVertexBuffer(p, 0, s.vb, 0, WGPU_WHOLE_SIZE);
    if (how & 1) wgpuRenderPassEncoderBeginOcclusionQuery(p, 1);
    wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0);
    if (how & 1) wgpuRenderPassEncoderEndOcclusionQuery(p);
    wgpuRenderPassEncoderSetIndexBuffer(p, s.ib, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
    wgpuRenderPassEncoderDrawIndexed(p, 3, 1, 0, 0, 0);
    wgpuRenderPassEncoderDrawIndirect(p, s.args, 0);
    if (how & 8) wgpuRenderPassEncoderMultiDrawIndexedIndirect(p, s.args, 0, 1);
    wgpuRenderPassEncoderEnd(p);
    wgpuRenderPassEncoderRelease(p);
    if (how & 1) wgpuCommandEncoderResolveQuerySet(e, s.qs, 0, 2, s.ub, 256);
    if (how & 16) {
        WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
        wgpuComputePassEncoderSetPipeline(c, cs);
        wgpuComputePassEncoderDispatchWorkgroupsIndirect(c, s.args, 32);
        wgpuComputePassEncoderEnd(c);
        wgpuComputePassEncoderRelease(c);
    }
    wgpuCommandEncoderCopyTextureToBuffer(e, &(WGPUTexelCopyTextureInfo){.texture = s.tex, .aspect = WGPUTextureAspect_All}, &(WGPUTexelCopyBufferInfo){.buffer = s.ub, .layout = {.offset = 512, .bytesPerRow = 256, .rowsPerImage = 8}}, &(WGPUExtent3D){16, 8, 1});
    wgpuCommandEncoderClearBuffer(e, s.ub, 0, 16);
    if (submit) {
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
        usleep(how & 32 ? 30 : 0);
        wgpuQueueSubmit(dev.queue, 1, &cb);
        wgpuCommandBufferRelease(cb);
    }
    wgpuCommandEncoderRelease(e);
    wgpuTextureViewRelease(v);
}
static void *poll_thread(void *arg) { while (!atomic_load(&stop)) { wgpuDevicePoll(dev.device, false, NULL); usleep(20); } return arg; }
static void *work(void *arg) {
    uint32_t seed = (uint32_t)(uintptr_t)arg * 7919 + 11;
    for (int r = 0; r < ROUNDS; r++) {
        uint32_t k = bt_rand(&seed) % SLOTS, how = bt_rand(&seed);
        pthread_mutex_lock(&lock);
        Slot s = slots[k];
        hold(s);
        pthread_mutex_unlock(&lock);
        if (how % 5 == 0) {
            how /= 5;
            if (how & 1) wgpuBufferDestroy(s.vb);
            if (how & 2) wgpuBufferDestroy(s.ib);
            if (how & 4) wgpuBufferDestroy(s.args);
            if (how & 8) wgpuQuerySetDestroy(s.qs);
            if (how & 16) wgpuBufferDestroy(s.ub);
            if (how & 32) wgpuTextureDestroy(s.tex);
            record(s, how >> 6, true);
            Slot n = make();
            pthread_mutex_lock(&lock);
            Slot old = slots[k];
            slots[k] = n;
            pthread_mutex_unlock(&lock);
            drop(old);
        } else record(s, how, r % 7);
        drop(s);
    }
    return NULL;
}

int main(void) {
    alarm(100);
    bt = bt_open();
    WGPUDevice d = NULL;
    wgpuAdapterRequestDevice(bt.adapter, &(WGPUDeviceDescriptor){.uncapturedErrorCallbackInfo = {.callback = on_error}}, (WGPURequestDeviceCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_device, .userdata1 = &d});
    while (!d) wgpuInstanceProcessEvents(bt.instance);
    dev = (Bt){.instance = bt.instance, .adapter = bt.adapter, .device = d, .queue = wgpuDeviceGetQueue(d)};
    WGPUShaderModule m = bt_shader(&dev, "m", "@group(0) @binding(0) var<uniform> u: vec4u;\n@vertex fn vs(@location(0) p: vec2f) -> @builtin(position) vec4f { return vec4f(p, f32(u.x) * 1e-9, 1.0); }\n"
        "@fragment fn fs() -> @location(0) vec4f { return vec4f(1.0, 0.0, 0.2, 1.0); }\n@compute @workgroup_size(1) fn cs() { }\n");
    pipeline = wgpuDeviceCreateRenderPipeline(d, &(WGPURenderPipelineDescriptor){.vertex = {.module = m, .entryPoint = bt_sv("vs"), .bufferCount = 1, .buffers = &(WGPUVertexBufferLayout){.arrayStride = 8, .stepMode = WGPUVertexStepMode_Vertex, .attributeCount = 1, .attributes = &(WGPUVertexAttribute){.format = WGPUVertexFormat_Float32x2}}},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .multisample = {.count = 1, .mask = ~0u}, .fragment = &(WGPUFragmentState){.module = m, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &(WGPUColorTargetState){.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All}}});
    cs = bt_compute(&dev, "cs", m, "cs", NULL);
    for (int i = 0; i < SLOTS; i++) slots[i] = make();
    pthread_t poller, t[WORKERS];
    pthread_create(&poller, NULL, poll_thread, NULL);
    for (uintptr_t i = 0; i < WORKERS; i++) pthread_create(&t[i], NULL, work, (void *)i);
    for (int i = 0; i < WORKERS; i++) pthread_join(t[i], NULL);
    atomic_store(&stop, true);
    pthread_join(poller, NULL);
    for (int i = 0; i < SLOTS; i++) drop(slots[i]);
    /* The device must still draw. */
    Slot s = make();
    record(s, 1 | 2 | 8 | 16, true);
    uint8_t *px = bt_read_texture(&dev, s.tex, 16, 16, 4);
    int wrong = 0;
    for (int i = 0; i < 1024; i += 4) wrong += px[i] != 255 || px[i + 1] || px[i + 2] != 51 || px[i + 3] != 255;
    free(px);
    uint64_t *q = bt_read_buffer(&dev, s.ub, 256, 16);
    printf("other errors %d, wrong pixels %d, samples %s\n", other_errors, wrong, q[0] == 0 && q[1] ? "right" : "WRONG");
    bool bad = other_errors || wrong || q[0] || !q[1];
    free(q);
    drop(s);
    wgpuShaderModuleRelease(m); wgpuRenderPipelineRelease(pipeline); wgpuComputePipelineRelease(cs);
    wgpuQueueRelease(dev.queue); wgpuDeviceRelease(d);
    wgpuQueueRelease(bt.queue); wgpuDeviceRelease(bt.device); wgpuAdapterRelease(bt.adapter); wgpuInstanceRelease(bt.instance);
    return bad;
}
