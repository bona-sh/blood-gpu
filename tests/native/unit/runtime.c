/* Runtime behaviour that shows only across several calls: ordering, lifetimes, lazily cleared memory,
 * errors, threads. Prints one line per check; the exit code is the number of failures.
 * Runs unchanged on the official library.   runtime [NAME...] */
#include "../common/bt.h"
#include <pthread.h>
#include <stdarg.h>
#include <unistd.h>

static Bt bt;
static int failures;
static const char *current;
static void check(bool ok, const char *fmt, ...) {
    if (ok) return;
    va_list ap;
    va_start(ap, fmt);
    printf("FAIL %s: ", current);
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
    failures++;
}

/* ---- Errors ---------------------------------------------------------------------------------------------- */
typedef struct { int calls; WGPUErrorType type; char text[2000]; } Caught;
static void on_scope(WGPUPopErrorScopeStatus s, WGPUErrorType t, WGPUStringView m, void *u1, void *u2) {
    (void)u2;
    Caught *c = u1;
    c->calls++;
    c->type = s == WGPUPopErrorScopeStatus_Success ? t : WGPUErrorType_Unknown;
    size_t n = m.data ? (m.length < sizeof c->text ? m.length : sizeof c->text - 1) : 0;
    if (n) memcpy(c->text, m.data, n);
    c->text[n] = 0;
}
static void catch(void) { wgpuDevicePushErrorScope(bt.device, WGPUErrorFilter_Validation); }
static Caught caught(void) {
    Caught c = {0};
    wgpuDevicePopErrorScope(bt.device, (WGPUPopErrorScopeCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_scope, .userdata1 = &c});
    for (int i = 0; !c.calls && i < 1000; i++) { wgpuInstanceProcessEvents(bt.instance); usleep(100); }
    return c;
}
/* The calls since catch() failed with a validation error that mentions every given word. */
static void expect_error(const char *what, const char *word1, const char *word2) {
    Caught c = caught();
    check(c.calls == 1 && c.type == WGPUErrorType_Validation, "%s: got error type %d, %s", what, (int)c.type, c.text);
    if (c.type != WGPUErrorType_Validation) return;
    check(!word1 || strstr(c.text, word1), "%s: \"%s\" is not in: %s", what, word1, c.text);
    check(!word2 || strstr(c.text, word2), "%s: \"%s\" is not in: %s", what, word2, c.text);
}
static void expect_none(const char *what) {
    Caught c = caught();
    check(c.calls == 1 && c.type == WGPUErrorType_NoError, "%s: unexpected error: %s", what, c.text);
}

static WGPUTexture tex(uint32_t w, uint32_t h, uint32_t layers, uint32_t mips, uint32_t samples, WGPUTextureFormat f, WGPUTextureUsage u) { return bt_texture(&bt, "tex", w, h, layers, mips, samples, f, u); }
static WGPURenderPipeline pipeline(const char *label, const char *wgsl, WGPUTextureFormat f, uint32_t samples, WGPUPipelineLayout l) {
    WGPUShaderModule m = bt_shader(&bt, label, wgsl);
    WGPUColorTargetState ct = {.format = f, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState fs = {.module = m, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &ct};
    WGPURenderPipeline p = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){.label = bt_sv(label), .layout = l, .vertex = {.module = m, .entryPoint = bt_sv("vs")},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .multisample = {.count = samples, .mask = ~0u}, .fragment = &fs});
    wgpuShaderModuleRelease(m);
    return p;
}
static WGPURenderPassEncoder pass(WGPUCommandEncoder e, WGPUTextureView v, WGPULoadOp load, WGPUStoreOp store, WGPUColor c) {
    return wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &(WGPURenderPassColorAttachment){.view = v, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = load, .storeOp = store, .clearValue = c}});
}
static void end(WGPURenderPassEncoder p) { wgpuRenderPassEncoderEnd(p); wgpuRenderPassEncoderRelease(p); }
#define FULL "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(vec2f(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0, 0.0, 1.0); }\n"

/* ---- Ordering ------------------------------------------------------------------------------------------------ */
/* Each submit sees the write made just before it, not a later one, with thousands in flight. */
static void write_ordering(void) {
    enum { N = 3000 };
    WGPUBuffer a = bt_buffer(&bt, "a", 256, WGPUBufferUsage_CopySrc, NULL), all = bt_buffer(&bt, "all", N * 4, WGPUBufferUsage_CopySrc, NULL);
    uint32_t v[64];
    for (uint32_t i = 0; i < N; i++) {
        for (int k = 0; k < 64; k++) v[k] = i * 7 + 1;
        wgpuQueueWriteBuffer(bt.queue, a, 0, v, sizeof v);
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        wgpuCommandEncoderCopyBufferToBuffer(e, a, (i % 64) * 4, all, i * 4, 4);
        bt_submit(&bt, e);
    }
    uint32_t *r = bt_read_buffer(&bt, all, 0, N * 4), wrong = 0;
    for (uint32_t i = 0; i < N; i++) wrong += r[i] != i * 7 + 1;
    check(!wrong, "%u of %d submits saw another write", wrong, N);
    free(r);
    wgpuBufferRelease(a); wgpuBufferRelease(all);
}

/* Uploads larger than any staging chunk, and many small ones around them. */
static void upload_sizes(void) {
    static const uint32_t sizes[] = {4, 60, 4096, 1 << 20, (4 << 20) - 4, 4 << 20, (4 << 20) + 4, 40 << 20, 16};
    for (size_t k = 0; k < sizeof sizes / 4; k++) {
        uint32_t n = sizes[k] / 4, *v = malloc(sizes[k]), seed = 99 + (uint32_t)k;
        for (uint32_t i = 0; i < n; i++) v[i] = bt_rand(&seed);
        WGPUBuffer b = bt_buffer(&bt, "b", sizes[k], WGPUBufferUsage_CopySrc, v);
        uint32_t *r = bt_read_buffer(&bt, b, 0, sizes[k]);
        check(!memcmp(r, v, sizes[k]), "%u bytes differ after an upload", sizes[k]);
        free(r); free(v);
        wgpuBufferRelease(b);
    }
}

/* ---- Lifetimes ------------------------------------------------------------------------------------------------- */
static void dropped_encoders(void) {
    WGPUTexture t = tex(8, 8, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView v = wgpuTextureCreateView(t, NULL);
    for (int i = 0; i < 300; i++) {
        WGPUBuffer b = bt_buffer(&bt, "b", 1 << 16, WGPUBufferUsage_CopySrc, NULL), c = bt_buffer(&bt, "c", 1 << 16, WGPUBufferUsage_CopySrc, NULL);
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        wgpuCommandEncoderCopyBufferToBuffer(e, b, 0, c, 0, 1 << 16);
        end(pass(e, v, WGPULoadOp_Clear, WGPUStoreOp_Store, (WGPUColor){1, 0, 0, 1}));
        wgpuBufferRelease(b); wgpuBufferRelease(c);
        if (i % 3 == 0) { wgpuCommandEncoderRelease(e); continue; }       /* never finished */
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
        wgpuCommandEncoderRelease(e);
        if (i % 3 == 1) wgpuQueueSubmit(bt.queue, 1, &cb);                /* else never submitted */
        wgpuCommandBufferRelease(cb);
    }
    uint8_t *px = bt_read_texture(&bt, t, 8, 8, 4);
    check(px[0] == 255 && px[1] == 0 && px[3] == 255, "wrong clear color %u %u %u %u", px[0], px[1], px[2], px[3]);
    free(px);
    wgpuTextureViewRelease(v); wgpuTextureRelease(t);
}

/* ---- Lazily cleared memory --------------------------------------------------------------------------------------- */
static bool all_zero(const uint8_t *p, size_t n) { for (size_t i = 0; i < n; i++) if (p[i]) return false; return true; }
static void discarded_is_zero(void) {
    WGPUTexture t = tex(16, 16, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc | WGPUTextureUsage_TextureBinding);
    WGPUTextureView v = wgpuTextureCreateView(t, NULL);
    WGPUColor red = {1, 0, 0, 1};
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    end(pass(e, v, WGPULoadOp_Clear, WGPUStoreOp_Discard, red));
    bt_submit(&bt, e);
    uint8_t *px = bt_read_texture(&bt, t, 16, 16, 4);
    check(all_zero(px, 16 * 16 * 4), "a discarded attachment reads as %u %u %u %u", px[0], px[1], px[2], px[3]);
    free(px);
    e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);                  /* discard, then load in the same encoder */
    end(pass(e, v, WGPULoadOp_Clear, WGPUStoreOp_Discard, red));
    end(pass(e, v, WGPULoadOp_Load, WGPUStoreOp_Store, red));
    bt_submit(&bt, e);
    px = bt_read_texture(&bt, t, 16, 16, 4);
    check(all_zero(px, 16 * 16 * 4), "a discarded attachment loads as %u %u %u %u", px[0], px[1], px[2], px[3]);
    free(px);
    e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);                  /* stored again: the data must survive */
    end(pass(e, v, WGPULoadOp_Clear, WGPUStoreOp_Discard, (WGPUColor){0, 0, 0, 0}));
    end(pass(e, v, WGPULoadOp_Clear, WGPUStoreOp_Store, red));
    bt_submit(&bt, e);
    px = bt_read_texture(&bt, t, 16, 16, 4);
    check(px[0] == 255 && px[1] == 0, "a stored attachment was cleared");
    free(px);
    wgpuTextureViewRelease(v); wgpuTextureRelease(t);
}

/* ---- Drawing ------------------------------------------------------------------------------------------------------- */
/* 4096 quads of one pixel, colored through dynamic offsets, directly or in a bundle used twice. */
static void dynamic_offsets(void) {
    enum { W = 64, N = W * W };
    uint32_t *u = calloc(N, 256);
    for (uint32_t i = 0; i < N; i++) { u[i * 64] = i; u[i * 64 + 1] = i * 2654435761u; }
    WGPUBuffer b = bt_buffer(&bt, "colors", N * 256, WGPUBufferUsage_Uniform, u);
    WGPUBindGroupLayoutEntry le = {.binding = 0, .visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment, .buffer = {.type = WGPUBufferBindingType_Uniform, .hasDynamicOffset = true, .minBindingSize = 16}};
    WGPUBindGroupLayout l = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 1, .entries = &le});
    WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = 1, .bindGroupLayouts = &l});
    WGPUBindGroup g = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = l, .entryCount = 1, .entries = &(WGPUBindGroupEntry){.binding = 0, .buffer = b, .size = 16}});
    WGPURenderPipeline p = pipeline("quads",
        "struct U { i: u32, c: u32 }\n@group(0) @binding(0) var<uniform> u: U;\n"
        "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"
        "  let q = vec2f(f32(i & 1u), f32(((i + 1u) / 3u) & 1u));\n"
        "  let c = (vec2f(f32(u.i % 64u), f32(u.i / 64u)) + q) / 32.0 - 1.0;\n  return vec4f(c.x, -c.y, 0.0, 1.0);\n}\n"
        "@fragment fn fs() -> @location(0) vec4f { return unpack4x8unorm(u.c); }\n", WGPUTextureFormat_RGBA8Unorm, 1, pl);
    WGPUTexture t = tex(W, W, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView v = wgpuTextureCreateView(t, NULL);
    WGPUTextureFormat f = WGPUTextureFormat_RGBA8Unorm;
    WGPURenderBundleEncoder be = wgpuDeviceCreateRenderBundleEncoder(bt.device, &(WGPURenderBundleEncoderDescriptor){.colorFormatCount = 1, .colorFormats = &f, .sampleCount = 1});
    wgpuRenderBundleEncoderSetPipeline(be, p);
    for (uint32_t i = 0; i < N; i++) { uint32_t o = i * 256; wgpuRenderBundleEncoderSetBindGroup(be, 0, g, 1, &o); wgpuRenderBundleEncoderDraw(be, 6, 1, 0, 0); }
    WGPURenderBundle bundle = wgpuRenderBundleEncoderFinish(be, NULL);
    wgpuRenderBundleEncoderRelease(be);
    for (int round = 0; round < 3; round++) {
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPURenderPassEncoder r = pass(e, v, WGPULoadOp_Clear, WGPUStoreOp_Store, (WGPUColor){0});
        if (round) wgpuRenderPassEncoderExecuteBundles(r, 1, &bundle);
        else {
            wgpuRenderPassEncoderSetPipeline(r, p);
            for (uint32_t i = 0; i < N; i++) { uint32_t o = i * 256; wgpuRenderPassEncoderSetBindGroup(r, 0, g, 1, &o); wgpuRenderPassEncoderDraw(r, 6, 1, 0, 0); }
        }
        end(r);
        bt_submit(&bt, e);
        uint32_t *px = bt_read_texture(&bt, t, W, W, 4), wrong = 0;
        for (uint32_t i = 0; i < N; i++) wrong += px[i] != u[i * 64 + 1];
        check(!wrong, "%u wrong pixels%s", wrong, round ? " from the bundle" : "");
        free(px);
        if (round == 1) { wgpuBindGroupRelease(g); wgpuRenderPipelineRelease(p); wgpuBufferRelease(b); } /* the bundle keeps them */
    }
    wgpuRenderBundleRelease(bundle); wgpuTextureViewRelease(v); wgpuTextureRelease(t); wgpuBindGroupLayoutRelease(l); wgpuPipelineLayoutRelease(pl);
    free(u);
}

/* A pass is no dispatch barrier in the API, but every dispatch must see the one before. */
static void dispatch_chain(void) {
    enum { N = 1 << 14, STEPS = 50 };
    WGPUShaderModule m = bt_shader(&bt, "chain", "@group(0) @binding(0) var<storage, read_write> a: array<u32>;\n@group(0) @binding(1) var<storage, read_write> b: array<u32>;\n"
        "@compute @workgroup_size(64) fn main(@builtin(global_invocation_id) i: vec3u) { let n = arrayLength(&a); b[i.x] = a[(i.x + 1u) % n] * 3u + a[i.x]; }\n");
    WGPUComputePipeline p = bt_compute(&bt, "chain", m, "main", NULL);
    WGPUBindGroupLayout l = wgpuComputePipelineGetBindGroupLayout(p, 0);
    uint32_t *x = malloc(N * 4), *y = malloc(N * 4);
    for (uint32_t i = 0; i < N; i++) x[i] = i;
    WGPUBuffer b[2] = {bt_buffer(&bt, "0", N * 4, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, x), bt_buffer(&bt, "1", N * 4, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, NULL)};
    WGPUBindGroup g[2];
    for (int k = 0; k < 2; k++) g[k] = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = l, .entryCount = 2, .entries = (WGPUBindGroupEntry[]){{.binding = 0, .buffer = b[k], .size = WGPU_WHOLE_SIZE}, {.binding = 1, .buffer = b[!k], .size = WGPU_WHOLE_SIZE}}});
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
    wgpuComputePassEncoderSetPipeline(c, p);
    for (int s = 0; s < STEPS; s++) {
        wgpuComputePassEncoderSetBindGroup(c, 0, g[s % 2], 0, NULL);
        wgpuComputePassEncoderDispatchWorkgroups(c, N / 64, 1, 1);
        for (uint32_t i = 0; i < N; i++) y[i] = x[(i + 1) % N] * 3 + x[i];
        uint32_t *q = x; x = y; y = q;
    }
    wgpuComputePassEncoderEnd(c);
    wgpuComputePassEncoderRelease(c);
    bt_submit(&bt, e);
    uint32_t *r = bt_read_buffer(&bt, b[STEPS % 2], 0, N * 4);
    check(!memcmp(r, x, N * 4), "a dispatch did not see the results of the one before");
    free(r); free(x); free(y);
    for (int k = 0; k < 2; k++) { wgpuBufferRelease(b[k]); wgpuBindGroupRelease(g[k]); }
    wgpuComputePipelineRelease(p); wgpuShaderModuleRelease(m); wgpuBindGroupLayoutRelease(l);
}

/* ---- Messages ------------------------------------------------------------------------------------------------------- */
static void messages(void) {
    catch(); wgpuBufferRelease(wgpuDeviceCreateBuffer(bt.device, &(WGPUBufferDescriptor){.label = bt_sv("odd"), .size = 16, .usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_Uniform}));
    expect_error("map read and uniform", "wgpuDeviceCreateBuffer", "odd");
    catch(); wgpuShaderModuleRelease(bt_shader(&bt, "broken", "fn f() -> u32 { return missing_name; }"));
    expect_error("unknown name in a shader", "missing_name", NULL);
    WGPUTexture t = tex(8, 8, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment);
    WGPUTextureView v = wgpuTextureCreateView(t, NULL);
    WGPURenderPipeline wrong = pipeline("bgra pipeline", FULL "@fragment fn fs() -> @location(0) vec4f { return vec4f(1.0); }\n", WGPUTextureFormat_BGRA8Unorm, 1, NULL);
    WGPURenderPipeline bound = pipeline("needs a group", FULL "@group(1) @binding(3) var<uniform> c: vec4f;\n@fragment fn fs() -> @location(0) vec4f { return c; }\n", WGPUTextureFormat_RGBA8Unorm, 1, NULL);
    for (int k = 0; k < 4; k++) {
        static const char *const what[] = {"format mismatch", "missing bind group", "draw without a pipeline", "pass left open"};
        static const char *const word[] = {"bgra pipeline", "index", "ipeline", NULL};
        catch();
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPURenderPassEncoder r = pass(e, v, WGPULoadOp_Clear, WGPUStoreOp_Store, (WGPUColor){0});
        if (k == 0) wgpuRenderPassEncoderSetPipeline(r, wrong);
        if (k == 1) wgpuRenderPassEncoderSetPipeline(r, bound);
        if (k != 3) { wgpuRenderPassEncoderDraw(r, 3, 1, 0, 0); wgpuRenderPassEncoderEnd(r); }
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
        wgpuRenderPassEncoderRelease(r);
        expect_error(what[k], "wgpuCommandEncoderFinish", word[k]);
        wgpuCommandBufferRelease(cb); wgpuCommandEncoderRelease(e);
    }
    catch(); wgpuDevicePushErrorScope(bt.device, WGPUErrorFilter_OutOfMemory);
    wgpuSamplerRelease(wgpuDeviceCreateSampler(bt.device, &(WGPUSamplerDescriptor){.lodMinClamp = -1, .lodMaxClamp = 1, .maxAnisotropy = 1}));
    expect_none("inner scope of another kind"); expect_error("outer scope", "wgpuDeviceCreateSampler", NULL);
    wgpuRenderPipelineRelease(wrong); wgpuRenderPipelineRelease(bound); wgpuTextureViewRelease(v); wgpuTextureRelease(t);
}

/* ---- Threads ---------------------------------------------------------------------------------------------------------- */
enum { THREADS = 6, IMAGES = 25 };
static int thread_wrong[THREADS];
static void *draw_thread(void *arg) {
    int id = (int)(intptr_t)arg;
    char src[600];
    for (int k = 0; k < IMAGES; k++) {
        uint32_t c[3] = {(uint32_t)(id * 40 + 5), (uint32_t)k * 9, 200};
        snprintf(src, sizeof src, FULL "@fragment fn fs(@builtin(position) p: vec4f) -> @location(0) vec4f { return vec4f(%u.0, %u.0, %u.0 - floor(p.x), 255.0) / 255.0; }\n", c[0], c[1], c[2]);
        WGPURenderPipeline p = pipeline("thread", src, WGPUTextureFormat_RGBA8Unorm, 1, NULL);
        WGPUTexture t = tex(32, 32, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
        WGPUTextureView v = wgpuTextureCreateView(t, NULL);
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPURenderPassEncoder r = pass(e, v, WGPULoadOp_Clear, WGPUStoreOp_Store, (WGPUColor){0});
        wgpuRenderPassEncoderSetPipeline(r, p);
        wgpuRenderPassEncoderDraw(r, 3, 1, 0, 0);
        end(r);
        bt_submit(&bt, e);
        uint8_t *px = bt_read_texture(&bt, t, 32, 32, 4);
        for (uint32_t i = 0; i < 1024; i++) thread_wrong[id] += px[i * 4] != c[0] || px[i * 4 + 1] != c[1] || px[i * 4 + 2] != c[2] - i % 32 || px[i * 4 + 3] != 255;
        free(px);
        wgpuRenderPipelineRelease(p); wgpuTextureViewRelease(v); wgpuTextureRelease(t);
    }
    return NULL;
}
static void threads(void) {
    pthread_t t[THREADS];
    for (int i = 0; i < THREADS; i++) pthread_create(&t[i], NULL, draw_thread, (void *)(intptr_t)i);
    for (int i = 0; i < THREADS; i++) { pthread_join(t[i], NULL); check(!thread_wrong[i], "%d wrong pixels in thread %d", thread_wrong[i], i); }
}

/* ---- Submission indices --------------------------------------------------------------------------------------------------- */
static void on_done(WGPUQueueWorkDoneStatus s, WGPUStringView m, void *u1, void *u2) { (void)m; (void)u2; if (s == WGPUQueueWorkDoneStatus_Success) ++*(int *)u1; }
static void submission_index(void) {
    WGPUBuffer a = bt_buffer(&bt, "a", 1 << 20, WGPUBufferUsage_CopySrc, NULL), b = bt_buffer(&bt, "b", 1 << 20, WGPUBufferUsage_CopySrc, NULL);
    WGPUSubmissionIndex last = 0;
    int done = 0;
    for (int i = 0; i < 20; i++) {
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        wgpuCommandEncoderCopyBufferToBuffer(e, a, 0, b, 0, 1 << 20);
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
        WGPUSubmissionIndex x = wgpuQueueSubmitForIndex(bt.queue, 1, &cb);
        check(x > last, "submission index %llu after %llu", (unsigned long long)x, (unsigned long long)last);
        last = x;
        wgpuCommandBufferRelease(cb); wgpuCommandEncoderRelease(e);
        wgpuQueueOnSubmittedWorkDone(bt.queue, (WGPUQueueWorkDoneCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_done, .userdata1 = &done});
    }
    wgpuDevicePoll(bt.device, true, &last);
    check(done == 20, "%d of 20 work-done callbacks after waiting for the last submission", done);
    wgpuBufferRelease(a); wgpuBufferRelease(b);
}

static const struct { const char *name; void (*fn)(void); } TESTS[] = {
    {"write_ordering", write_ordering}, {"upload_sizes", upload_sizes}, {"dropped_encoders", dropped_encoders}, {"discarded_is_zero", discarded_is_zero}, {"dynamic_offsets", dynamic_offsets},
    {"dispatch_chain", dispatch_chain}, {"messages", messages}, {"threads", threads}, {"submission_index", submission_index}};
int main(int argc, char **argv) {
    bt = bt_open();
    for (size_t i = 0; i < sizeof TESTS / sizeof TESTS[0]; i++) {
        bool run = argc < 2;
        for (int a = 1; a < argc; a++) run |= !strcmp(argv[a], TESTS[i].name);
        if (!run) continue;
        int before = failures;
        double t0 = bt_now_ms();
        current = TESTS[i].name;
        TESTS[i].fn();
        printf("%s %s (%.0f ms)\n", failures == before ? "ok  " : "FAIL", current, bt_now_ms() - t0);
        fflush(stdout);
    }
    failures += bt_finish(&bt, "runtime", &(BtArgs){0}, 0, 0, 0, 0);
    return failures;
}
