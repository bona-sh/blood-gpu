/* What happens when things go wrong in a long session: requests no memory can hold, a GPU command buffer that
 * fails, devices dropped with work running. Prints one line per result; the exit code is the number of failures.
 *   faults [memory] [gpu] [drop]
 * "memory" and "drop" run unchanged on the official library, whose lines can be compared. "gpu" makes Metal report a
 * timeout that didn't happen; the official library waits forever there. It also calls a lack of memory a validation
 * error, because it looks for the cause in the wrong place; webgpu.h has
 * a type of its own for it. */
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

int main(int argc, char **argv) {
    alarm(75);
    instance = wgpuCreateInstance(NULL);
    wgpuInstanceRequestAdapter(instance, NULL, (WGPURequestAdapterCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = got_adapter, .userdata1 = &adapter});
    for (int i = 0; !adapter && i < 1000; i++) { wgpuInstanceProcessEvents(instance); usleep(1000); }
    if (!adapter) { fprintf(stderr, "no adapter\n"); return 2; }
    const struct { const char *name; void (*fn)(void); } PARTS[] = {{"memory", memory}, {"gpu", gpu}, {"drop", drop}};
    for (size_t p = 0; p < sizeof PARTS / sizeof PARTS[0]; p++) {
        bool run = argc < 2;
        for (int a = 1; a < argc; a++) run |= !strcmp(argv[a], PARTS[p].name);
        if (run) PARTS[p].fn();
    }
    wgpuAdapterRelease(adapter);
    wgpuInstanceRelease(instance);
    return failures;
}
