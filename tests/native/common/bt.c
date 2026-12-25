#include "bt.h"
#include <libgen.h>
#include <stdatomic.h>
#include <time.h>

double bt_now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

WGPUStringView bt_sv(const char *s) { return (WGPUStringView){s, s ? strlen(s) : 0}; }

static void die(const char *what, WGPUStringView m) {
    fprintf(stderr, "%s: %.*s\n", what, (int)(m.length == WGPU_STRLEN ? strlen(m.data) : m.length), m.data ? m.data : "");
    exit(2);
}

BtArgs bt_args(int argc, char **argv, uint32_t w, uint32_t h, uint32_t frames, uint32_t samples) {
    BtArgs a = {w, h, frames, samples, NULL};
    for (int i = 1; i < argc; i += 2) {
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!v) { fprintf(stderr, "missing value for %s\n", argv[i]); exit(2); }
        if (!strcmp(argv[i], "--out")) a.out = v;
        else if (!strcmp(argv[i], "--frames")) a.frames = (uint32_t)strtoul(v, NULL, 10);
        else if (!strcmp(argv[i], "--samples")) a.samples = (uint32_t)strtoul(v, NULL, 10);
        else if (!strcmp(argv[i], "--size")) {
            if (sscanf(v, "%ux%u", &a.width, &a.height) != 2) { fprintf(stderr, "bad --size %s\n", v); exit(2); }
        } else { fprintf(stderr, "unknown option %s\n", argv[i]); exit(2); }
    }
    return a;
}

static void on_adapter(WGPURequestAdapterStatus s, WGPUAdapter ad, WGPUStringView m, void *u1, void *u2) {
    (void)u2;
    if (s != WGPURequestAdapterStatus_Success) die("no adapter", m);
    *(WGPUAdapter *)u1 = ad;
}
static void on_device(WGPURequestDeviceStatus s, WGPUDevice d, WGPUStringView m, void *u1, void *u2) {
    (void)u2;
    if (s != WGPURequestDeviceStatus_Success) die("no device", m);
    *(WGPUDevice *)u1 = d;
}
static atomic_int g_errors;
static void on_error(WGPUDevice const *d, WGPUErrorType t, WGPUStringView m, void *u1, void *u2) {
    (void)d; (void)u1; (void)u2;
    g_errors++;
    fprintf(stderr, "GPU error (type %d): %.*s\n", (int)t, (int)m.length, m.data);
}

Bt bt_open(void) {
    Bt bt = {0};
    bt.instance = wgpuCreateInstance(NULL);
    WGPURequestAdapterOptions ao = {.powerPreference = WGPUPowerPreference_HighPerformance};
    wgpuInstanceRequestAdapter(bt.instance, &ao, (WGPURequestAdapterCallbackInfo){
        .mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_adapter, .userdata1 = &bt.adapter});
    while (!bt.adapter) wgpuInstanceProcessEvents(bt.instance);
    WGPULimits limits = {0};
    wgpuAdapterGetLimits(bt.adapter, &limits);
    limits.nextInChain = NULL;
    WGPUFeatureName features[8];
    size_t nf = 0;
    if (wgpuAdapterHasFeature(bt.adapter, WGPUFeatureName_TimestampQuery)) { features[nf++] = WGPUFeatureName_TimestampQuery; bt.has_timestamps = true; }
    WGPUFeatureName inside = (WGPUFeatureName)WGPUNativeFeature_TimestampQueryInsideEncoders;
    if (wgpuAdapterHasFeature(bt.adapter, inside)) features[nf++] = inside;
    if (wgpuAdapterHasFeature(bt.adapter, WGPUFeatureName_Float32Filterable)) features[nf++] = WGPUFeatureName_Float32Filterable;
    if (wgpuAdapterHasFeature(bt.adapter, WGPUFeatureName_IndirectFirstInstance)) features[nf++] = WGPUFeatureName_IndirectFirstInstance;
    WGPUDeviceDescriptor dd = {
        .label = bt_sv("bt device"), .requiredFeatureCount = nf, .requiredFeatures = features, .requiredLimits = &limits,
        .uncapturedErrorCallbackInfo = {.callback = on_error}};
    wgpuAdapterRequestDevice(bt.adapter, &dd, (WGPURequestDeviceCallbackInfo){
        .mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_device, .userdata1 = &bt.device});
    while (!bt.device) wgpuInstanceProcessEvents(bt.instance);
    bt.queue = wgpuDeviceGetQueue(bt.device);
    return bt;
}

int bt_errors(void) { return g_errors; }

int bt_finish(Bt *bt, const char *scene, const BtArgs *a, double cpu, double wall, uint64_t draws, uint64_t dispatches) {
    bt->errors = bt_errors();
    printf("{\"scene\":\"%s\",\"width\":%u,\"height\":%u,\"frames\":%u,\"cpu_ms_per_frame\":%.4f,\"wall_ms_per_frame\":%.4f,"
           "\"draws\":%llu,\"dispatches\":%llu,\"errors\":%d}\n",
           scene, a->width, a->height, a->frames, cpu, wall, (unsigned long long)draws, (unsigned long long)dispatches, bt->errors);
    wgpuQueueRelease(bt->queue);
    wgpuDeviceRelease(bt->device);
    wgpuAdapterRelease(bt->adapter);
    wgpuInstanceRelease(bt->instance);
    return bt->errors ? 1 : 0;
}

char *bt_read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); exit(2); }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *s = malloc((size_t)n + 1);
    if (fread(s, 1, (size_t)n, f) != (size_t)n) { fprintf(stderr, "cannot read %s\n", path); exit(2); }
    s[n] = 0;
    fclose(f);
    return s;
}

WGPUShaderModule bt_shader(Bt *bt, const char *label, const char *wgsl) {
    WGPUShaderSourceWGSL src = {.chain = {.sType = WGPUSType_ShaderSourceWGSL}, .code = bt_sv(wgsl)};
    WGPUShaderModuleDescriptor d = {.nextInChain = &src.chain, .label = bt_sv(label)};
    return wgpuDeviceCreateShaderModule(bt->device, &d);
}

WGPUShaderModule bt_shader_file(Bt *bt, const char *name) {
    const char *dir = getenv("BT_SHADER_DIR");
    char here[1024], path[2048];
    if (!dir) {
        snprintf(here, sizeof here, "%s", __FILE__);
        snprintf(path, sizeof path, "%s/../scenes/%s", dirname(here), name);
    } else snprintf(path, sizeof path, "%s/%s", dir, name);
    char *text = bt_read_file(path);
    WGPUShaderModule m = bt_shader(bt, name, text);
    free(text);
    return m;
}

WGPUBuffer bt_buffer(Bt *bt, const char *label, uint64_t size, WGPUBufferUsage usage, const void *data) {
    WGPUBufferDescriptor d = {.label = bt_sv(label), .size = (size + 3) & ~3ull, .usage = usage | WGPUBufferUsage_CopyDst};
    WGPUBuffer b = wgpuDeviceCreateBuffer(bt->device, &d);
    if (data) wgpuQueueWriteBuffer(bt->queue, b, 0, data, (size_t)d.size);
    return b;
}

WGPUTexture bt_texture(Bt *bt, const char *label, uint32_t w, uint32_t h, uint32_t layers, uint32_t mips, uint32_t samples, WGPUTextureFormat f, WGPUTextureUsage usage) {
    WGPUTextureDescriptor d = {.label = bt_sv(label), .usage = usage, .dimension = WGPUTextureDimension_2D,
                               .size = {w, h, layers}, .format = f, .mipLevelCount = mips, .sampleCount = samples};
    return wgpuDeviceCreateTexture(bt->device, &d);
}

WGPUComputePipeline bt_compute(Bt *bt, const char *label, WGPUShaderModule m, const char *entry, WGPUPipelineLayout layout) {
    WGPUComputePipelineDescriptor d = {.label = bt_sv(label), .layout = layout, .compute = {.module = m, .entryPoint = bt_sv(entry)}};
    return wgpuDeviceCreateComputePipeline(bt->device, &d);
}

void bt_submit(Bt *bt, WGPUCommandEncoder enc) {
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, NULL);
    wgpuQueueSubmit(bt->queue, 1, &cb);
    wgpuCommandBufferRelease(cb);
    wgpuCommandEncoderRelease(enc);
}

void bt_wait(Bt *bt) { wgpuDevicePoll(bt->device, true, NULL); }

static void on_map(WGPUMapAsyncStatus s, WGPUStringView m, void *u1, void *u2) {
    (void)u2;
    if (s != WGPUMapAsyncStatus_Success) die("map failed", m);
    *(atomic_bool *)u1 = true;
}

static void *map_and_copy(Bt *bt, WGPUBuffer b, uint64_t size) {
    atomic_bool done = false; /* the callback can come in another thread's poll */
    wgpuBufferMapAsync(b, WGPUMapMode_Read, 0, (size_t)size, (WGPUBufferMapCallbackInfo){
        .mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_map, .userdata1 = &done});
    while (!done) wgpuDevicePoll(bt->device, true, NULL);
    void *out = malloc((size_t)size);
    memcpy(out, wgpuBufferGetConstMappedRange(b, 0, (size_t)size), (size_t)size);
    wgpuBufferUnmap(b);
    return out;
}

void *bt_read_buffer(Bt *bt, WGPUBuffer src, uint64_t offset, uint64_t size) {
    WGPUBuffer rb = bt_buffer(bt, "readback", size, WGPUBufferUsage_MapRead, NULL);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt->device, NULL);
    wgpuCommandEncoderCopyBufferToBuffer(e, src, offset, rb, 0, (size + 3) & ~3ull);
    bt_submit(bt, e);
    void *out = map_and_copy(bt, rb, (size + 3) & ~3ull);
    wgpuBufferRelease(rb);
    return out;
}

void *bt_read_texture(Bt *bt, WGPUTexture t, uint32_t w, uint32_t h, uint32_t bpp) {
    uint32_t row = (w * bpp + 255) & ~255u;
    WGPUBuffer rb = bt_buffer(bt, "readback", (uint64_t)row * h, WGPUBufferUsage_MapRead, NULL);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt->device, NULL);
    WGPUTexelCopyTextureInfo src = {.texture = t, .aspect = WGPUTextureAspect_All};
    WGPUTexelCopyBufferInfo dst = {.buffer = rb, .layout = {.bytesPerRow = row, .rowsPerImage = h}};
    wgpuCommandEncoderCopyTextureToBuffer(e, &src, &dst, &(WGPUExtent3D){w, h, 1});
    bt_submit(bt, e);
    uint8_t *raw = map_and_copy(bt, rb, (uint64_t)row * h);
    wgpuBufferRelease(rb);
    for (uint32_t y = 1; y < h; y++) memmove(raw + (size_t)y * w * bpp, raw + (size_t)y * row, (size_t)w * bpp);
    return raw;
}

static uint32_t crc_table[256];
static uint32_t crc_run(uint32_t c, const uint8_t *p, size_t n) {
    if (!crc_table[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t k = i; for (int j = 0; j < 8; j++) k = k & 1 ? 0xedb88320u ^ (k >> 1) : k >> 1; crc_table[i] = k; }
    while (n--) c = crc_table[(c ^ *p++) & 255] ^ (c >> 8);
    return c;
}
static void be32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void png_chunk(FILE *f, const char *type, const uint8_t *data, size_t n) {
    uint8_t b[8];
    be32(b, (uint32_t)n);
    memcpy(b + 4, type, 4);
    fwrite(b, 1, 8, f);
    if (n) fwrite(data, 1, n, f);
    be32(b, ~crc_run(crc_run(~0u, b + 4, 4), data, n));
    fwrite(b, 1, 4, f);
}

void bt_save_raw(const BtArgs *a, const char *name, const void *data, size_t size) {
    if (!a->out) return;
    char path[2048];
    snprintf(path, sizeof path, "%s.%s.raw", a->out, name);
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(data, 1, size, f) != size) { fprintf(stderr, "cannot write %s\n", path); exit(2); }
    fclose(f);
}

void bt_save_rgba8(const BtArgs *a, const void *rgba, uint32_t w, uint32_t h) {
    if (!a->out) return;
    char path[2048];
    snprintf(path, sizeof path, "%s.raw", a->out);
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(rgba, 4, (size_t)w * h, f) != (size_t)w * h) { fprintf(stderr, "cannot write %s\n", path); exit(2); }
    fclose(f);
    /* PNG with stored (uncompressed) deflate blocks, so no library is needed. */
    size_t line = (size_t)w * 4 + 1, raw_n = line * h, cap = raw_n + (raw_n / 65535 + 1) * 5 + 6, o = 0;
    uint8_t *raw = malloc(raw_n), *z = malloc(cap);
    for (uint32_t y = 0; y < h; y++) {
        raw[y * line] = 0;
        memcpy(raw + y * line + 1, (const uint8_t *)rgba + (size_t)y * w * 4, (size_t)w * 4);
        for (uint32_t x = 0; x < w; x++) raw[y * line + 1 + x * 4 + 3] = 255;
    }
    z[o++] = 0x78; z[o++] = 1;
    for (size_t i = 0; i < raw_n; i += 65535) {
        size_t n = raw_n - i < 65535 ? raw_n - i : 65535;
        z[o++] = i + n == raw_n;
        z[o++] = (uint8_t)n; z[o++] = (uint8_t)(n >> 8); z[o++] = (uint8_t)~n; z[o++] = (uint8_t)(~n >> 8);
        memcpy(z + o, raw + i, n);
        o += n;
    }
    uint32_t s1 = 1, s2 = 0;
    for (size_t i = 0; i < raw_n; i++) { s1 = (s1 + raw[i]) % 65521; s2 = (s2 + s1) % 65521; }
    be32(z + o, s2 << 16 | s1);
    o += 4;
    snprintf(path, sizeof path, "%s.png", a->out);
    f = fopen(path, "wb");
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    uint8_t ihdr[13] = {0};
    be32(ihdr, w);
    be32(ihdr + 4, h);
    ihdr[8] = 8;
    ihdr[9] = 6;
    png_chunk(f, "IHDR", ihdr, 13);
    png_chunk(f, "IDAT", z, o);
    png_chunk(f, "IEND", NULL, 0);
    fclose(f);
    free(raw);
    free(z);
}

uint32_t bt_rand(uint32_t *s) { uint32_t x = *s ? *s : 1; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return *s = x; }
float bt_randf(uint32_t *s) { return (float)(bt_rand(s) >> 8) / 16777216.0f; }

BtMat4 bt_mul(BtMat4 a, BtMat4 b) {
    BtMat4 r;
    for (int c = 0; c < 4; c++) for (int i = 0; i < 4; i++) {
        float v = 0;
        for (int k = 0; k < 4; k++) v += a.m[k * 4 + i] * b.m[c * 4 + k];
        r.m[c * 4 + i] = v;
    }
    return r;
}
BtMat4 bt_perspective(float fovy, float aspect, float n, float f) {
    float t = 1.0f / tanf(fovy * 0.5f);
    return (BtMat4){{t / aspect, 0, 0, 0, 0, t, 0, 0, 0, 0, f / (n - f), -1, 0, 0, n * f / (n - f), 0}};
}
BtMat4 bt_ortho(float l, float r, float b, float t, float n, float f) {
    return (BtMat4){{2 / (r - l), 0, 0, 0, 0, 2 / (t - b), 0, 0, 0, 0, 1 / (n - f), 0, (l + r) / (l - r), (t + b) / (b - t), n / (n - f), 1}};
}
static void norm3(float v[3]) { float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); v[0] /= l; v[1] /= l; v[2] /= l; }
static void cross3(const float a[3], const float b[3], float o[3]) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }
BtMat4 bt_look_at(const float eye[3], const float at[3], const float up[3]) {
    float z[3] = {eye[0] - at[0], eye[1] - at[1], eye[2] - at[2]}, x[3], y[3];
    norm3(z);
    cross3(up, z, x);
    norm3(x);
    cross3(z, x, y);
    return (BtMat4){{x[0], y[0], z[0], 0, x[1], y[1], z[1], 0, x[2], y[2], z[2], 0,
                     -(x[0] * eye[0] + x[1] * eye[1] + x[2] * eye[2]), -(y[0] * eye[0] + y[1] * eye[1] + y[2] * eye[2]),
                     -(z[0] * eye[0] + z[1] * eye[1] + z[2] * eye[2]), 1}};
}
BtMat4 bt_inverse(BtMat4 in) {
    double a[4][8];
    for (int r = 0; r < 4; r++) for (int c = 0; c < 8; c++) a[r][c] = c < 4 ? in.m[c * 4 + r] : (c - 4 == r);
    for (int i = 0; i < 4; i++) {
        int p = i;
        for (int r = i + 1; r < 4; r++) if (fabs(a[r][i]) > fabs(a[p][i])) p = r;
        for (int c = 0; c < 8; c++) { double t = a[i][c]; a[i][c] = a[p][c]; a[p][c] = t; }
        double d = a[i][i];
        for (int c = 0; c < 8; c++) a[i][c] /= d;
        for (int r = 0; r < 4; r++) if (r != i) { double k = a[r][i]; for (int c = 0; c < 8; c++) a[r][c] -= k * a[i][c]; }
    }
    BtMat4 o;
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) o.m[c * 4 + r] = (float)a[r][c + 4];
    return o;
}
