/* Buffers: mapping in every mode, mapped at creation, partial maps, the order of queue writes
 * against submits, zeroed memory, getters. */
#include "cf.h"

typedef struct { int calls, status; } Map;
static void on_map(WGPUMapAsyncStatus s, WGPUStringView m, void *u1, void *u2) { (void)m; (void)u2; ((Map *)u1)->calls++; ((Map *)u1)->status = (int)s; }
static const char *map_status(const Map *m) {
    static char b[2][40];
    static int k;
    k ^= 1;
    const char *s = m->status == WGPUMapAsyncStatus_Success ? "success" : m->status == WGPUMapAsyncStatus_CallbackCancelled ? "cancelled" : m->status == WGPUMapAsyncStatus_Error ? "error" : m->status == WGPUMapAsyncStatus_Aborted ? "aborted" : "none";
    snprintf(b[k], sizeof b[k], m->calls > 1 ? "%s x%d" : "%s", s, m->calls);
    return b[k];
}
static WGPUBuffer raw_buffer(uint64_t size, WGPUBufferUsage u, bool mapped) {
    return wgpuDeviceCreateBuffer(g.device, &(WGPUBufferDescriptor){.size = size, .usage = u, .mappedAtCreation = mapped});
}
static void map(WGPUBuffer b, WGPUMapMode mode, size_t off, size_t size, Map *m) {
    wgpuBufferMapAsync(b, mode, off, size, (WGPUBufferMapCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_map, .userdata1 = m});
}

static void map_read(uint32_t i0) {
    (void)i0;
    uint8_t in[1024];
    cf_fill(in, sizeof in, 5);
    WGPUBuffer b = raw_buffer(1024, WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, false);
    wgpuQueueWriteBuffer(g.queue, b, 0, in, 1024);
    wgpuQueueSubmit(g.queue, 0, NULL);
    Map m = {0};
    map(b, WGPUMapMode_Read, 0, 1024, &m);
    cf_out("before-poll", "%s", map_status(&m));
    bt_wait(&g);
    cf_out("after-poll", "%s", map_status(&m));
    cf_expect("whole", wgpuBufferGetConstMappedRange(b, 0, 1024), in, 1024);
    cf_expect("part", wgpuBufferGetConstMappedRange(b, 256, 100), in + 256, 100);
    cf_expect("rest", wgpuBufferGetConstMappedRange(b, 512, WGPU_WHOLE_MAP_SIZE), in + 512, 512);
    wgpuBufferUnmap(b);
    /* Again, only a piece: ranges still count from the start of the buffer. */
    m = (Map){0};
    map(b, WGPUMapMode_Read, 512, 128, &m);
    bt_wait(&g);
    cf_out("partial", "%s", map_status(&m));
    cf_expect("partial-data", wgpuBufferGetConstMappedRange(b, 512, 128), in + 512, 128);
    cf_expect("partial-inner", wgpuBufferGetConstMappedRange(b, 520, 16), in + 520, 16);
    wgpuBufferUnmap(b);
    wgpuBufferRelease(b);
}
static void map_write(uint32_t i0) {
    (void)i0;
    WGPUBuffer b = raw_buffer(256, WGPUBufferUsage_MapWrite | WGPUBufferUsage_CopySrc, false);
    uint8_t want[256] = {0};
    Map m = {0};
    map(b, WGPUMapMode_Write, 0, 256, &m);
    bt_wait(&g);
    cf_out("whole", "%s", map_status(&m));
    cf_expect("starts-zero", wgpuBufferGetMappedRange(b, 0, 256), want, 256);
    cf_fill(want, 256, 8);
    memcpy(wgpuBufferGetMappedRange(b, 0, 256), want, 256);
    wgpuBufferUnmap(b);
    void *p = bt_read_buffer(&g, b, 0, 256);
    cf_expect("whole-data", p, want, 256);
    free(p);
    m = (Map){0};
    map(b, WGPUMapMode_Write, 64, 32, &m);
    bt_wait(&g);
    memset(wgpuBufferGetMappedRange(b, 72, 16), 0xab, 16);
    memset(want + 72, 0xab, 16);
    wgpuBufferUnmap(b);
    p = bt_read_buffer(&g, b, 0, 256);
    cf_expect("partial-data", p, want, 256);
    free(p);
    wgpuBufferRelease(b);
}
static void mapped_at_creation(uint32_t n) {
    const WGPUBufferUsage U[] = {CF_BUF, WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, WGPUBufferUsage_MapWrite | WGPUBufferUsage_CopySrc, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopySrc, WGPUBufferUsage_CopySrc};
    cf_name("mapped-at-creation/%s", (const char *[]){"gpu", "map-read", "map-write", "uniform", "copy-src-large"}[n]);
    uint32_t size = n == 4 ? 1 << 20 : 512;
    WGPUBuffer b = raw_buffer(size, U[n], true);
    uint8_t *want = calloc(1, size);
    cf_expect("starts-zero", wgpuBufferGetMappedRange(b, 0, size), want, size);
    cf_fill(want + 8, size / 2, 21);
    memcpy(wgpuBufferGetMappedRange(b, 8, size / 2), want + 8, size / 2);
    wgpuBufferUnmap(b);
    if (n == 1) {
        Map m = {0};
        map(b, WGPUMapMode_Read, 0, size, &m);
        bt_wait(&g);
        cf_expect("data", wgpuBufferGetConstMappedRange(b, 0, size), want, size);
        wgpuBufferUnmap(b);
        wgpuQueueSubmit(g.queue, 0, NULL);
        map(b, WGPUMapMode_Read, 0, size, &m);
        bt_wait(&g);
        cf_expect("data-after-submit", wgpuBufferGetConstMappedRange(b, 0, size), want, size);
    } else {
        void *p = bt_read_buffer(&g, b, 0, size);
        cf_expect("data", p, want, size);
        free(p);
    }
    free(want);
    wgpuBufferRelease(b);
}
/* What the callback says when the buffer is unmapped, destroyed or released first. */
static void map_interrupted(uint32_t n) {
    cf_name("map-interrupted/%s", (const char *[]){"unmap", "destroy", "release", "device-destroy", "map-twice"}[n]);
    WGPUBuffer b = raw_buffer(256, WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, false);
    Map m = {0}, m2 = {0};
    map(b, WGPUMapMode_Read, 0, 256, &m);
    if (n == 0) wgpuBufferUnmap(b);
    if (n == 1) wgpuBufferDestroy(b);
    if (n == 2) wgpuBufferRelease(b);
    if (n == 4) { map(b, WGPUMapMode_Read, 0, 256, &m2); cf_out("second", "%s", map_status(&m2)); }
    if (n == 3) {
        WGPUDevice d = cf_open_device(false);
        WGPUBuffer c = wgpuDeviceCreateBuffer(d, &(WGPUBufferDescriptor){.size = 256, .usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst});
        map(c, WGPUMapMode_Read, 0, 256, &m2);
        wgpuDeviceDestroy(d);
        wgpuInstanceProcessEvents(g.instance);
        cf_out("on-that-device", "%s", map_status(&m2));
        wgpuBufferRelease(c);
        wgpuDeviceRelease(d);
    }
    cf_out("at-once", "%s", map_status(&m));
    bt_wait(&g);
    cf_out("after-poll", "%s", map_status(&m));
    if (n != 2) wgpuBufferRelease(b);
}
/* A map started before the submit that writes the buffer must wait for work submitted earlier. */
static void map_order(uint32_t i0) {
    (void)i0;
    WGPUBuffer s = cf_buf(1 << 20, NULL), b = raw_buffer(1 << 20, WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, false);
    cf_run("@group(0) @binding(0) var<storage, read_write> o: array<u32>;\n@compute @workgroup_size(64) fn main(@builtin(global_invocation_id) i: vec3u) { var x = i.x; for (var k = 0u; k < 2000u; k++) { x = x * 1664525u + 1013904223u; } o[i.x] = x; }\n",
           (WGPUBindGroupEntry[]){CF_BIND_BUF(0, s)}, 1, 4096, 1, 1);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    wgpuCommandEncoderCopyBufferToBuffer(e, s, 0, b, 0, 1 << 20);
    bt_submit(&g, e);
    Map m = {0};
    map(b, WGPUMapMode_Read, 0, 1 << 20, &m);
    bt_wait(&g);
    const uint32_t *p = wgpuBufferGetConstMappedRange(b, 0, 1 << 20);
    uint32_t want[4], at[4] = {0, 1, 1000, (1 << 18) - 1}, got[4];
    for (int i = 0; i < 4; i++) { uint32_t x = at[i]; for (int k = 0; k < 2000; k++) x = x * 1664525u + 1013904223u; want[i] = x; got[i] = p[at[i]]; }
    cf_expect(NULL, got, want, 16);
    wgpuBufferUnmap(b);
    wgpuBufferRelease(s); wgpuBufferRelease(b);
}

static void copy_into(WGPUBuffer from, WGPUBuffer to, uint64_t at) {
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    wgpuCommandEncoderCopyBufferToBuffer(e, from, 0, to, at, 4);
    bt_submit(&g, e);
}
/* Queue writes land after everything submitted before them and before everything submitted after. */
static void write_order(uint32_t i0) {
    (void)i0;
    WGPUBuffer v = cf_buf(4, NULL), o = cf_buf(32, NULL);
    uint32_t x = 1;
    wgpuQueueWriteBuffer(g.queue, v, 0, &x, 4);
    copy_into(v, o, 0);                                             /* 1 */
    x = 2; wgpuQueueWriteBuffer(g.queue, v, 0, &x, 4);
    x = 3; wgpuQueueWriteBuffer(g.queue, v, 0, &x, 4);
    copy_into(v, o, 4);                                             /* 3: the last write wins */
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    wgpuCommandEncoderCopyBufferToBuffer(e, v, 0, o, 8, 4);         /* 4: written after recording, before submitting */
    x = 4; wgpuQueueWriteBuffer(g.queue, v, 0, &x, 4);
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
    wgpuCommandEncoderRelease(e);
    wgpuQueueSubmit(g.queue, 1, &cb);
    wgpuCommandBufferRelease(cb);
    x = 5; wgpuQueueWriteBuffer(g.queue, v, 0, &x, 4);              /* must not reach the copy above */
    copy_into(v, o, 12);
    /* Two command buffers in one submit run in order. */
    WGPUCommandBuffer two[2];
    uint32_t six = 6;
    WGPUBuffer w = cf_buf(4, &six);
    for (int i = 0; i < 2; i++) {
        e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
        if (i == 0) wgpuCommandEncoderCopyBufferToBuffer(e, w, 0, v, 0, 4); else wgpuCommandEncoderCopyBufferToBuffer(e, v, 0, o, 16, 4);
        two[i] = wgpuCommandEncoderFinish(e, NULL);
        wgpuCommandEncoderRelease(e);
    }
    wgpuQueueSubmit(g.queue, 2, two);
    wgpuCommandBufferRelease(two[0]); wgpuCommandBufferRelease(two[1]);
    uint32_t *p = bt_read_buffer(&g, o, 0, 32);
    cf_expect("buffer", p, (uint32_t[]){1, 3, 4, 5, 6, 0, 0, 0}, 32);
    free(p);
    /* The same with a texture. */
    WGPUTexture t = cf_tex(1, 1, 1, 1, WGPUTextureFormat_R32Uint, WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst);
    for (uint32_t k = 0; k < 4; k++) {
        x = 10 + k;
        cf_write(t, 0, 0, 0, 0, 0, &x, 4, 1, 1, 1, 1);
        e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
        wgpuCommandEncoderCopyTextureToBuffer(e, &(WGPUTexelCopyTextureInfo){.texture = t, .aspect = WGPUTextureAspect_All}, &(WGPUTexelCopyBufferInfo){.buffer = o, .layout = {.offset = k * 4, .bytesPerRow = 256, .rowsPerImage = 1}}, &(WGPUExtent3D){1, 1, 1});
        bt_submit(&g, e);
    }
    x = 99; cf_write(t, 0, 0, 0, 0, 0, &x, 4, 1, 1, 1, 1);
    p = bt_read_buffer(&g, o, 0, 16);
    cf_expect("texture", p, (uint32_t[]){10, 11, 12, 13}, 16);
    free(p);
    wgpuTextureRelease(t); wgpuBufferRelease(v); wgpuBufferRelease(o); wgpuBufferRelease(w);
}
static void write_parts(uint32_t i0) {
    (void)i0;
    uint8_t w[2048], in[2048];
    cf_fill(w, sizeof w, 1);
    cf_fill(in, sizeof in, 2);
    WGPUBuffer b = cf_buf(sizeof w, w);
    const uint32_t P[][2] = {{0, 4}, {12, 100}, {2044, 4}, {512, 1024}, {600, 8}, {0, 0}};
    for (int i = 0; i < 6; i++) { wgpuQueueWriteBuffer(g.queue, b, P[i][0], in + i, P[i][1]); memcpy(w + P[i][0], in + i, P[i][1]); }
    void *p = bt_read_buffer(&g, b, 0, sizeof w);
    cf_expect(NULL, p, w, sizeof w);
    free(p);
    /* More data than any staging pool holds at once. */
    uint32_t big = 24u << 20;
    uint8_t *l = malloc(big);
    cf_fill(l, big, 3);
    WGPUBuffer lb = cf_buf(big, l);
    p = bt_read_buffer(&g, lb, 0, big);
    cf_expect("24-megabytes", p, l, big);
    free(p); free(l);
    wgpuBufferRelease(lb); wgpuBufferRelease(b);
}

/* Memory nobody wrote reads as zero, even where a freed resource left something behind. */
static void zeroed(uint32_t i0) {
    (void)i0;
    uint8_t *dirt = malloc(1 << 20), *z = calloc(1, 1 << 20);
    memset(dirt, 0xdd, 1 << 20);
    for (int i = 0; i < 4; i++) { WGPUBuffer d = cf_buf(1 << 20, dirt); wgpuQueueSubmit(g.queue, 0, NULL); bt_wait(&g); wgpuBufferRelease(d); }
    WGPUBuffer b = cf_buf(1 << 20, NULL);
    void *p = bt_read_buffer(&g, b, 0, 1 << 20);
    cf_expect("buffer", p, z, 1 << 20);
    free(p);
    /* Written in the middle only, then read by a shader. */
    WGPUBuffer c = cf_buf(1024, NULL), o = cf_buf(1024, NULL);
    uint32_t one = 1, want[256] = {0};
    want[100] = 1;
    wgpuQueueWriteBuffer(g.queue, c, 400, &one, 4);
    cf_run("@group(0) @binding(0) var<storage, read> a: array<u32, 256>;\n@group(0) @binding(1) var<storage, read_write> o: array<u32, 256>;\n@compute @workgroup_size(256) fn main(@builtin(local_invocation_index) i: u32) { o[i] = a[i]; }\n",
           (WGPUBindGroupEntry[]){CF_BIND_BUF(0, c), CF_BIND_BUF(1, o)}, 2, 1, 1, 1);
    p = bt_read_buffer(&g, o, 0, 1024);
    cf_expect("partly-written", p, want, 1024);
    free(p);
    for (int i = 0; i < 4; i++) { WGPUTexture d = cf_tex(512, 512, 1, 1, WGPUTextureFormat_RGBA8Uint, WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst); cf_write(d, 0, 0, 0, 0, 0, dirt, 2048, 512, 512, 512, 1); wgpuQueueSubmit(g.queue, 0, NULL); bt_wait(&g); wgpuTextureRelease(d); }
    WGPUTexture t = cf_tex(512, 512, 2, 2, WGPUTextureFormat_RGBA8Uint, WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst | WGPUTextureUsage_TextureBinding);
    p = cf_read(t, 0, 0, 0, 0, 1, 512, 512, 1, 2048, 512);
    cf_expect("texture-copied", p, z, 1 << 20);
    free(p);
    WGPUTextureView v = cf_view(t, WGPUTextureViewDimension_2D, 0, 1, 1, 0, 1);
    cf_run("@group(0) @binding(0) var t: texture_2d<u32>;\n@group(0) @binding(1) var<storage, read_write> o: array<u32, 256>;\n@compute @workgroup_size(256) fn main(@builtin(local_invocation_index) i: u32) { o[i] = textureLoad(t, vec2u(i, i), 0).r; }\n",
           (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, v), CF_BIND_BUF(1, o)}, 2, 1, 1, 1);
    p = bt_read_buffer(&g, o, 0, 1024);
    cf_expect("texture-loaded", p, z, 1024);
    free(p);
    /* Part of a layer written: the rest is still zero. */
    cf_write(t, 1, 10, 10, 1, 0, dirt, 40, 10, 10, 10, 1);
    uint8_t *q = cf_read(t, 0, 1, 0, 0, 1, 256, 256, 1, 1024, 256), *w = calloc(1, 1 << 18);
    for (int y = 10; y < 20; y++) memset(w + y * 1024 + 40, 0xdd, 40);
    cf_expect("texture-partly-written", q, w, 1 << 18);
    free(q); free(w);
    cf_run("var<workgroup> w: array<u32, 256>;\nvar<private> r: array<u32, 4>;\n@group(0) @binding(0) var<storage, read_write> o: array<u32, 256>;\n"
           "@compute @workgroup_size(256) fn main(@builtin(local_invocation_index) i: u32) { var f: array<vec4u, 3>; o[i] = w[i] + r[i % 4u] + f[i % 3u].y; }\n", (WGPUBindGroupEntry[]){CF_BIND_BUF(0, o)}, 1, 1, 1, 1);
    p = bt_read_buffer(&g, o, 0, 1024);
    cf_expect("shader-variables", p, z, 1024);
    free(p); free(z); free(dirt);
    wgpuTextureViewRelease(v); wgpuTextureRelease(t); wgpuBufferRelease(b); wgpuBufferRelease(c); wgpuBufferRelease(o);
}
static void getters(uint32_t i0) {
    (void)i0;
    WGPUBuffer b = raw_buffer(100, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst, false);
    cf_out("buffer", "size %llu usage 0x%llx", (unsigned long long)wgpuBufferGetSize(b), (unsigned long long)wgpuBufferGetUsage(b));
    WGPUTextureDescriptor d = {.usage = WGPUTextureUsage_CopyDst | WGPUTextureUsage_TextureBinding, .dimension = WGPUTextureDimension_3D, .size = {8, 6, 4}, .format = WGPUTextureFormat_RG8Uint, .mipLevelCount = 2, .sampleCount = 1};
    WGPUTexture t = wgpuDeviceCreateTexture(g.device, &d);
    cf_out("texture", "%ux%ux%u mips %u samples %u format %d dimension %d usage 0x%llx", wgpuTextureGetWidth(t), wgpuTextureGetHeight(t), wgpuTextureGetDepthOrArrayLayers(t), wgpuTextureGetMipLevelCount(t), wgpuTextureGetSampleCount(t),
           (int)wgpuTextureGetFormat(t), (int)wgpuTextureGetDimension(t), (unsigned long long)wgpuTextureGetUsage(t));
    WGPUQuerySet q = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 7});
    cf_out("query-set", "type %d count %u", (int)wgpuQuerySetGetType(q), wgpuQuerySetGetCount(q));
    wgpuQuerySetRelease(q); wgpuTextureRelease(t); wgpuBufferRelease(b);
}
static void map_state(uint32_t i0) {
    (void)i0;
    WGPUBuffer b = raw_buffer(16, WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, true);
    cf_out(NULL, "%d", (int)wgpuBufferGetMapState(b));
    wgpuBufferRelease(b);
}
static void mapped_range_calls(uint32_t n) {
    cf_name("mapped-range-calls/%s", n ? "read" : "write");
    WGPUBuffer b = raw_buffer(16, CF_BUF, true);
    uint32_t v[4] = {1, 2, 3, 4};
    WGPUStatus s = n ? wgpuBufferReadMappedRange(b, 0, v, 16) : wgpuBufferWriteMappedRange(b, 0, v, 16);
    cf_out(NULL, "status %d, %u %u %u %u", (int)s, v[0], v[1], v[2], v[3]);
    wgpuBufferUnmap(b);
    wgpuBufferRelease(b);
}

static const CfCheck CHECKS[] = {{"map-read", map_read, 0}, {"map-write", map_write, 0}, {"mapped-at-creation", mapped_at_creation, 5}, {"map-interrupted", map_interrupted, 5}, {"map-order", map_order, 0},
                                 {"write-order", write_order, 0}, {"write-parts", write_parts, 0}, {"zeroed", zeroed, 0}, {"getters", getters, 0}, {"map-state", map_state, 0}, {"mapped-range-calls", mapped_range_calls, 2}};
CF_GROUP(cf_buffer, CHECKS, false);
