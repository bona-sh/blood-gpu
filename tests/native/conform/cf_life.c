/* Object lifetime, threads, error scopes, use after destroy, device loss, work-done callbacks. */
#include "cf.h"
#include <pthread.h>
#include <stdatomic.h>
#include <unistd.h>

static void mapped(WGPUMapAsyncStatus s, WGPUStringView m, void *u1, void *u2) { (void)m; (void)u2; *(int *)u1 = (int)s; }

/* Everything a submission uses is released before it can have finished. */
static void release_after_submit(uint32_t i0) {
    (void)i0;
    enum { N = 1 << 16 };
    WGPUBuffer keep = cf_buf(N * 4, NULL);
    for (uint32_t round = 0; round < 8; round++) {
        uint32_t *v = malloc(N * 4);
        for (uint32_t i = 0; i < N; i++) v[i] = i + round;
        WGPUBuffer src = cf_buf(N * 4, v), mid = cf_buf(N * 4, NULL);
        free(v);
        WGPUTexture t = cf_tex(1, 1, 1, 1, WGPUTextureFormat_R32Uint, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst);
        uint32_t k = 5 + round;
        cf_write(t, 0, 0, 0, 0, 0, &k, 4, 1, 1, 1, 1);
        WGPUTextureView tv = wgpuTextureCreateView(t, NULL);
        WGPUShaderModule m = bt_shader(&g, "r", "@group(0) @binding(0) var<storage, read> a: array<u32>;\n@group(0) @binding(1) var<storage, read_write> b: array<u32>;\n@group(0) @binding(2) var t: texture_2d<u32>;\n"
            "@compute @workgroup_size(64) fn main(@builtin(global_invocation_id) i: vec3u) { var x = a[i.x]; for (var k = 0u; k < 64u; k++) { x = x * 3u + textureLoad(t, vec2u(0), 0).r; } b[i.x] = x; }\n");
        WGPUComputePipeline p = bt_compute(&g, "r", m, "main", NULL);
        WGPUBindGroupLayout l = wgpuComputePipelineGetBindGroupLayout(p, 0);
        WGPUBindGroup bg = cf_group(l, (WGPUBindGroupEntry[]){CF_BIND_BUF(0, src), CF_BIND_BUF(1, mid), CF_BIND_VIEW(2, tv)}, 3);
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
        WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
        wgpuComputePassEncoderSetPipeline(c, p);
        wgpuComputePassEncoderSetBindGroup(c, 0, bg, 0, NULL);
        if (round % 2) { wgpuBindGroupRelease(bg); wgpuComputePipelineRelease(p); wgpuBufferRelease(src); wgpuTextureViewRelease(tv); }     /* even while still recording */
        wgpuComputePassEncoderDispatchWorkgroups(c, N / 64, 1, 1);
        wgpuComputePassEncoderEnd(c);
        wgpuComputePassEncoderRelease(c);
        wgpuCommandEncoderCopyBufferToBuffer(e, mid, 0, keep, round * N / 2, N / 2);
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
        wgpuCommandEncoderRelease(e);
        wgpuQueueSubmit(g.queue, 1, &cb);
        wgpuCommandBufferRelease(cb);
        if (!(round % 2)) { wgpuBindGroupRelease(bg); wgpuComputePipelineRelease(p); wgpuBufferRelease(src); wgpuTextureViewRelease(tv); }
        wgpuBufferRelease(mid); wgpuTextureRelease(t); wgpuShaderModuleRelease(m); wgpuBindGroupLayoutRelease(l);
    }
    uint32_t *got = bt_read_buffer(&g, keep, 0, N * 4), *want = malloc(N * 4);
    for (uint32_t r = 0; r < 8; r++) for (uint32_t i = 0; i < N / 8; i++) { uint32_t x = i + r; for (int k = 0; k < 64; k++) x = x * 3 + 5 + r; want[r * N / 8 + i] = x; }
    cf_expect(NULL, got, want, N * 4);
    free(got); free(want);
    wgpuBufferRelease(keep);
}
static void references(uint32_t i0) {
    (void)i0;
    uint32_t v = 1234;
    WGPUBuffer b = cf_buf(4, &v);
    for (int i = 0; i < 5; i++) wgpuBufferAddRef(b);
    for (int i = 0; i < 5; i++) wgpuBufferRelease(b);
    WGPUTexture t = cf_tex(2, 2, 1, 1, WGPUTextureFormat_R8Unorm, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc);
    WGPUTextureView tv = wgpuTextureCreateView(t, NULL);
    WGPUSampler s = cf_sampler(WGPUFilterMode_Nearest, 0, 0);
    WGPUShaderModule m = bt_shader(&g, "x", "@group(0) @binding(0) var<storage, read_write> b: u32;\n@compute @workgroup_size(1) fn main() { b += 1u; }\n");
    WGPUComputePipeline p = bt_compute(&g, "x", m, "main", NULL);
    WGPUBindGroupLayout l = wgpuComputePipelineGetBindGroupLayout(p, 0);
    WGPUBindGroup bg = cf_group(l, &(WGPUBindGroupEntry)CF_BIND_BUF(0, b), 1);
    WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(g.device, &(WGPUPipelineLayoutDescriptor){0});
    WGPUQuerySet q = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 1});
    WGPURenderPipeline rp = cf_pipe((CfPipe){.wgsl = CF_QUAD_WGSL CF_QUAD_FS, .vb = &cf_quad_layout, .nvb = 1});
    wgpuTextureAddRef(t); wgpuTextureRelease(t);
    wgpuTextureViewAddRef(tv); wgpuTextureViewRelease(tv);
    wgpuSamplerAddRef(s); wgpuSamplerRelease(s);
    wgpuShaderModuleAddRef(m); wgpuShaderModuleRelease(m);
    wgpuComputePipelineAddRef(p); wgpuComputePipelineRelease(p);
    wgpuRenderPipelineAddRef(rp); wgpuRenderPipelineRelease(rp);
    wgpuBindGroupLayoutAddRef(l); wgpuBindGroupLayoutRelease(l);
    wgpuBindGroupAddRef(bg); wgpuBindGroupRelease(bg);
    wgpuPipelineLayoutAddRef(pl); wgpuPipelineLayoutRelease(pl);
    wgpuQuerySetAddRef(q); wgpuQuerySetRelease(q);
    wgpuDeviceAddRef(g.device); wgpuDeviceRelease(g.device);
    wgpuQueueAddRef(g.queue); wgpuQueueRelease(g.queue);
    wgpuAdapterAddRef(g.adapter); wgpuAdapterRelease(g.adapter);
    wgpuInstanceAddRef(g.instance); wgpuInstanceRelease(g.instance);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    wgpuCommandEncoderAddRef(e); wgpuCommandEncoderRelease(e);
    CfTarget rt = cf_target(1, 1, WGPUTextureFormat_RGBA8Unorm, 1, 0);
    WGPURenderBundleEncoder be = wgpuDeviceCreateRenderBundleEncoder(g.device, &(WGPURenderBundleEncoderDescriptor){.colorFormatCount = 1, .colorFormats = &rt.format, .sampleCount = 1});
    wgpuRenderBundleEncoderAddRef(be); wgpuRenderBundleEncoderRelease(be);
    WGPURenderBundle rb = wgpuRenderBundleEncoderFinish(be, NULL);
    wgpuRenderBundleEncoderRelease(be);
    wgpuRenderBundleAddRef(rb); wgpuRenderBundleRelease(rb);
    rt.enc = e;
    WGPURenderPassEncoder r = cf_begin(&rt);
    rt.enc = NULL;
    wgpuRenderPassEncoderAddRef(r); wgpuRenderPassEncoderRelease(r);
    wgpuRenderPassEncoderExecuteBundles(r, 1, &rb);
    wgpuRenderBundleRelease(rb);
    wgpuRenderPassEncoderEnd(r);
    wgpuRenderPassEncoderRelease(r);
    cf_target_free(&rt);
    WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
    wgpuComputePassEncoderAddRef(c); wgpuComputePassEncoderRelease(c);
    wgpuComputePassEncoderSetPipeline(c, p);
    wgpuComputePassEncoderSetBindGroup(c, 0, bg, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(c, 1, 1, 1);
    wgpuComputePassEncoderEnd(c);
    wgpuComputePassEncoderRelease(c);
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
    wgpuCommandBufferAddRef(cb); wgpuCommandBufferRelease(cb);
    wgpuCommandEncoderRelease(e);
    wgpuQueueSubmit(g.queue, 1, &cb);
    wgpuCommandBufferRelease(cb);
    uint32_t *back = bt_read_buffer(&g, b, 0, 4);
    cf_out(NULL, "%u", *back);
    free(back);
    WGPUQueue q2 = wgpuDeviceGetQueue(g.device);
    cf_out("same-queue", "%d", q2 == g.queue);
    wgpuQueueRelease(q2);
    wgpuBufferRelease(b); wgpuTextureViewRelease(tv); wgpuTextureRelease(t); wgpuSamplerRelease(s); wgpuShaderModuleRelease(m); wgpuComputePipelineRelease(p); wgpuRenderPipelineRelease(rp);
    wgpuBindGroupLayoutRelease(l); wgpuBindGroupRelease(bg); wgpuPipelineLayoutRelease(pl); wgpuQuerySetRelease(q);
}
/* A child object keeps working after everything it came from is released. */
static void parents_released(uint32_t i0) {
    (void)i0;
    WGPUDevice d = cf_open_device(false);
    WGPUQueue q = wgpuDeviceGetQueue(d);
    WGPUTexture t = wgpuDeviceCreateTexture(d, &(WGPUTextureDescriptor){.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc, .dimension = WGPUTextureDimension_2D, .size = {2, 1, 1}, .format = WGPUTextureFormat_RGBA8Unorm, .mipLevelCount = 1, .sampleCount = 1});
    WGPUTextureView v = wgpuTextureCreateView(t, NULL);
    WGPUBuffer b = wgpuDeviceCreateBuffer(d, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead, .size = 256});
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(d, NULL);
    wgpuDeviceRelease(d);
    WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &(WGPURenderPassColorAttachment){.view = v, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0.2, 0.4, 0.6, 1}}});
    wgpuTextureViewRelease(v);
    wgpuRenderPassEncoderEnd(p);
    wgpuRenderPassEncoderRelease(p);
    wgpuCommandEncoderCopyTextureToBuffer(e, &(WGPUTexelCopyTextureInfo){.texture = t, .aspect = WGPUTextureAspect_All}, &(WGPUTexelCopyBufferInfo){.buffer = b, .layout = {.bytesPerRow = 256, .rowsPerImage = 1}}, &(WGPUExtent3D){2, 1, 1});
    wgpuTextureRelease(t);
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
    wgpuCommandEncoderRelease(e);
    wgpuQueueSubmit(q, 1, &cb);
    wgpuCommandBufferRelease(cb);
    int done = 0;
    wgpuBufferMapAsync(b, WGPUMapMode_Read, 0, 256, (WGPUBufferMapCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = mapped, .userdata1 = &done});
    for (int i = 0; !done && i < 3000; i++) { wgpuInstanceProcessEvents(g.instance); usleep(1000); }
    cf_out("map", "%d", done);
    if (done == 1) cf_hex(NULL, wgpuBufferGetConstMappedRange(b, 0, 8), 8);
    wgpuBufferRelease(b);
    wgpuQueueRelease(q);
}

/* ---- Threads ---- */
enum { THREADS = 6, ROUNDS = 40 };
static WGPUBuffer g_sum;
static WGPUComputePipeline g_pipe;
static atomic_int g_wrong;
static void *worker(void *arg) {
    uint32_t id = (uint32_t)(uintptr_t)arg;
    WGPUBindGroupLayout l = wgpuComputePipelineGetBindGroupLayout(g_pipe, 0);
    char src[300];
    for (uint32_t r = 0; r < ROUNDS; r++) {
        uint32_t v[16];
        for (uint32_t i = 0; i < 16; i++) v[i] = id * 1000 + r + i;
        WGPUBuffer in = cf_buf(sizeof v, v);
        WGPUComputePipeline mine = NULL;
        if (r % 8 == 0) {                        /* shaders and pipelines too, not only buffers */
            snprintf(src, sizeof src, "@group(0) @binding(0) var<storage, read> a: array<u32, 16>;\n@group(0) @binding(1) var<storage, read_write> b: array<u32>;\n@compute @workgroup_size(16) fn main(@builtin(local_invocation_index) i: u32) { b[i + %uu] += a[i] + %uu; }\n", id * 64, r);
            WGPUShaderModule m = bt_shader(&g, "t", src);
            mine = bt_compute(&g, "t", m, "main", NULL);
            wgpuShaderModuleRelease(m);
        }
        WGPUBindGroupLayout ml = mine ? wgpuComputePipelineGetBindGroupLayout(mine, 0) : NULL;
        WGPUBindGroup bg = cf_group(ml ? ml : l, (WGPUBindGroupEntry[]){CF_BIND_BUF(0, in), {.binding = 1, .buffer = g_sum, .size = WGPU_WHOLE_SIZE}}, 2);
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
        WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
        wgpuComputePassEncoderSetPipeline(c, mine ? mine : g_pipe);
        wgpuComputePassEncoderSetBindGroup(c, 0, bg, 0, NULL);
        wgpuComputePassEncoderDispatchWorkgroups(c, 1, 1, 1);
        wgpuComputePassEncoderEnd(c);
        wgpuComputePassEncoderRelease(c);
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
        wgpuCommandEncoderRelease(e);
        wgpuQueueSubmit(g.queue, 1, &cb);
        wgpuCommandBufferRelease(cb);
        if (r % 5 == 0) wgpuDevicePoll(g.device, r % 10 == 0, NULL);
        if (r % 13 == 0) {
            /* A private readback while the others go on submitting. */
            uint32_t *back = bt_read_buffer(&g, in, 0, sizeof v);
            if (memcmp(back, v, sizeof v)) g_wrong++;
            free(back);
        }
        wgpuBindGroupRelease(bg); wgpuBufferRelease(in);
        if (mine) { wgpuComputePipelineRelease(mine); wgpuBindGroupLayoutRelease(ml); }
    }
    wgpuBindGroupLayoutRelease(l);
    return NULL;
}
static void threads(uint32_t i0) {
    (void)i0;
    g_sum = cf_buf(THREADS * 64 * 4, NULL);
    /* Every thread uses the shared pipeline to add into a common part, and its own ones for its own part. */
    WGPUShaderModule m = bt_shader(&g, "sum", "@group(0) @binding(0) var<storage, read> a: array<u32, 16>;\n@group(0) @binding(1) var<storage, read_write> b: array<u32>;\n@compute @workgroup_size(16) fn main(@builtin(local_invocation_index) i: u32) { b[i + 32u] += a[i]; }\n");
    g_pipe = bt_compute(&g, "sum", m, "main", NULL);
    g_wrong = 0;
    pthread_t t[THREADS];
    for (uintptr_t i = 0; i < THREADS; i++) pthread_create(&t[i], NULL, worker, (void *)i);
    for (int i = 0; i < THREADS; i++) pthread_join(t[i], NULL);
    uint32_t want[THREADS * 64] = {0}, *got = bt_read_buffer(&g, g_sum, 0, sizeof want);
    for (uint32_t id = 0; id < THREADS; id++) for (uint32_t r = 0; r < ROUNDS; r++) for (uint32_t i = 0; i < 16; i++) want[r % 8 == 0 ? id * 64 + i : 32 + i] += id * 1000 + r + i + (r % 8 == 0 ? r : 0);
    cf_expect(NULL, got, want, sizeof want);
    cf_out("private-readbacks", g_wrong ? "WRONG" : "ok");
    free(got);
    wgpuComputePipelineRelease(g_pipe); wgpuShaderModuleRelease(m); wgpuBufferRelease(g_sum);
}
/* One encoder per thread recorded at the same time, submitted together in a fixed order. */
typedef struct { WGPUCommandBuffer cb; WGPUTextureView v; uint32_t id; WGPURenderPipeline p; WGPUBuffer q; } Rec;
static void *recorder(void *arg) {
    Rec *r = arg;
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &(WGPURenderPassColorAttachment){.view = r->v, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = r->id ? WGPULoadOp_Load : WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store}});
    wgpuRenderPassEncoderSetPipeline(p, r->p);
    wgpuRenderPassEncoderSetVertexBuffer(p, 0, r->q, r->id * sizeof(CfQuad), sizeof(CfQuad));
    for (int i = 0; i < 100; i++) wgpuRenderPassEncoderDraw(p, 6, 1, 0, 0);
    wgpuRenderPassEncoderEnd(p);
    wgpuRenderPassEncoderRelease(p);
    r->cb = wgpuCommandEncoderFinish(e, NULL);
    wgpuCommandEncoderRelease(e);
    return NULL;
}
static void record_threads(uint32_t i0) {
    (void)i0;
    CfTarget t = cf_target(8, 1, WGPUTextureFormat_RGBA8Unorm, 1, 0);
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = CF_QUAD_WGSL CF_QUAD_FS, .vb = &cf_quad_layout, .nvb = 1});
    CfQuad q[THREADS];
    for (int i = 0; i < THREADS; i++) q[i] = (CfQuad){(float)i / 4 - 1, 1, 1, -1, 0.5f, {(float)(i + 1) / 10, 0, 0, 1}};
    WGPUBuffer b = cf_buf(sizeof q, q);
    Rec r[THREADS];
    pthread_t th[THREADS];
    for (uint32_t i = 0; i < THREADS; i++) { r[i] = (Rec){.v = t.cview, .id = i, .p = p, .q = b}; pthread_create(&th[i], NULL, recorder, &r[i]); }
    WGPUCommandBuffer cb[THREADS];
    for (int i = 0; i < THREADS; i++) { pthread_join(th[i], NULL); cb[i] = r[i].cb; }
    wgpuQueueSubmit(g.queue, THREADS, cb);
    for (int i = 0; i < THREADS; i++) wgpuCommandBufferRelease(cb[i]);
    uint8_t *px = cf_pixels(&t, 4);
    cf_hex(NULL, px, 32);
    free(px);
    wgpuBufferRelease(b); wgpuRenderPipelineRelease(p);
    cf_target_free(&t);
}

/* ---- Error scopes ---- */
static int g_popped, g_quiet;
static void popped(WGPUPopErrorScopeStatus s, WGPUErrorType t, WGPUStringView m, void *u1, void *u2) {
    (void)u2;
    static const char *const T[] = {"?", "no error", "validation", "out of memory", "internal", "unknown"};
    if (g_quiet) g_quiet = t == WGPUErrorType_NoError ? g_quiet : -1;
    else cf_out(u1, "status %d, %s%s", (int)s, T[(int)t < 6 ? t : 0], m.length && m.length != WGPU_STRLEN ? ", with a message" : "");
    g_popped++;
}
static void pop(const char *sub) {
    int before = g_popped;
    wgpuDevicePopErrorScope(g.device, (WGPUPopErrorScopeCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = popped, .userdata1 = (void *)sub});
    bool now = g_popped > before;
    for (int i = 0; g_popped == before && i < 500; i++) { wgpuInstanceProcessEvents(g.instance); usleep(1000); }
    if (!now) cf_out(sub, g_popped > before ? "came later" : "never came");
}
static void bad_buffer(void) { WGPUBuffer b = wgpuDeviceCreateBuffer(g.device, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_None, .size = 4}); if (b) wgpuBufferRelease(b); }
static void too_big_buffer(void) { WGPUBuffer b = wgpuDeviceCreateBuffer(g.device, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_Storage, .size = 1ull << 60}); if (b) wgpuBufferRelease(b); }
static void bad_shader(void) { WGPUShaderModule m = bt_shader(&g, "bad", "fn f( {"); if (m) wgpuShaderModuleRelease(m); }
static void scopes(uint32_t n) {
    static const char *const NAME[] = {"clean", "caught", "first-of-two", "nested", "wrong-filter", "outer-catches", "deep", "after-pop", "pop-order", "too-big", "bad-shader"};
    cf_name("scopes/%s", NAME[n]);
    wgpuDevicePushErrorScope(g.device, WGPUErrorFilter_Validation);
    switch (n) {
    case 0: break;
    case 1: bad_buffer(); break;
    case 2: bad_buffer(); bad_shader(); break;
    case 3: wgpuDevicePushErrorScope(g.device, WGPUErrorFilter_Validation); bad_buffer(); pop("inner"); break;
    case 4: wgpuDevicePushErrorScope(g.device, WGPUErrorFilter_OutOfMemory); bad_buffer(); pop("inner"); break;
    case 5: wgpuDevicePushErrorScope(g.device, WGPUErrorFilter_Validation); pop("inner"); bad_buffer(); break;
    case 6: for (int i = 0; i < 50; i++) wgpuDevicePushErrorScope(g.device, i % 2 ? WGPUErrorFilter_Validation : WGPUErrorFilter_OutOfMemory); bad_buffer(); pop("50"); g_quiet = 1; for (int i = 0; i < 48; i++) wgpuDevicePopErrorScope(g.device, (WGPUPopErrorScopeCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous, .callback = popped}); cf_out("49-to-2", "%s", g_quiet > 0 ? "no error" : "WRONG"); g_quiet = 0; pop("1"); break;
    case 7: pop("empty"); bad_buffer(); cf_out("uncaptured", "%s", cf_errors()); return;
    case 8: wgpuDevicePushErrorScope(g.device, WGPUErrorFilter_Validation); bad_buffer(); pop("a"); bad_shader(); break;
    case 9: too_big_buffer(); break;
    case 10: bad_shader(); break;
    }
    pop("outer");
    cf_out("uncaptured", "%s", cf_errors());
}
static void *other_thread(void *u) { (void)u; bad_buffer(); return NULL; }
static void scope_thread(uint32_t i0) {
    (void)i0;
    wgpuDevicePushErrorScope(g.device, WGPUErrorFilter_Validation);
    pthread_t t;
    pthread_create(&t, NULL, other_thread, NULL);
    pthread_join(t, NULL);
    cf_out("uncaptured", "%s", cf_errors());
    pop("scope");
}

/* ---- Destroy, then use ---- */
static void destroyed(uint32_t n) {
    static const char *const NAME[] = {"buffer/write", "buffer/bind", "buffer/record-copy", "buffer/submit-bound", "buffer/submit-copy", "buffer/map", "buffer/destroy-twice", "buffer/getters", "buffer/unmap",
                                       "texture/view", "texture/write", "texture/submit", "texture/destroy-twice", "texture/getters", "query-set/submit", "query-set/destroy-twice", "query-set/record"};
    cf_name("destroyed/%s", NAME[n]);
    uint32_t v = 9;
    WGPUBuffer a = cf_buf(16, NULL), out = cf_buf(16, NULL);
    WGPUTexture t = cf_tex(4, 4, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst | WGPUTextureUsage_TextureBinding);
    WGPUQuerySet q = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 2});
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    if (n < 9 && n != 3 && n != 4) wgpuBufferDestroy(a);
    if ((n >= 9 && n < 14 && n != 11)) wgpuTextureDestroy(t);
    if (n > 14) wgpuQuerySetDestroy(q);
    switch (n) {
    case 0: wgpuQueueWriteBuffer(g.queue, a, 0, &v, 4); cf_out("call", "%s", cf_errors()); break;
    case 1: {
        WGPUBindGroupLayout l = wgpuDeviceCreateBindGroupLayout(g.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 1, .entries = &(WGPUBindGroupLayoutEntry){.binding = 0, .visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_Storage}}});
        WGPUBindGroup b = cf_group(l, &(WGPUBindGroupEntry)CF_BIND_BUF(0, a), 1);
        cf_out("call", "%s", cf_errors());
        wgpuBindGroupRelease(b); wgpuBindGroupLayoutRelease(l);
        break;
    }
    case 2: case 4:
        wgpuCommandEncoderCopyBufferToBuffer(e, a, 0, out, 0, 16);
        cf_out("call", "%s", cf_errors());
        break;
    case 3: {
        WGPUShaderModule m = bt_shader(&g, "d", "@group(0) @binding(0) var<storage, read_write> b: u32;\n@compute @workgroup_size(1) fn main() { b += 1u; }\n");
        WGPUComputePipeline p = bt_compute(&g, "d", m, "main", NULL);
        WGPUBindGroupLayout l = wgpuComputePipelineGetBindGroupLayout(p, 0);
        WGPUBindGroup b = cf_group(l, &(WGPUBindGroupEntry)CF_BIND_BUF(0, a), 1);
        WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
        wgpuComputePassEncoderSetPipeline(c, p);
        wgpuComputePassEncoderSetBindGroup(c, 0, b, 0, NULL);
        wgpuComputePassEncoderDispatchWorkgroups(c, 1, 1, 1);
        wgpuComputePassEncoderEnd(c);
        wgpuComputePassEncoderRelease(c);
        cf_out("call", "%s", cf_errors());
        break;
    }
    case 5: { int done = 0; WGPUBuffer b = wgpuDeviceCreateBuffer(g.device, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, .size = 16}); wgpuBufferDestroy(b); wgpuBufferMapAsync(b, WGPUMapMode_Read, 0, 16, (WGPUBufferMapCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous, .callback = mapped, .userdata1 = &done}); bt_wait(&g); cf_out("call", "%s, status %d", cf_errors(), done); wgpuBufferRelease(b); break; }
    case 6: wgpuBufferDestroy(a); cf_out("call", "%s", cf_errors()); break;
    case 7: cf_out("call", "%llu %llx", (unsigned long long)wgpuBufferGetSize(a), (unsigned long long)wgpuBufferGetUsage(a)); break;
    case 8: wgpuBufferUnmap(a); cf_out("call", "%s", cf_errors()); break;
    case 9: { WGPUTextureView w = wgpuTextureCreateView(t, NULL); cf_out("call", "%s", cf_errors()); if (w) wgpuTextureViewRelease(w); break; }
    case 10: cf_write(t, 0, 0, 0, 0, 0, &v, 4, 1, 1, 1, 1); cf_out("call", "%s", cf_errors()); break;
    case 11: wgpuCommandEncoderCopyTextureToBuffer(e, &(WGPUTexelCopyTextureInfo){.texture = t, .aspect = WGPUTextureAspect_All}, &(WGPUTexelCopyBufferInfo){.buffer = out, .layout = {.bytesPerRow = 256, .rowsPerImage = 1}}, &(WGPUExtent3D){4, 1, 1}); cf_out("call", "%s", cf_errors()); break;
    case 12: wgpuTextureDestroy(t); cf_out("call", "%s", cf_errors()); break;
    case 13: cf_out("call", "%ux%u, format %d", wgpuTextureGetWidth(t), wgpuTextureGetHeight(t), (int)wgpuTextureGetFormat(t)); break;
    case 14: case 16: wgpuCommandEncoderResolveQuerySet(e, q, 0, 2, out, 0); cf_out("call", "%s", cf_errors()); break;
    case 15: wgpuQuerySetDestroy(q); cf_out("call", "%s", cf_errors()); break;
    }
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
    const char *f = cf_errors();
    cf_out("finish", "%s", f);
    wgpuCommandEncoderRelease(e);
    if (strcmp(f, "none")) return;
    if (n == 3 || n == 4) wgpuBufferDestroy(a);
    if (n == 11) wgpuTextureDestroy(t);
    if (n == 14) wgpuQuerySetDestroy(q);
    wgpuQueueSubmit(g.queue, 1, &cb);
    cf_out("submit", "%s", cf_errors());
    wgpuCommandBufferRelease(cb);
    wgpuBufferRelease(a); wgpuBufferRelease(out); wgpuTextureRelease(t); wgpuQuerySetRelease(q);
}
/* Destroyed right after the submit that uses them: the work must still be done. */
static void destroy_after_submit(uint32_t i0) {
    (void)i0;
    uint32_t v[4] = {1, 2, 3, 4};
    WGPUBuffer a = cf_buf(16, v), out = cf_buf(16, NULL);
    WGPUTexture t = cf_tex(1, 1, 1, 1, WGPUTextureFormat_RGBA32Uint, WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPUTexelCopyTextureInfo ti = {.texture = t, .aspect = WGPUTextureAspect_All};
    wgpuCommandEncoderCopyBufferToTexture(e, &(WGPUTexelCopyBufferInfo){.buffer = a, .layout = {.bytesPerRow = 256, .rowsPerImage = 1}}, &ti, &(WGPUExtent3D){1, 1, 1});
    wgpuCommandEncoderCopyTextureToBuffer(e, &ti, &(WGPUTexelCopyBufferInfo){.buffer = out, .layout = {.bytesPerRow = 256, .rowsPerImage = 1}}, &(WGPUExtent3D){1, 1, 1});
    bt_submit(&g, e);
    wgpuBufferDestroy(a);
    wgpuTextureDestroy(t);
    uint32_t *r = bt_read_buffer(&g, out, 0, 16);
    cf_expect(NULL, r, v, 16);
    free(r);
    wgpuBufferRelease(a); wgpuBufferRelease(out); wgpuTextureRelease(t);
}

/* ---- Work done and device loss ---- */
static void done(WGPUQueueWorkDoneStatus s, WGPUStringView m, void *u1, void *u2) { (void)m; *(int *)u1 = (int)s; if (u2) ++*(int *)u2; }
static void work_done(uint32_t n) {
    static const char *const NAME[] = {"nothing-submitted", "after-work", "several"};
    cf_name("work-done/%s", NAME[n]);
    int st[3] = {0}, count = 0;
    WGPUQueueWorkDoneCallbackInfo cb = {.mode = WGPUCallbackMode_AllowProcessEvents, .callback = done, .userdata1 = &st[0], .userdata2 = &count};
    if (n) {
        WGPUBuffer a = cf_buf(1 << 24, NULL), b = cf_buf(1 << 24, NULL);
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
        for (int i = 0; i < 8; i++) wgpuCommandEncoderCopyBufferToBuffer(e, i % 2 ? a : b, 0, i % 2 ? b : a, 0, 1 << 24);
        bt_submit(&g, e);
        wgpuBufferRelease(a); wgpuBufferRelease(b);
    }
    wgpuQueueOnSubmittedWorkDone(g.queue, cb);
    if (n == 2) { cb.userdata1 = &st[1]; wgpuQueueOnSubmittedWorkDone(g.queue, cb); cb.userdata1 = &st[2]; wgpuQueueOnSubmittedWorkDone(g.queue, cb); }
    cf_out("before-poll", "%d", count);
    int want = n == 2 ? 3 : 1;
    for (int i = 0; count < want && i < 3000; i++) { wgpuInstanceProcessEvents(g.instance); usleep(500); }
    cf_out(NULL, "%d calls, status %d %d %d", count, st[0], st[1], st[2]);
}
typedef struct { int reason, calls; bool message, device; } Lost;
static void lost(WGPUDevice const *d, WGPUDeviceLostReason r, WGPUStringView m, void *u1, void *u2) { (void)u2; Lost *l = u1; l->reason = (int)r; l->calls++; l->message = m.data && m.length; l->device = d && *d; }
static void device_lost(uint32_t n) {
    static const char *const NAME[] = {"destroy", "release", "destroy-then-create", "destroy-then-submit", "destroy-then-write", "destroy-then-poll", "destroy-with-work", "destroy-twice", "destroy-then-scope", "destroy-then-getters"};
    cf_name("device/%s", NAME[n]);
    Lost l = {0};
    WGPUDevice d = cf_request((WGPUDeviceDescriptor){.deviceLostCallbackInfo = {.mode = WGPUCallbackMode_AllowSpontaneous, .callback = lost, .userdata1 = &l}});
    WGPUQueue q = wgpuDeviceGetQueue(d);
    WGPUBuffer b = wgpuDeviceCreateBuffer(d, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_CopySrc, .size = 1 << 20});
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(d, NULL);
    wgpuCommandEncoderClearBuffer(e, b, 0, 1 << 20);
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
    wgpuCommandEncoderRelease(e);
    int st = 0;
    if (n == 6) { wgpuQueueSubmit(q, 1, &cb); wgpuQueueOnSubmittedWorkDone(q, (WGPUQueueWorkDoneCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous, .callback = done, .userdata1 = &st}); }
    if (n != 1) wgpuDeviceDestroy(d);
    cf_out("destroy", "%s, %d calls, reason %d, message %d, device %d", cf_errors(), l.calls, l.reason, l.message, l.device);
    if (n == 2) { WGPUBuffer x = wgpuDeviceCreateBuffer(d, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_CopyDst, .size = 4}); cf_out("use", "%s, %s", x ? "an object" : "null", cf_errors()); if (x) wgpuBufferRelease(x); }
    if (n == 3) { wgpuQueueSubmit(q, 1, &cb); cf_out("use", "%s", cf_errors()); }
    if (n == 4) { uint32_t v = 1; wgpuQueueWriteBuffer(q, b, 0, &v, 4); cf_out("use", "%s", cf_errors()); }
    if (n == 5) { wgpuDevicePoll(d, true, NULL); cf_out("use", "%s", cf_errors()); }
    if (n == 6) { for (int i = 0; !st && i < 1000; i++) { wgpuDevicePoll(d, false, NULL); usleep(1000); } cf_out("use", "%s, work done status %d", cf_errors(), st); }
    if (n == 7) { wgpuDeviceDestroy(d); cf_out("use", "%s", cf_errors()); }
    if (n == 8) { wgpuDevicePushErrorScope(d, WGPUErrorFilter_Validation); WGPUBuffer x = wgpuDeviceCreateBuffer(d, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_CopyDst, .size = 4}); wgpuDevicePopErrorScope(d, (WGPUPopErrorScopeCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous, .callback = popped, .userdata1 = "use"}); if (x) wgpuBufferRelease(x); }
    if (n == 9) { WGPULimits lim = {0}; wgpuDeviceGetLimits(d, &lim); cf_out("use", "%u, %llu", lim.maxBindGroups, (unsigned long long)wgpuBufferGetSize(b)); }
    wgpuCommandBufferRelease(cb); wgpuBufferRelease(b); wgpuQueueRelease(q); wgpuDeviceRelease(d);
    wgpuInstanceProcessEvents(g.instance);
    cf_out("release", "%s, %d calls, reason %d", cf_errors(), l.calls, l.reason);
}
/* Two devices at once. */
static void two_devices(uint32_t n) {
    static const char *const NAME[] = {"apart", "mixed"};
    cf_name("two-devices/%s", NAME[n]);
    WGPUDevice d = cf_open_device(false);
    uint32_t v = 3;
    WGPUBuffer mine = cf_buf(4, &v), theirs = wgpuDeviceCreateBuffer(d, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_CopyDst, .size = 4});
    if (n == 0) {
        WGPUQueue q = wgpuDeviceGetQueue(d);
        wgpuQueueWriteBuffer(q, theirs, 0, &v, 4);
        wgpuQueueSubmit(q, 0, NULL);
        wgpuQueueRelease(q);
        uint32_t *r = bt_read_buffer(&g, mine, 0, 4);
        cf_out(NULL, "%u", *r);
        free(r);
    } else {
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
        wgpuCommandEncoderCopyBufferToBuffer(e, mine, 0, theirs, 0, 4);
        cf_out("call", "%s", cf_errors());
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
        cf_out("finish", "%s", cf_errors());
        wgpuCommandBufferRelease(cb); wgpuCommandEncoderRelease(e);
    }
    wgpuBufferRelease(mine); wgpuBufferRelease(theirs); wgpuDeviceRelease(d);
}
/* A dropped encoder, pass or bundle encoder that was never finished does no harm. */
static void unfinished(uint32_t n) {
    static const char *const NAME[] = {"encoder", "command-buffer", "compute-pass", "render-pass", "bundle-encoder"};
    cf_name("unfinished/%s", NAME[n]);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPUBuffer b = cf_buf(16, NULL);
    wgpuCommandEncoderClearBuffer(e, b, 0, 16);
    CfTarget t = cf_target(1, 1, WGPUTextureFormat_RGBA8Unorm, 1, 0);
    if (n == 1) wgpuCommandBufferRelease(wgpuCommandEncoderFinish(e, NULL));
    if (n == 2) wgpuComputePassEncoderRelease(wgpuCommandEncoderBeginComputePass(e, NULL));
    if (n == 3) wgpuRenderPassEncoderRelease(wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &(WGPURenderPassColorAttachment){.view = t.cview, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store}}));
    if (n == 4) wgpuRenderBundleEncoderRelease(wgpuDeviceCreateRenderBundleEncoder(g.device, &(WGPURenderBundleEncoderDescriptor){.colorFormatCount = 1, .colorFormats = &t.format, .sampleCount = 1}));
    cf_out("drop", "%s", cf_errors());
    wgpuCommandEncoderRelease(e);
    wgpuBufferRelease(b);
    cf_target_free(&t);
    bt_wait(&g);
    uint32_t v = 7;
    b = cf_buf(4, &v);
    uint32_t *r = bt_read_buffer(&g, b, 0, 4);
    cf_out("still-works", "%u", *r);
    free(r);
    wgpuBufferRelease(b);
}
static const CfCheck CHECKS[] = {{"release-after-submit", release_after_submit, 0}, {"references", references, 0}, {"parents-released", parents_released, 0}, {"threads", threads, 0}, {"record-threads", record_threads, 0}, {"scopes", scopes, 11}, {"scope-thread", scope_thread, 0},
                                 {"destroyed", destroyed, 17}, {"destroy-after-submit", destroy_after_submit, 0}, {"work-done", work_done, 3}, {"device", device_lost, 10}, {"two-devices", two_devices, 2}, {"unfinished", unfinished, 5}};
CF_GROUP(cf_life, CHECKS, false);
