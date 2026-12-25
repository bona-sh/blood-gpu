/* What happens when things go wrong in a long session: requests no memory can hold, a GPU command buffer that
 * fails, devices dropped with work running, a compiler that crashes. Prints one line per result; the exit code is the
 * number of failures.
 *   faults [memory] [gpu] [drop] [pipeline]
 * "memory" and "drop" run unchanged on the official library, whose lines can be compared. "gpu" makes Metal report a
 * timeout that didn't happen; the official library waits forever there. It also calls a lack of memory a validation
 * error, because it looks for the cause in the wrong place; webgpu.h has
 * a type of its own for it. "pipeline" makes Metal refuse pipelines, and checks the second try of this library, which the
 * official one doesn't have. */
#import <Metal/Metal.h>
#include "../common/bt.h"
#include <objc/runtime.h>
#include <stdatomic.h>
#include <unistd.h>

static WGPUInstance instance;
static WGPUAdapter adapter;
static int failures;
static void expect(const char *what, bool ok) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    fflush(stdout);
    failures += !ok;
}

typedef struct { int errors, lost, reason, done, done_status, mapped, map_status; WGPUErrorType type; char text[400]; } Seen;
static void copy_text(Seen *s, WGPUStringView m) { snprintf(s->text, sizeof s->text, "%.*s", (int)m.length, m.data ? m.data : ""); }
static void on_error(WGPUDevice const *d, WGPUErrorType t, WGPUStringView m, void *u1, void *u2) { (void)d; (void)u2; Seen *s = u1; s->errors++; s->type = t; copy_text(s, m); }
static void on_lost(WGPUDevice const *d, WGPUDeviceLostReason r, WGPUStringView m, void *u1, void *u2) { (void)d; (void)u2; Seen *s = u1; s->lost++; s->reason = (int)r; copy_text(s, m); }
static void on_done(WGPUQueueWorkDoneStatus st, WGPUStringView m, void *u1, void *u2) { (void)m; (void)u2; Seen *s = u1; s->done++; s->done_status = (int)st; }
static void on_map(WGPUMapAsyncStatus st, WGPUStringView m, void *u1, void *u2) { (void)m; (void)u2; Seen *s = u1; s->mapped++; s->map_status = (int)st; }
static void got_adapter(WGPURequestAdapterStatus st, WGPUAdapter a, WGPUStringView m, void *u1, void *u2) { (void)st; (void)m; (void)u2; *(WGPUAdapter *)u1 = a; }
static void got_device(WGPURequestDeviceStatus st, WGPUDevice d, WGPUStringView m, void *u1, void *u2) { (void)st; (void)m; (void)u2; *(WGPUDevice *)u1 = d; }

static WGPUDevice device(Seen *s) {
    WGPULimits l = {0};
    wgpuAdapterGetLimits(adapter, &l);
    WGPUDevice d = NULL;
    wgpuAdapterRequestDevice(adapter, &(WGPUDeviceDescriptor){.requiredLimits = &l, .deviceLostCallbackInfo = {.mode = WGPUCallbackMode_AllowSpontaneous, .callback = on_lost, .userdata1 = s},
        .uncapturedErrorCallbackInfo = {.callback = on_error, .userdata1 = s}}, (WGPURequestDeviceCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = got_device, .userdata1 = &d});
    for (int i = 0; !d && i < 1000; i++) { wgpuInstanceProcessEvents(instance); usleep(1000); }
    if (!d) { fprintf(stderr, "no device\n"); exit(2); }
    return d;
}
static WGPUBuffer buffer(WGPUDevice d, uint64_t size, WGPUBufferUsage u, bool mapped) { return wgpuDeviceCreateBuffer(d, &(WGPUBufferDescriptor){.size = size, .usage = u, .mappedAtCreation = mapped}); }
/* Copies `n` times between two buffers and once to a third that can be read. */
static WGPUBuffer busy(WGPUDevice d, WGPUQueue q, int n, uint32_t value, WGPUBuffer *a, WGPUBuffer *b) {
    enum { SIZE = 32 << 20 };
    *a = buffer(d, SIZE, WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst, false);
    *b = buffer(d, SIZE, WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst, false);
    WGPUBuffer r = buffer(d, 16, WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, false);
    wgpuQueueWriteBuffer(q, *a, 0, &value, 4);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(d, NULL);
    for (int i = 0; i < n; i++) wgpuCommandEncoderCopyBufferToBuffer(e, i % 2 ? *b : *a, 0, i % 2 ? *a : *b, 0, SIZE);
    wgpuCommandEncoderCopyBufferToBuffer(e, *a, 0, r, 0, 16);
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
    wgpuQueueSubmit(q, 1, &cb);
    wgpuCommandBufferRelease(cb);
    wgpuCommandEncoderRelease(e);
    return r;
}
/* The device still does what it should. */
static bool works(WGPUDevice d, Seen *s) {
    WGPUQueue q = wgpuDeviceGetQueue(d);
    WGPUBuffer a, b, r = busy(d, q, 2, 0xabcd1234, &a, &b);
    s->mapped = 0;
    wgpuBufferMapAsync(r, WGPUMapMode_Read, 0, 16, (WGPUBufferMapCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_map, .userdata1 = s});
    for (int i = 0; !s->mapped && i < 100; i++) wgpuDevicePoll(d, true, NULL);
    const uint32_t *p = s->map_status == WGPUMapAsyncStatus_Success ? wgpuBufferGetConstMappedRange(r, 0, 16) : NULL;
    bool ok = p && *p == 0xabcd1234;
    wgpuBufferRelease(a); wgpuBufferRelease(b); wgpuBufferRelease(r); wgpuQueueRelease(q);
    return ok;
}

static const char *kind(const Seen *s) {
    if (!s->errors) return "no error";
    return s->type == WGPUErrorType_Validation ? "validation error" : s->type == WGPUErrorType_OutOfMemory ? "out of memory" : s->type == WGPUErrorType_Internal ? "internal error" : "unknown error";
}
static void memory(void) {
    Seen s = {0};
    WGPUDevice d = device(&s);
    WGPULimits l = {0};
    wgpuDeviceGetLimits(d, &l);
    const struct { const char *name; uint64_t size; WGPUBufferUsage usage; bool mapped; } B[] = {
        {"largest buffer", l.maxBufferSize, WGPUBufferUsage_CopyDst, false}, {"larger than the limit", l.maxBufferSize + 4, WGPUBufferUsage_CopyDst, false},
        {"largest vertex buffer", l.maxBufferSize & ~3ull, WGPUBufferUsage_Vertex, false}, {"largest readable buffer", l.maxBufferSize, WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, false},
        {"2^62 bytes", 1ull << 62, WGPUBufferUsage_CopyDst, false}, {"all bits set", ~0ull, WGPUBufferUsage_CopyDst, false}};
    for (size_t i = 0; i < sizeof B / sizeof B[0]; i++) {
        s = (Seen){0};
        WGPUBuffer b = buffer(d, B[i].size, B[i].usage, B[i].mapped);
        printf("memory/buffer/%s: %s, lost %d\n", B[i].name, kind(&s), s.lost);
        wgpuBufferDestroy(b);
        wgpuBufferRelease(b);
    }
    const struct { const char *name; WGPUTextureDimension dim; WGPUExtent3D size; uint32_t samples; WGPUTextureFormat f; } T[] = {
        {"8 TB array", WGPUTextureDimension_2D, {16384, 16384, 2048}, 1, WGPUTextureFormat_RGBA32Float}, {"128 GB volume", WGPUTextureDimension_3D, {2048, 2048, 2048}, 1, WGPUTextureFormat_RGBA32Float},
        {"1 TB array", WGPUTextureDimension_2D, {16384, 16384, 1024}, 1, WGPUTextureFormat_RGBA8Unorm}, {"wider than the limit", WGPUTextureDimension_2D, {16385, 1, 1}, 1, WGPUTextureFormat_RGBA8Unorm}};
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) {
        s = (Seen){0};
        WGPUTexture t = wgpuDeviceCreateTexture(d, &(WGPUTextureDescriptor){.dimension = T[i].dim, .size = T[i].size, .sampleCount = T[i].samples, .mipLevelCount = 1, .format = T[i].f, .usage = WGPUTextureUsage_TextureBinding});
        printf("memory/texture/%s: %s, lost %d\n", T[i].name, kind(&s), s.lost);
        wgpuTextureDestroy(t);
        wgpuTextureRelease(t);
    }
    s = (Seen){0};
    expect("memory/device works afterwards", works(d, &s) && !s.errors && !s.lost);
    wgpuDeviceRelease(d);
}

/* ---- A command buffer that fails ---- */
static _Atomic int fail_next;
static char mark; /* key of the note on the command buffer that failed */
static _Atomic(IMP) real_status, real_error;
static MTLCommandBufferStatus status(id self, SEL cmd) {
    MTLCommandBufferStatus st = ((MTLCommandBufferStatus(*)(id, SEL))real_status)(self, cmd);
    if (st != MTLCommandBufferStatusCompleted) return st;
    int one = 1;
    if (atomic_compare_exchange_strong(&fail_next, &one, 0)) objc_setAssociatedObject(self, &mark, @YES, OBJC_ASSOCIATION_RETAIN);
    return objc_getAssociatedObject(self, &mark) ? MTLCommandBufferStatusError : st;
}
static NSError *error(id self, SEL cmd) {
    if (!objc_getAssociatedObject(self, &mark)) return ((NSError * (*)(id, SEL)) real_error)(self, cmd);
    return [NSError errorWithDomain:MTLCommandBufferErrorDomain code:MTLCommandBufferErrorTimeout userInfo:@{NSLocalizedDescriptionKey: @"Caused GPU Timeout Error (made up by this test)"}];
}
static void gpu(void) {
    @autoreleasepool {
        Class c = object_getClass([[MTLCreateSystemDefaultDevice() newCommandQueue] commandBufferWithUnretainedReferences]);
        real_status = method_setImplementation(class_getInstanceMethod(c, @selector(status)), (IMP)status);
        real_error = method_setImplementation(class_getInstanceMethod(c, @selector(error)), (IMP)error);
    }
    for (int round = 0; round < 20; round++) {
        Seen s = {0};
        WGPUDevice d = device(&s);
        WGPUQueue q = wgpuDeviceGetQueue(d);
        if (round == 0) expect("gpu/device works before", works(d, &s));
        s = (Seen){0};
        atomic_store(&fail_next, 1);
        WGPUBuffer a, b, r = busy(d, q, 1 + round % 4, 7, &a, &b);
        wgpuBufferMapAsync(r, WGPUMapMode_Read, 0, 16, (WGPUBufferMapCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_map, .userdata1 = &s});
        wgpuQueueOnSubmittedWorkDone(q, (WGPUQueueWorkDoneCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_done, .userdata1 = &s});
        /* Waiting, polling and only processing events must all notice. */
        double end = bt_now_ms() + 5000;
        if (round % 3 == 0) wgpuDevicePoll(d, true, NULL);
        while ((!s.lost || !s.mapped || !s.done) && bt_now_ms() < end) { if (round % 3 == 1) wgpuDevicePoll(d, false, NULL); else wgpuInstanceProcessEvents(instance); usleep(200); }
        /* On a busy computer the failure can be known before the buffer is mapped, which is refused then. */
        bool early = s.errors == 1 && s.type == WGPUErrorType_Validation && s.map_status == WGPUMapAsyncStatus_Error && (strstr(s.text, "Parent device is lost") || strstr(s.text, "Timeout"));
        bool ok = s.lost == 1 && s.reason == WGPUDeviceLostReason_Unknown && s.mapped == 1 && s.done == 1 && (early || (!s.errors && s.map_status == WGPUMapAsyncStatus_Aborted && strstr(s.text, "Timeout")));
        if (!ok || round == 19) {
            printf("gpu/lost: %d calls, reason %d, map %d status %d, done %d, errors %d, \"%.120s\"\n", s.lost, s.reason, s.mapped, s.map_status, s.done, s.errors, s.text);
            expect("gpu/a failed command buffer loses the device", ok);
        }
        s = (Seen){0};
        WGPUBuffer after = buffer(d, 64, WGPUBufferUsage_CopyDst, false);
        ok = s.errors == 1 && !s.lost;
        wgpuQueueWriteBuffer(q, a, 0, &round, 4);
        ok &= s.errors == 2 && !s.lost;
        wgpuDevicePoll(d, true, NULL);
        if (!ok || round == 19) expect("gpu/later calls report the lost device", ok);
        wgpuBufferRelease(after); wgpuBufferRelease(a); wgpuBufferRelease(b); wgpuBufferRelease(r); wgpuQueueRelease(q);
        wgpuDeviceRelease(d);
    }
    Seen s = {0};
    WGPUDevice d = device(&s);
    expect("gpu/a new device works", works(d, &s) && !s.errors && !s.lost);
    wgpuDeviceRelease(d);
    @autoreleasepool {
        Class c = object_getClass([[MTLCreateSystemDefaultDevice() newCommandQueue] commandBufferWithUnretainedReferences]);
        method_setImplementation(class_getInstanceMethod(c, @selector(status)), real_status);
        method_setImplementation(class_getInstanceMethod(c, @selector(error)), real_error);
    }
}

/* ---- Devices dropped while they work ---- */
static void drop(void) {
    double worst = 0;
    int maps = 0, errors = 0;
    static Seen s[60];
    for (uint32_t i = 0; i < 60; i++) {
        double t0 = bt_now_ms();
        WGPUDevice d = device(&s[i]);
        WGPUQueue q = wgpuDeviceGetQueue(d);
        WGPUBuffer a, b, r = busy(d, q, 40, i, &a, &b);
        wgpuBufferMapAsync(r, WGPUMapMode_Read, 0, 16, (WGPUBufferMapCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_map, .userdata1 = &s[i]});
        if (i & 1) wgpuDeviceDestroy(d);
        if (i & 2) { wgpuBufferDestroy(a); wgpuBufferDestroy(r); }
        if (i & 4) wgpuDeviceRelease(d);
        if (i & 8) wgpuQueueRelease(q);
        wgpuBufferRelease(a); wgpuBufferRelease(b); wgpuBufferRelease(r);
        if (!(i & 8)) wgpuQueueRelease(q);
        if (!(i & 4)) wgpuDeviceRelease(d);
        wgpuInstanceProcessEvents(instance);
        double ms = bt_now_ms() - t0;
        if (ms > worst) worst = ms;
        maps += s[i].mapped == 1;
        errors += s[i].errors + s[i].lost;
    }
    printf("drop/60 devices: %d map callbacks, %d errors\n", maps, errors);
    expect("drop/no device takes a second", worst < 1000);
    Seen t = {0};
    WGPUDevice d = device(&t);
    expect("drop/a new device works", works(d, &t) && !t.errors);
    wgpuDeviceRelease(d);
}

/* ---- Pipelines that Metal refuses, as when its compiler crashes ---- */
static int refuse, tried; /* how many of the next pipelines, and how many were asked for */
static bool refuse_text;  /* and the text of the second try */
static IMP real_compute, real_render, real_library;
static bool refused(NSError **e) {
    tried++;
    if (tried > refuse) return false;
    if (e) *e = [NSError errorWithDomain:@"test" code:1 userInfo:@{NSLocalizedDescriptionKey: [NSString stringWithFormat:@"made-up fault %d", tried]}];
    return true;
}
typedef id (*NewCompute)(id, SEL, id, MTLPipelineOption, void *, NSError **) NS_RETURNS_RETAINED;
typedef id (*NewRender)(id, SEL, id, NSError **) NS_RETURNS_RETAINED;
typedef id (*NewLibrary)(id, SEL, NSString *, id, NSError **) NS_RETURNS_RETAINED;
static id new_compute(id self, SEL cmd, id desc, MTLPipelineOption o, void *r, NSError **e) NS_RETURNS_RETAINED {
    return refused(e) ? nil : ((NewCompute)real_compute)(self, cmd, desc, o, r, e);
}
static id new_render(id self, SEL cmd, id desc, NSError **e) NS_RETURNS_RETAINED {
    return refused(e) ? nil : ((NewRender)real_render)(self, cmd, desc, e);
}
static id new_library(id self, SEL cmd, NSString *text, id o, NSError **e) NS_RETURNS_RETAINED {
    if (!refuse_text || !tried) return ((NewLibrary)real_library)(self, cmd, text, o, e);
    if (e) *e = [NSError errorWithDomain:@"test" code:2 userInfo:@{NSLocalizedDescriptionKey: @"made-up fault in the text"}];
    return nil;
}
static const char *const LOOPS =
    "@group(0) @binding(0) var<storage, read_write> out: array<u32>;\n"
    "@group(0) @binding(1) var<storage, read> more: array<u32>;\n"
    "override N = 1u;\n"
    "var<workgroup> w: array<u32, 4>;\n"
    "fn sum(n: u32) -> u32 { var s = 0u; for (var i = 0u; i < n; i++) { s += i + 1u; } return s; }\n"
    "@compute @workgroup_size(N) fn cs(@builtin(local_invocation_index) i: u32) { w[i] = sum(i + 4u); out[i] = w[i] + arrayLength(&more) * 1000u; }\n"
    "struct V { @builtin(position) p: vec4f, @location(0) @interpolate(flat) n: u32 }\n"
    "@vertex fn vs(@location(0) a: vec2f, @location(1) n: u32) -> V { return V(vec4f(a, 0.0, 1.0), sum(n) + arrayLength(&more)); }\n"
    "@fragment fn fs(v: V) -> @location(0) vec4f { out[u32(v.p.x)] = v.n + sum(3u) * 1000u + arrayLength(&out) * 100000u; return vec4f(); }\n";
static void second_try(void) {
    Class c = object_getClass(MTLCreateSystemDefaultDevice());
    Method compute = class_getInstanceMethod(c, @selector(newComputePipelineStateWithDescriptor:options:reflection:error:));
    Method render = class_getInstanceMethod(c, @selector(newRenderPipelineStateWithDescriptor:error:));
    Method library = class_getInstanceMethod(c, @selector(newLibraryWithSource:options:error:));
    real_compute = method_setImplementation(compute, (IMP)new_compute);
    real_render = method_setImplementation(render, (IMP)new_render);
    real_library = method_setImplementation(library, (IMP)new_library);
    static const struct { const char *name; int refuse; bool text; } CASES[] = {{"taken at once", 0, false}, {"refused once", 1, false}, {"refused twice", 2, false}, {"refused with its other text", 1, true}};
    for (int k = 0; k < 8; k++) {
        Seen s = {0};
        WGPUDevice d = device(&s);
        WGPUQueue q = wgpuDeviceGetQueue(d);
        bool draws = k & 1, good = CASES[k / 2].refuse < 2 && !CASES[k / 2].text;
        WGPUShaderSourceWGSL text = {.chain.sType = WGPUSType_ShaderSourceWGSL, .code = bt_sv(LOOPS)};
        WGPUShaderModule m = wgpuDeviceCreateShaderModule(d, &(WGPUShaderModuleDescriptor){.nextInChain = &text.chain});
        WGPUBindGroupLayoutEntry e[2] = {{.binding = 0, .visibility = WGPUShaderStage_Compute | WGPUShaderStage_Fragment, .buffer.type = WGPUBufferBindingType_Storage},
            {.binding = 1, .visibility = WGPUShaderStage_Compute | WGPUShaderStage_Vertex, .buffer.type = WGPUBufferBindingType_ReadOnlyStorage}};
        WGPUBindGroupLayout gl = wgpuDeviceCreateBindGroupLayout(d, &(WGPUBindGroupLayoutDescriptor){.entryCount = 2, .entries = e});
        WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(d, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = 1, .bindGroupLayouts = &gl});
        WGPUBuffer out = buffer(d, 16, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, false), more = buffer(d, 28, WGPUBufferUsage_Storage, false);
        WGPUBuffer read = buffer(d, 16, WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, false), corners = buffer(d, 36, WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst, false);
        struct { float x, y; uint32_t n; } v[3] = {{-1, -1, 5}, {3, -1, 5}, {-1, 3, 5}};
        wgpuQueueWriteBuffer(q, corners, 0, v, sizeof v);
        WGPUBindGroupEntry b[2] = {{.binding = 0, .buffer = out, .size = 16}, {.binding = 1, .buffer = more, .size = 28}};
        WGPUBindGroup g = wgpuDeviceCreateBindGroup(d, &(WGPUBindGroupDescriptor){.layout = gl, .entryCount = 2, .entries = b});

        refuse = CASES[k / 2].refuse; refuse_text = CASES[k / 2].text; tried = 0;
        WGPUComputePipeline cp = NULL;
        WGPURenderPipeline rp = NULL;
        if (draws) {
            WGPUVertexAttribute a[2] = {{.format = WGPUVertexFormat_Float32x2, .shaderLocation = 0}, {.format = WGPUVertexFormat_Uint32, .offset = 8, .shaderLocation = 1}};
            WGPUVertexBufferLayout vb = {.arrayStride = 12, .stepMode = WGPUVertexStepMode_Vertex, .attributeCount = 2, .attributes = a};
            WGPUColorTargetState t = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
            rp = wgpuDeviceCreateRenderPipeline(d, &(WGPURenderPipelineDescriptor){.layout = pl, .vertex = {.module = m, .entryPoint = bt_sv("vs"), .bufferCount = 1, .buffers = &vb},
                .primitive.topology = WGPUPrimitiveTopology_TriangleList, .multisample = {.count = 1, .mask = ~0u}, .fragment = &(WGPUFragmentState){.module = m, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &t}});
        } else {
            WGPUConstantEntry n = {.key = bt_sv("N"), .value = 4};
            cp = wgpuDeviceCreateComputePipeline(d, &(WGPUComputePipelineDescriptor){.layout = pl, .compute = {.module = m, .entryPoint = bt_sv("cs"), .constantCount = 1, .constants = &n}});
        }
        int calls = tried;
        refuse = 0; refuse_text = false;
        char what[100];
        snprintf(what, sizeof what, "pipeline/a %s pipeline %s", draws ? "render" : "compute", CASES[k / 2].name);
        if (good) {
            WGPUTexture tex = wgpuDeviceCreateTexture(d, &(WGPUTextureDescriptor){.usage = WGPUTextureUsage_RenderAttachment, .dimension = WGPUTextureDimension_2D, .size = {4, 1, 1}, .format = WGPUTextureFormat_RGBA8Unorm, .mipLevelCount = 1, .sampleCount = 1});
            WGPUTextureView view = wgpuTextureCreateView(tex, NULL);
            WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(d, NULL);
            if (draws) {
                WGPURenderPassColorAttachment ca = {.view = view, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store};
                WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &ca});
                wgpuRenderPassEncoderSetPipeline(p, rp);
                wgpuRenderPassEncoderSetBindGroup(p, 0, g, 0, NULL);
                wgpuRenderPassEncoderSetVertexBuffer(p, 0, corners, 0, 36);
                wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0);
                wgpuRenderPassEncoderEnd(p);
                wgpuRenderPassEncoderRelease(p);
            } else {
                WGPUComputePassEncoder p = wgpuCommandEncoderBeginComputePass(enc, NULL);
                wgpuComputePassEncoderSetPipeline(p, cp);
                wgpuComputePassEncoderSetBindGroup(p, 0, g, 0, NULL);
                wgpuComputePassEncoderDispatchWorkgroups(p, 1, 1, 1);
                wgpuComputePassEncoderEnd(p);
                wgpuComputePassEncoderRelease(p);
            }
            wgpuCommandEncoderCopyBufferToBuffer(enc, out, 0, read, 0, 16);
            WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, NULL);
            wgpuQueueSubmit(q, 1, &cb);
            wgpuBufferMapAsync(read, WGPUMapMode_Read, 0, 16, (WGPUBufferMapCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_map, .userdata1 = &s});
            for (int i = 0; !s.mapped && i < 100; i++) wgpuDevicePoll(d, true, NULL);
            const uint32_t *r = s.map_status == WGPUMapAsyncStatus_Success ? wgpuBufferGetConstMappedRange(read, 0, 16) : NULL;
            bool right = r != NULL;
            for (uint32_t i = 0; right && i < 4; i++) right = r[i] == (draws ? 406022 : 7000 + (i + 4) * (i + 5) / 2);
            if (!right || s.errors) printf("%s: %u %u %u %u, %d errors %s\n", what, r ? r[0] : 0, r ? r[1] : 0, r ? r[2] : 0, r ? r[3] : 0, s.errors, s.text);
            expect(what, right && !s.errors && calls == 1 + CASES[k / 2].refuse);
            wgpuCommandBufferRelease(cb); wgpuCommandEncoderRelease(enc); wgpuTextureViewRelease(view); wgpuTextureRelease(tex);
        } else {
            /* One error, about the first try. */
            bool right = s.errors == 1 && strstr(s.text, "made-up fault 1") && calls == CASES[k / 2].refuse;
            if (!right) printf("%s: %d errors, %d calls, %s\n", what, s.errors, calls, s.text);
            expect(what, right);
        }
        if (cp) wgpuComputePipelineRelease(cp);
        if (rp) wgpuRenderPipelineRelease(rp);
        wgpuBindGroupRelease(g); wgpuBufferRelease(out); wgpuBufferRelease(more); wgpuBufferRelease(read); wgpuBufferRelease(corners);
        wgpuPipelineLayoutRelease(pl); wgpuBindGroupLayoutRelease(gl); wgpuShaderModuleRelease(m); wgpuQueueRelease(q); wgpuDeviceRelease(d);
    }
    method_setImplementation(compute, real_compute);
    method_setImplementation(render, real_render);
    method_setImplementation(library, real_library);
}

int main(int argc, char **argv) {
    alarm(75);
    instance = wgpuCreateInstance(NULL);
    wgpuInstanceRequestAdapter(instance, NULL, (WGPURequestAdapterCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = got_adapter, .userdata1 = &adapter});
    for (int i = 0; !adapter && i < 1000; i++) { wgpuInstanceProcessEvents(instance); usleep(1000); }
    if (!adapter) { fprintf(stderr, "no adapter\n"); return 2; }
    const struct { const char *name; void (*fn)(void); } PARTS[] = {{"memory", memory}, {"gpu", gpu}, {"drop", drop}, {"pipeline", second_try}};
    for (size_t p = 0; p < sizeof PARTS / sizeof PARTS[0]; p++) {
        bool run = argc < 2;
        for (int a = 1; a < argc; a++) run |= !strcmp(argv[a], PARTS[p].name);
        if (run) PARTS[p].fn();
    }
    wgpuAdapterRelease(adapter);
    wgpuInstanceRelease(instance);
    return failures;
}
