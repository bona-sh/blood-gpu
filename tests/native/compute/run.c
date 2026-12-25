/* Runs every shader file given as an argument (WGSL, SPIR-V, or GLSL that starts with #version) and prints one line for each:
 *   <name> ok hash=<fnv64> nz=<nonzero_count> <idx>=<hex> ... [| <what> hash=... nz=... ...]
 *   <name> error: <message>
 *
 * A shader finds 256 input words at @group(0) @binding(0) (read-only storage, see fill_input), writes up to 1024 words at
 * @binding(1) (storage), and has input words 128..255 as a uniform buffer at @binding(2). Its entry point is `main`, or `vs`
 * and `fs` for one that draws. The comments at the top of the file say what else it needs:
 *   // dispatch: X Y Z
 *   // override: NAME=VALUE
 *   // draw: VERTICES [INSTANCES]                draw triangles over 16x16 pixels instead of a dispatch
 *   // target: FORMAT [SAMPLES]                  the next colour target (default: one of rgba32float)
 *   // texture: BINDING DIMENSION FORMAT WxHxLAYERS [mips=N] [samples=N] [write|read|read_write]      in @group(1)
 *   // sampler: BINDING [linear] [repeat|mirror] [compare=less|greater|less-equal|...]                in @group(1)
 * Textures hold a pattern that depends only on the texel; targets and storage textures are printed after the buffer.
 */
#include <errno.h>
#include <math.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <webgpu/webgpu.h>
#include <webgpu/wgpu.h>

extern char **environ;

enum {
    INPUT_WORDS = 256,
    OUTPUT_WORDS = 1024,
    MAX_OVERRIDES = 16,
    MAX_BINDINGS = 12,
    MAX_TARGETS = 4,
    SIDE = 16, /* pixels of a target in each direction, and the most a texture may have */
    ROW = 256, /* bytes of a texture row in a buffer */
    CASE_TIMEOUT_SEC = 60,
    MAX_LINE = 1 << 16
};

static WGPUStringView sv(const char *s) {
    return (WGPUStringView){s, s ? strlen(s) : 0};
}

static uint32_t f32_bits(float v) {
    uint32_t u = 0;
    memcpy(&u, &v, sizeof u);
    return u;
}

/* Deterministic 256-word input buffer layout:
 *   [0..31]    integer and bit-pattern edge values (0, 1, 0xffffffff, 0x80000000, ...)
 *   [32..63]   f32 bit patterns (0.0, -0.0, +-1, +-2, +-0.5, ..., +-2^31, 2^32, +-1e20, +-inf, qNaN)
 *   [64..127]  small exact unsigned integers 0..63
 *   [128..191] small exact f32 values: (i - 160) * 0.25f, spanning -8.0f .. +7.75f
 *   [192..255] deterministic xorshift32 pseudo-random u32 values
 */
static void fill_input(uint32_t in[INPUT_WORDS]) {
    static const uint32_t int_edges[32] = {
        0x00000000u, /* 0:  0 */
        0x00000001u, /* 1:  1 */
        0xffffffffu, /* 2:  -1 / UINT_MAX */
        0x80000000u, /* 3:  INT_MIN */
        0x7fffffffu, /* 4:  INT_MAX */
        0x00000002u, /* 5:  2 */
        0x00000003u, /* 6:  3 */
        0x00000004u, /* 7:  4 */
        0x00000007u, /* 8:  7 */
        0x00000008u, /* 9:  8 */
        0x0000000fu, /* 10: 15 */
        0x00000010u, /* 11: 16 */
        0x0000001fu, /* 12: 31 */
        0x00000020u, /* 13: 32 */
        0x00000021u, /* 14: 33 */
        0x0000003fu, /* 15: 63 */
        0xfffffffeu, /* 16: -2 */
        0xfffffffdu, /* 17: -3 */
        0xfffffff9u, /* 18: -7 */
        0xfffffff0u, /* 19: -16 */
        0x12345678u, /* 20: mixed nibbles */
        0xdeadbeefu, /* 21: mixed high-bit */
        0x55555555u, /* 22: alternating 01 */
        0xaaaaaaaau, /* 23: alternating 10 */
        0x0000ffffu, /* 24: low half */
        0xffff0000u, /* 25: high half */
        0x00ff00ffu, /* 26: alternating bytes */
        0xff00ff00u, /* 27: alternating bytes inv */
        0x01020304u, /* 28: ascending bytes */
        0x80000001u, /* 29: INT_MIN + 1 */
        0x40000000u, /* 30: 2^30 */
        0x00010000u  /* 31: 65536 */
    };
    for (uint32_t i = 0; i < 32; i++) in[i] = int_edges[i];

    in[32] = 0x00000000u;              /* +0.0f */
    in[33] = 0x80000000u;              /* -0.0f */
    in[34] = f32_bits(1.0f);
    in[35] = f32_bits(-1.0f);
    in[36] = f32_bits(2.0f);
    in[37] = f32_bits(-2.0f);
    in[38] = f32_bits(0.5f);
    in[39] = f32_bits(-0.5f);
    in[40] = f32_bits(0.25f);
    in[41] = f32_bits(-0.25f);
    in[42] = f32_bits(1.5f);
    in[43] = f32_bits(-1.5f);
    in[44] = f32_bits(3.0f);
    in[45] = f32_bits(-3.0f);
    in[46] = f32_bits(4.0f);
    in[47] = f32_bits(8.0f);
    in[48] = f32_bits(16.0f);
    in[49] = f32_bits(0.125f);
    in[50] = f32_bits(12.5f);
    in[51] = f32_bits(-3.75f);
    in[52] = f32_bits(100.0f);
    in[53] = f32_bits(-100.0f);
    in[54] = f32_bits(1000.0f);
    in[55] = f32_bits(65536.0f);
    in[56] = f32_bits(2147483648.0f);  /* 2^31 */
    in[57] = f32_bits(-2147483648.0f); /* -2^31 */
    in[58] = f32_bits(4294967296.0f);  /* 2^32 */
    in[59] = f32_bits(1e20f);
    in[60] = f32_bits(-1e20f);
    in[61] = 0x7f800000u;              /* +inf */
    in[62] = 0xff800000u;              /* -inf */
    in[63] = 0x7fc00000u;              /* qNaN */

    for (uint32_t i = 0; i < 64; i++) in[64 + i] = i;
    for (uint32_t i = 0; i < 64; i++) in[128 + i] = f32_bits((float)((int)i - 32) * 0.25f);

    uint32_t s = 0x9e3779b9u;
    for (uint32_t i = 0; i < 64; i++) {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        in[192 + i] = s;
    }
}

/* ---- Error capture ---- */
static volatile int g_err_count;
static char g_err_msg[512];

static void sanitize_error(const char *src, size_t len) {
    size_t j = 0;
    bool prev_space = true;
    for (size_t i = 0; i < len && j + 1 < sizeof g_err_msg; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '\r' || c == '\n' || c == '\t' || c == ' ') {
            if (!prev_space) {
                g_err_msg[j++] = ' ';
                prev_space = true;
            }
        } else if (c >= 32 && c < 127) {
            g_err_msg[j++] = (char)c;
            prev_space = false;
        }
    }
    while (j > 0 && g_err_msg[j - 1] == ' ') j--;
    g_err_msg[j] = '\0';
}

static void on_error(WGPUDevice const *d, WGPUErrorType t, WGPUStringView m, void *u1, void *u2) {
    (void)d; (void)t; (void)u1; (void)u2;
    if (g_err_count++ == 0) {
        size_t len = (m.length == WGPU_STRLEN) ? (m.data ? strlen(m.data) : 0) : m.length;
        if (m.data && len > 0) sanitize_error(m.data, len);
        else snprintf(g_err_msg, sizeof g_err_msg, "error type %d", (int)t);
    }
}

static void on_lost(WGPUDevice const *d, WGPUDeviceLostReason r, WGPUStringView m, void *u1, void *u2) {
    (void)d; (void)r; (void)m; (void)u1; (void)u2;
}

static void on_adapter(WGPURequestAdapterStatus s, WGPUAdapter a, WGPUStringView m, void *u1, void *u2) {
    (void)m; (void)u2;
    *(WGPUAdapter *)u1 = (s == WGPURequestAdapterStatus_Success) ? a : NULL;
}

static void on_device(WGPURequestDeviceStatus s, WGPUDevice d, WGPUStringView m, void *u1, void *u2) {
    (void)m; (void)u2;
    *(WGPUDevice *)u1 = (s == WGPURequestDeviceStatus_Success) ? d : NULL;
}

static void on_map(WGPUMapAsyncStatus s, WGPUStringView m, void *u1, void *u2) {
    (void)m; (void)u2;
    *(int *)u1 = (s == WGPUMapAsyncStatus_Success) ? 1 : -1;
}

/* ---- File list ---- */
typedef struct {
    char *path;
    char *name;
} CaseFile;

static char *dup_str(const char *s) {
    size_t n = strlen(s);
    char *p = malloc(n + 1);
    if (!p) abort();
    memcpy(p, s, n + 1);
    return p;
}

static char *case_name_from_path(const char *path) {
    const char *slash = strrchr(path, '/');
    const char *base = slash ? slash + 1 : path;
    size_t n = strlen(base);
    const char *dot = strrchr(base, '.');
    if (dot && (!strcmp(dot, ".wgsl") || !strcmp(dot, ".spv") || !strcmp(dot, ".comp"))) n = (size_t)(dot - base);
    char *out = malloc(n + 1);
    if (!out) abort();
    memcpy(out, base, n);
    out[n] = '\0';
    return out;
}

static void add_case(CaseFile **list, size_t *count, size_t *cap, const char *path) {
    if (*count == *cap) {
        *cap = *cap ? (*cap * 2) : 64;
        *list = realloc(*list, *cap * sizeof **list);
        if (!*list) abort();
    }
    (*list)[*count].path = dup_str(path);
    (*list)[*count].name = case_name_from_path(path);
    (*count)++;
}

static char *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long len = ftell(f);
    if (len < 0) { fclose(f); return NULL; }
    rewind(f);
    char *buf = malloc((size_t)len + 1);
    if (!buf) { fclose(f); return NULL; }
    if (len > 0 && fread(buf, 1, (size_t)len, f) != (size_t)len) {
        free(buf);
        fclose(f);
        return NULL;
    }
    buf[len] = '\0';
    *size = (size_t)len;
    fclose(f);
    return buf;
}

/* ---- What a shader asks for ---- */
typedef enum { BITS, HALF, FLOAT, DEPTH } Content;

typedef struct {
    const char *name;
    WGPUTextureFormat format;
    uint32_t bytes;
    WGPUTextureSampleType type;
    Content content;
} Format;

static const Format formats[] = {
    {"r8unorm", WGPUTextureFormat_R8Unorm, 1, WGPUTextureSampleType_Float, BITS},
    {"r8snorm", WGPUTextureFormat_R8Snorm, 1, WGPUTextureSampleType_Float, BITS},
    {"r8uint", WGPUTextureFormat_R8Uint, 1, WGPUTextureSampleType_Uint, BITS},
    {"r8sint", WGPUTextureFormat_R8Sint, 1, WGPUTextureSampleType_Sint, BITS},
    {"r16uint", WGPUTextureFormat_R16Uint, 2, WGPUTextureSampleType_Uint, BITS},
    {"r16sint", WGPUTextureFormat_R16Sint, 2, WGPUTextureSampleType_Sint, BITS},
    {"r16float", WGPUTextureFormat_R16Float, 2, WGPUTextureSampleType_Float, HALF},
    {"rg8unorm", WGPUTextureFormat_RG8Unorm, 2, WGPUTextureSampleType_Float, BITS},
    {"rg8uint", WGPUTextureFormat_RG8Uint, 2, WGPUTextureSampleType_Uint, BITS},
    {"rg16float", WGPUTextureFormat_RG16Float, 4, WGPUTextureSampleType_Float, HALF},
    {"rgba8unorm", WGPUTextureFormat_RGBA8Unorm, 4, WGPUTextureSampleType_Float, BITS},
    {"rgba8unorm-srgb", WGPUTextureFormat_RGBA8UnormSrgb, 4, WGPUTextureSampleType_Float, BITS},
    {"rgba8snorm", WGPUTextureFormat_RGBA8Snorm, 4, WGPUTextureSampleType_Float, BITS},
    {"rgba8uint", WGPUTextureFormat_RGBA8Uint, 4, WGPUTextureSampleType_Uint, BITS},
    {"rgba8sint", WGPUTextureFormat_RGBA8Sint, 4, WGPUTextureSampleType_Sint, BITS},
    {"bgra8unorm", WGPUTextureFormat_BGRA8Unorm, 4, WGPUTextureSampleType_Float, BITS},
    {"rgb10a2unorm", WGPUTextureFormat_RGB10A2Unorm, 4, WGPUTextureSampleType_Float, BITS},
    {"rgb10a2uint", WGPUTextureFormat_RGB10A2Uint, 4, WGPUTextureSampleType_Uint, BITS},
    {"r32uint", WGPUTextureFormat_R32Uint, 4, WGPUTextureSampleType_Uint, BITS},
    {"r32sint", WGPUTextureFormat_R32Sint, 4, WGPUTextureSampleType_Sint, BITS},
    {"r32float", WGPUTextureFormat_R32Float, 4, WGPUTextureSampleType_UnfilterableFloat, FLOAT},
    {"rg32uint", WGPUTextureFormat_RG32Uint, 8, WGPUTextureSampleType_Uint, BITS},
    {"rg32sint", WGPUTextureFormat_RG32Sint, 8, WGPUTextureSampleType_Sint, BITS},
    {"rg32float", WGPUTextureFormat_RG32Float, 8, WGPUTextureSampleType_UnfilterableFloat, FLOAT},
    {"rgba16uint", WGPUTextureFormat_RGBA16Uint, 8, WGPUTextureSampleType_Uint, BITS},
    {"rgba16sint", WGPUTextureFormat_RGBA16Sint, 8, WGPUTextureSampleType_Sint, BITS},
    {"rgba16float", WGPUTextureFormat_RGBA16Float, 8, WGPUTextureSampleType_Float, HALF},
    {"rgba32uint", WGPUTextureFormat_RGBA32Uint, 16, WGPUTextureSampleType_Uint, BITS},
    {"rgba32sint", WGPUTextureFormat_RGBA32Sint, 16, WGPUTextureSampleType_Sint, BITS},
    {"rgba32float", WGPUTextureFormat_RGBA32Float, 16, WGPUTextureSampleType_UnfilterableFloat, FLOAT},
    {"depth16unorm", WGPUTextureFormat_Depth16Unorm, 2, WGPUTextureSampleType_Depth, DEPTH},
    {"depth32float", WGPUTextureFormat_Depth32Float, 4, WGPUTextureSampleType_Depth, DEPTH},
};

static const struct {
    const char *name;
    WGPUTextureDimension dimension;
    WGPUTextureViewDimension view;
} dimensions[] = {
    {"1d", WGPUTextureDimension_1D, WGPUTextureViewDimension_1D},
    {"2d", WGPUTextureDimension_2D, WGPUTextureViewDimension_2D},
    {"2d_array", WGPUTextureDimension_2D, WGPUTextureViewDimension_2DArray},
    {"cube", WGPUTextureDimension_2D, WGPUTextureViewDimension_Cube},
    {"cube_array", WGPUTextureDimension_2D, WGPUTextureViewDimension_CubeArray},
    {"3d", WGPUTextureDimension_3D, WGPUTextureViewDimension_3D},
};

static const char *const comparisons[] = {
    "", "never", "less", "equal", "less-equal", "greater", "not-equal", "greater-equal", "always"
};

typedef struct {
    uint32_t binding;
    /* a texture if it has a format, else a sampler */
    const Format *format;
    WGPUTextureDimension dimension;
    WGPUTextureViewDimension view;
    WGPUExtent3D size;
    uint32_t mips, samples;
    WGPUStorageTextureAccess access;
    WGPUFilterMode filter;
    WGPUAddressMode address;
    WGPUCompareFunction compare;
} Binding;

typedef struct {
    uint32_t dx, dy, dz;
    size_t noverrides;
    char keys[MAX_OVERRIDES][64];
    double values[MAX_OVERRIDES];
    uint32_t vertices, instances;
    size_t ntargets;
    const Format *targets[MAX_TARGETS];
    uint32_t samples;
    size_t nbindings;
    Binding bindings[MAX_BINDINGS];
} Directives;

static void bad_directive(const char *line) {
    fprintf(stderr, "bad directive: %s\n", line);
    _exit(4);
}

static const Format *format_named(const char *name, const char *line) {
    for (size_t i = 0; i < sizeof formats / sizeof *formats; i++) if (!strcmp(formats[i].name, name)) return &formats[i];
    bad_directive(line);
    return NULL;
}

static uint32_t option(const char *line, const char *name, uint32_t otherwise) {
    const char *at = strstr(line, name);
    return at ? (uint32_t)atoi(at + strlen(name)) : otherwise;
}

static void parse_texture(const char *line, Binding *b) {
    char dimension[16], format[32];
    WGPUExtent3D *size = &b->size;
    if (sscanf(line, "texture: %u %15s %31s %ux%ux%u", &b->binding, dimension, format, &size->width, &size->height,
               &size->depthOrArrayLayers) != 6 || size->width > SIDE || size->height > SIDE)
        bad_directive(line);
    b->format = format_named(format, line);
    for (size_t i = 0; i < sizeof dimensions / sizeof *dimensions; i++) {
        if (strcmp(dimensions[i].name, dimension)) continue;
        b->dimension = dimensions[i].dimension;
        b->view = dimensions[i].view;
    }
    if (!b->view) bad_directive(line);
    b->mips = option(line, "mips=", 1);
    b->samples = option(line, "samples=", 1);
    b->access = strstr(line, " read_write") ? WGPUStorageTextureAccess_ReadWrite
              : strstr(line, " write") ? WGPUStorageTextureAccess_WriteOnly
              : strstr(line, " read") ? WGPUStorageTextureAccess_ReadOnly
              : WGPUStorageTextureAccess_BindingNotUsed;
}

static void parse_sampler(const char *line, Binding *b) {
    if (sscanf(line, "sampler: %u", &b->binding) != 1) bad_directive(line);
    b->filter = strstr(line, " linear") ? WGPUFilterMode_Linear : WGPUFilterMode_Nearest;
    b->address = strstr(line, " repeat") ? WGPUAddressMode_Repeat
               : strstr(line, " mirror") ? WGPUAddressMode_MirrorRepeat
               : WGPUAddressMode_ClampToEdge;
    const char *compare = strstr(line, "compare=");
    if (!compare) return;
    compare += strlen("compare=");
    size_t n = strcspn(compare, " ");
    for (int i = 1; i <= 8; i++) {
        if (strlen(comparisons[i]) == n && !strncmp(comparisons[i], compare, n)) b->compare = (WGPUCompareFunction)i;
    }
    if (!b->compare) bad_directive(line);
}

static void parse_directives(const char *src, Directives *d) {
    *d = (Directives){.dx = 1, .dy = 1, .dz = 1, .samples = 1};
    for (const char *p = src; p[0] == '/' && p[1] == '/';) {
        p += 2 + strspn(p + 2, " \t");
        size_t n = strcspn(p, "\r\n");
        char line[256];
        snprintf(line, sizeof line, "%.*s", (int)n, p);
        p += n + strspn(p + n, "\r\n");

        if (!strncmp(line, "dispatch:", 9)) {
            if (sscanf(line, "dispatch: %u %u %u", &d->dx, &d->dy, &d->dz) < 1) bad_directive(line);
        } else if (!strncmp(line, "override:", 9)) {
            if (d->noverrides == MAX_OVERRIDES || sscanf(line, "override: %63[^= ] = %lf", d->keys[d->noverrides], &d->values[d->noverrides]) != 2)
                bad_directive(line);
            d->noverrides++;
        } else if (!strncmp(line, "draw:", 5)) {
            d->instances = 1;
            if (sscanf(line, "draw: %u %u", &d->vertices, &d->instances) < 1) bad_directive(line);
        } else if (!strncmp(line, "target:", 7)) {
            char format[32];
            if (d->ntargets == MAX_TARGETS || sscanf(line, "target: %31s %u", format, &d->samples) < 1) bad_directive(line);
            d->targets[d->ntargets++] = format_named(format, line);
        } else if (!strncmp(line, "texture:", 8) || !strncmp(line, "sampler:", 8)) {
            if (d->nbindings == MAX_BINDINGS) bad_directive(line);
            Binding *b = &d->bindings[d->nbindings++];
            line[0] == 't' ? parse_texture(line, b) : parse_sampler(line, b);
        }
    }
    if (d->vertices && !d->ntargets) d->targets[d->ntargets++] = format_named("rgba32float", "");
}

static uint64_t fnv64_words(const uint32_t *w, size_t n) {
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < n; i++) {
        uint32_t v = w[i];
        for (int b = 0; b < 4; b++) {
            h ^= (uint8_t)(v >> (b * 8));
            h *= 1099511628211ull;
        }
    }
    return h;
}

static void emit_raw(const char *s, size_t n) {
    while (n > 0) {
        ssize_t k = write(1, s, n);
        if (k <= 0) {
            if (errno == EINTR) continue;
            _exit(3);
        }
        s += k;
        n -= (size_t)k;
    }
}

static void on_death(int sig) {
    char b[24];
    b[0] = '!'; b[1] = 's'; b[2] = 'i'; b[3] = 'g'; b[4] = ' ';
    b[5] = (char)('0' + (sig / 10) % 10);
    b[6] = (char)('0' + sig % 10);
    b[7] = '\n';
    (void)!write(1, b, 8);
    _exit(100);
}

typedef struct {
    WGPUInstance instance;
    WGPUAdapter adapter;
    WGPUDevice device;
    WGPUQueue queue;
    WGPUBuffer in_buf;
    WGPUBuffer out_buf;
    WGPUBindGroupLayout bgl;
    WGPUBindGroup bg;
} Runner;

static bool runner_init(Runner *r) {
    memset(r, 0, sizeof *r);
    r->instance = wgpuCreateInstance(NULL);
    if (!r->instance) return false;
    WGPURequestAdapterOptions ao = {.powerPreference = WGPUPowerPreference_HighPerformance};
    wgpuInstanceRequestAdapter(r->instance, &ao, (WGPURequestAdapterCallbackInfo){
        .mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_adapter, .userdata1 = &r->adapter});
    for (int i = 0; !r->adapter && i < 2000; i++) { wgpuInstanceProcessEvents(r->instance); usleep(1000); }
    if (!r->adapter) return false;

    static const WGPUFeatureName wanted[] = {
        WGPUFeatureName_ShaderF16, WGPUFeatureName_Float32Filterable, WGPUFeatureName_ClipDistances,
        WGPUFeatureName_DualSourceBlending, WGPUFeatureName_PrimitiveIndex, WGPUFeatureName_BGRA8UnormStorage,
        (WGPUFeatureName)WGPUNativeFeature_TextureAdapterSpecificFormatFeatures,
        (WGPUFeatureName)WGPUNativeFeature_TextureFormat16bitNorm, (WGPUFeatureName)WGPUNativeFeature_ShaderInt64,
    };
    WGPUFeatureName feats[sizeof wanted / sizeof *wanted];
    size_t nf = 0;
    for (size_t i = 0; i < sizeof wanted / sizeof *wanted; i++) {
        if (wgpuAdapterHasFeature(r->adapter, wanted[i])) feats[nf++] = wanted[i];
    }
    WGPULimits limits = {0};
    wgpuAdapterGetLimits(r->adapter, &limits);
    limits.nextInChain = NULL;
    WGPUDeviceDescriptor dd = {
        .label = sv("compute"),
        .requiredFeatureCount = nf,
        .requiredFeatures = nf ? feats : NULL,
        .requiredLimits = &limits,
        .deviceLostCallbackInfo = {.mode = WGPUCallbackMode_AllowSpontaneous, .callback = on_lost},
        .uncapturedErrorCallbackInfo = {.callback = on_error}
    };
    wgpuAdapterRequestDevice(r->adapter, &dd, (WGPURequestDeviceCallbackInfo){
        .mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_device, .userdata1 = &r->device});
    for (int i = 0; !r->device && i < 2000; i++) { wgpuInstanceProcessEvents(r->instance); usleep(1000); }
    if (!r->device) return false;
    r->queue = wgpuDeviceGetQueue(r->device);

    uint32_t input[INPUT_WORDS];
    fill_input(input);
    r->in_buf = wgpuDeviceCreateBuffer(r->device, &(WGPUBufferDescriptor){
        .label = sv("input"),
        .size = sizeof input,
        .usage = WGPUBufferUsage_Storage | WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst
    });
    wgpuQueueWriteBuffer(r->queue, r->in_buf, 0, input, sizeof input);
    r->out_buf = wgpuDeviceCreateBuffer(r->device, &(WGPUBufferDescriptor){
        .label = sv("output"),
        .size = OUTPUT_WORDS * sizeof(uint32_t),
        .usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst | WGPUBufferUsage_CopySrc
    });

    WGPUShaderStage all = WGPUShaderStage_Compute | WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
    WGPUBindGroupLayoutEntry bgl_entries[3] = {
        {.binding = 0, .visibility = all, .buffer = {.type = WGPUBufferBindingType_ReadOnlyStorage}},
        {
            .binding = 1,
            .visibility = WGPUShaderStage_Compute | WGPUShaderStage_Fragment,
            .buffer = {.type = WGPUBufferBindingType_Storage}
        },
        {.binding = 2, .visibility = all, .buffer = {.type = WGPUBufferBindingType_Uniform}}
    };
    r->bgl = wgpuDeviceCreateBindGroupLayout(r->device, &(WGPUBindGroupLayoutDescriptor){
        .label = sv("bgl0"), .entryCount = 3, .entries = bgl_entries
    });
    WGPUBindGroupEntry bg_entries[3] = {
        {.binding = 0, .buffer = r->in_buf, .offset = 0, .size = sizeof input},
        {.binding = 1, .buffer = r->out_buf, .offset = 0, .size = OUTPUT_WORDS * sizeof(uint32_t)},
        {.binding = 2, .buffer = r->in_buf, .offset = sizeof input / 2, .size = sizeof input / 2}
    };
    r->bg = wgpuDeviceCreateBindGroup(r->device, &(WGPUBindGroupDescriptor){
        .label = sv("bg0"), .layout = r->bgl, .entryCount = 3, .entries = bg_entries
    });
    return true;
}

static void runner_destroy(Runner *r) {
    if (r->bg) wgpuBindGroupRelease(r->bg);
    if (r->bgl) wgpuBindGroupLayoutRelease(r->bgl);
    if (r->out_buf) wgpuBufferRelease(r->out_buf);
    if (r->in_buf) wgpuBufferRelease(r->in_buf);
    if (r->queue) wgpuQueueRelease(r->queue);
    if (r->device) wgpuDeviceRelease(r->device);
    if (r->adapter) wgpuAdapterRelease(r->adapter);
    if (r->instance) wgpuInstanceRelease(r->instance);
}

/* ---- Textures ---- */
static uint32_t smaller(uint32_t size, uint32_t mip) { return size >> mip ? size >> mip : 1; }

static WGPUShaderModule module_of(Runner *r, const char *name, const char *source, size_t size) {
    uint32_t magic = 0;
    if (size >= sizeof magic) memcpy(&magic, source, sizeof magic);
    if (magic == 0x07230203) {
        uint32_t *words = malloc(size);
        if (!words) abort();
        memcpy(words, source, size);
        WGPUShaderSourceSPIRV spirv = {.chain = {.sType = WGPUSType_ShaderSourceSPIRV}, .codeSize = (uint32_t)(size / 4), .code = words};
        WGPUShaderModule module = wgpuDeviceCreateShaderModule(r->device, &(WGPUShaderModuleDescriptor){.nextInChain = &spirv.chain, .label = sv(name)});
        free(words);
        return module;
    }
    if (size > 8 && !strncmp(source, "#version", 8)) {
        WGPUShaderSourceGLSL glsl = {.chain = {.sType = (WGPUSType)WGPUSType_ShaderSourceGLSL}, .stage = WGPUShaderStage_Compute, .code = sv(source)};
        return wgpuDeviceCreateShaderModule(r->device, &(WGPUShaderModuleDescriptor){.nextInChain = &glsl.chain, .label = sv(name)});
    }
    WGPUShaderSourceWGSL wgsl = {.chain = {.sType = WGPUSType_ShaderSourceWGSL}, .code = sv(source)};
    return wgpuDeviceCreateShaderModule(r->device, &(WGPUShaderModuleDescriptor){.nextInChain = &wgsl.chain, .label = sv(name)});
}

/* The numbers are exact in every format they are written in: sixteenths, and random bits where all bits mean something. */
static void fill_texture(Runner *r, WGPUTexture t, const Binding *b) {
    static uint8_t data[SIDE * SIDE * ROW];
    for (uint32_t mip = 0; mip < b->mips; mip++) {
        WGPUExtent3D size = {smaller(b->size.width, mip), smaller(b->size.height, mip), b->size.depthOrArrayLayers};
        if (b->dimension == WGPUTextureDimension_3D) size.depthOrArrayLayers = smaller(size.depthOrArrayLayers, mip);
        memset(data, 0, sizeof data);
        for (uint32_t z = 0; z < size.depthOrArrayLayers; z++) for (uint32_t y = 0; y < size.height; y++) {
            uint8_t *row = data + (z * size.height + y) * ROW;
            for (uint32_t i = 0; i < size.width * b->format->bytes; i++) {
                uint32_t h = (mip * 7919 + z * 104729 + y * 1299709 + i + 1) * 2654435761u;
                h ^= h >> 15;
                switch (b->format->content) {
                case BITS: row[i] = (uint8_t)(h >> 8); break;
                case HALF: if (i % 2 == 0) { _Float16 v = (_Float16)((int)(h >> 8 & 255) - 128) / 16; memcpy(row + i, &v, 2); } break;
                case FLOAT: if (i % 4 == 0) { float v = (float)((int)(h >> 8 & 255) - 128) / 16; memcpy(row + i, &v, 4); } break;
                case DEPTH: if (i % 2 == 0) { uint16_t v = (uint16_t)((h >> 8 & 15) * 0x1111); memcpy(row + i, &v, 2); } break;
                }
            }
        }
        wgpuQueueWriteTexture(r->queue, &(WGPUTexelCopyTextureInfo){.texture = t, .mipLevel = mip}, data,
            size.depthOrArrayLayers * size.height * ROW, &(WGPUTexelCopyBufferLayout){.bytesPerRow = ROW, .rowsPerImage = size.height}, &size);
    }
}

/* Draws a different value into every sample. */
static void fill_samples(Runner *r, WGPUTexture t, const Binding *b) {
    bool depth = b->format->content == DEPTH;
    const char *type = b->format->type == WGPUTextureSampleType_Uint ? "u32" : b->format->type == WGPUTextureSampleType_Sint ? "i32" : "f32";
    char source[1024];
    snprintf(source, sizeof source,
        "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {"
        "  return vec4<f32>(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, 0.0, 1.0); }"
        "@fragment fn fs(@builtin(position) p: vec4<f32>, @builtin(sample_index) s: u32) -> %s {"
        "  let k = (u32(p.x) * 7u + u32(p.y) * 5u + s * 3u) %% 16u; return %s; }",
        depth ? "@builtin(frag_depth) f32" : strcmp(type, "f32") ? strcmp(type, "u32") ? "@location(0) vec4<i32>" : "@location(0) vec4<u32>"
              : "@location(0) vec4<f32>",
        depth ? "f32(k) / 16.0" : strcmp(type, "f32") ? strcmp(type, "u32") ? "vec4<i32>(i32(k), -i32(k), i32(s), 1)" : "vec4<u32>(k, s, k * s, 1u)"
              : "vec4<f32>(f32(k), f32(s) * 5.0, f32(k ^ s), 15.0) / 15.0");
    WGPUShaderModule module = module_of(r, "fill", source, strlen(source));
    WGPURenderPipeline pipe = wgpuDeviceCreateRenderPipeline(r->device, &(WGPURenderPipelineDescriptor){
        .vertex = {.module = module, .entryPoint = sv("vs")},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
        .depthStencil = depth ? &(WGPUDepthStencilState){
            .format = b->format->format, .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Always} : NULL,
        .multisample = {.count = b->samples, .mask = ~0u},
        .fragment = &(WGPUFragmentState){.module = module, .entryPoint = sv("fs"), .targetCount = !depth,
            .targets = &(WGPUColorTargetState){.format = b->format->format, .writeMask = WGPUColorWriteMask_All}},
    });
    WGPUTextureView view = wgpuTextureCreateView(t, NULL);
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(r->device, NULL);
    WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
        .colorAttachmentCount = !depth,
        .colorAttachments = &(WGPURenderPassColorAttachment){.view = view, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
            .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store},
        .depthStencilAttachment = depth ? &(WGPURenderPassDepthStencilAttachment){.view = view,
            .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Store} : NULL,
    });
    wgpuRenderPassEncoderSetPipeline(pass, pipe);
    wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(pass);
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, NULL);
    wgpuQueueSubmit(r->queue, 1, &cb);
    wgpuCommandBufferRelease(cb);
    wgpuRenderPassEncoderRelease(pass);
    wgpuCommandEncoderRelease(enc);
    wgpuTextureViewRelease(view);
    wgpuRenderPipelineRelease(pipe);
    wgpuShaderModuleRelease(module);
}

/* The resources of @group(1). */
typedef struct {
    WGPUBindGroupLayout layout;
    WGPUBindGroup group;
    WGPUTexture textures[MAX_BINDINGS];
} Resources;

static Resources create_resources(Runner *r, const Directives *d) {
    Resources res = {0};
    WGPUBindGroupLayoutEntry layout[MAX_BINDINGS] = {0};
    WGPUBindGroupEntry entries[MAX_BINDINGS] = {0};
    for (size_t i = 0; i < d->nbindings; i++) {
        const Binding *b = &d->bindings[i];
        layout[i].binding = entries[i].binding = b->binding;
        layout[i].visibility = WGPUShaderStage_Compute | WGPUShaderStage_Fragment;
        if (!b->format) {
            layout[i].sampler.type = b->compare ? WGPUSamplerBindingType_Comparison
                                   : b->filter == WGPUFilterMode_Linear ? WGPUSamplerBindingType_Filtering
                                   : WGPUSamplerBindingType_NonFiltering;
            entries[i].sampler = wgpuDeviceCreateSampler(r->device, &(WGPUSamplerDescriptor){
                .addressModeU = b->address, .addressModeV = b->address, .addressModeW = b->address,
                .magFilter = b->filter, .minFilter = b->filter, .mipmapFilter = (WGPUMipmapFilterMode)b->filter,
                .lodMaxClamp = 32, .compare = b->compare, .maxAnisotropy = 1});
            continue;
        }
        bool samples = b->samples > 1;
        if (b->access) {
            layout[i].storageTexture = (WGPUStorageTextureBindingLayout){.access = b->access, .format = b->format->format, .viewDimension = b->view};
        } else {
            WGPUTextureSampleType type = b->format->type;
            if (samples && type == WGPUTextureSampleType_Float) type = WGPUTextureSampleType_UnfilterableFloat;
            layout[i].visibility |= WGPUShaderStage_Vertex;
            layout[i].texture = (WGPUTextureBindingLayout){.sampleType = type, .viewDimension = b->view, .multisampled = samples};
        }
        res.textures[i] = wgpuDeviceCreateTexture(r->device, &(WGPUTextureDescriptor){
            .usage = WGPUTextureUsage_CopyDst | (samples ? WGPUTextureUsage_RenderAttachment : 0)
                   | (b->access ? WGPUTextureUsage_StorageBinding | WGPUTextureUsage_CopySrc : WGPUTextureUsage_TextureBinding),
            .dimension = b->dimension, .size = b->size, .format = b->format->format, .mipLevelCount = b->mips, .sampleCount = b->samples});
        if (!res.textures[i]) continue;
        if (samples) fill_samples(r, res.textures[i], b);
        else if (b->access != WGPUStorageTextureAccess_WriteOnly) fill_texture(r, res.textures[i], b);
        entries[i].textureView = wgpuTextureCreateView(res.textures[i], &(WGPUTextureViewDescriptor){
            .dimension = b->view, .mipLevelCount = b->mips,
            .arrayLayerCount = b->dimension == WGPUTextureDimension_2D ? b->size.depthOrArrayLayers : 1});
    }
    res.layout = wgpuDeviceCreateBindGroupLayout(r->device, &(WGPUBindGroupLayoutDescriptor){.entryCount = d->nbindings, .entries = layout});
    res.group = wgpuDeviceCreateBindGroup(r->device, &(WGPUBindGroupDescriptor){
        .layout = res.layout, .entryCount = d->nbindings, .entries = entries});
    for (size_t i = 0; i < d->nbindings; i++) {
        if (entries[i].sampler) wgpuSamplerRelease(entries[i].sampler);
        if (entries[i].textureView) wgpuTextureViewRelease(entries[i].textureView);
    }
    return res;
}

/* ---- One case ---- */
static size_t print_words(char *buf, size_t size, const uint32_t *words, size_t count) {
    size_t nz = 0;
    for (size_t i = 0; i < count; i++) nz += words[i] != 0;
    size_t pos = (size_t)snprintf(buf, size, "hash=%016llx nz=%zu", (unsigned long long)fnv64_words(words, count), nz);
    if (nz == 0) return pos + (size_t)snprintf(buf + pos, size - pos, " (all-zero)");
    size_t seen = 0;
    for (size_t i = 0; i < count; i++) {
        if (words[i] == 0) continue;
        seen++;
        /* the first 64 and the last 16 when there are many */
        if (nz > 128 && seen == 65) pos += (size_t)snprintf(buf + pos, size - pos, " ...");
        if (nz > 128 && seen > 64 && seen <= nz - 16) continue;
        pos += (size_t)snprintf(buf + pos, size - pos, " %zu=%08x", i, words[i]);
    }
    return pos;
}

static bool read_buffer(Runner *r, WGPUBuffer b, void *to, size_t size) {
    int state = 0;
    wgpuBufferMapAsync(b, WGPUMapMode_Read, 0, size, (WGPUBufferMapCallbackInfo){
        .mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_map, .userdata1 = &state});
    while (state == 0) wgpuDevicePoll(r->device, true, NULL);
    if (state < 0) return false;
    const void *from = wgpuBufferGetConstMappedRange(b, 0, size);
    if (from) memcpy(to, from, size);
    wgpuBufferUnmap(b);
    return from != NULL;
}

static WGPUTexture target_texture(Runner *r, const Format *f, uint32_t samples) {
    return wgpuDeviceCreateTexture(r->device, &(WGPUTextureDescriptor){
        .usage = WGPUTextureUsage_RenderAttachment | (samples > 1 ? 0 : WGPUTextureUsage_CopySrc), .dimension = WGPUTextureDimension_2D,
        .size = {SIDE, SIDE, 1}, .format = f->format, .mipLevelCount = 1, .sampleCount = samples});
}

static void run_one_case(Runner *r, const CaseFile *cf) {
    static const uint32_t zeros[OUTPUT_WORDS] = {0};
    static char buf[MAX_LINE];
    size_t size = 0;
    char *src = read_file(cf->path, &size);
    if (!src) {
        int n = snprintf(buf, sizeof buf, "%s error: cannot read file\n", cf->name);
        emit_raw(buf, (size_t)n);
        return;
    }

    static Directives d;
    parse_directives(src, &d);
    g_err_count = 0;
    g_err_msg[0] = '\0';
    WGPUShaderModule mod = module_of(r, cf->name, src, size);
    wgpuDevicePoll(r->device, false, NULL);

    Resources res = {0};
    if (g_err_count == 0 && d.nbindings) res = create_resources(r, &d);
    WGPUPipelineLayout pll = wgpuDeviceCreatePipelineLayout(r->device, &(WGPUPipelineLayoutDescriptor){
        .label = sv("pll"), .bindGroupLayoutCount = res.layout ? 2 : 1, .bindGroupLayouts = (WGPUBindGroupLayout[]){r->bgl, res.layout}});

    WGPUConstantEntry constants[MAX_OVERRIDES];
    for (size_t i = 0; i < d.noverrides; i++) constants[i] = (WGPUConstantEntry){.key = sv(d.keys[i]), .value = d.values[i]};
    WGPUComputePipeline compute = NULL;
    WGPURenderPipeline render = NULL;
    WGPUTexture targets[MAX_TARGETS] = {0}, resolved[MAX_TARGETS] = {0};
    if (g_err_count == 0 && mod && !d.vertices) {
        compute = wgpuDeviceCreateComputePipeline(r->device, &(WGPUComputePipelineDescriptor){
            .label = sv(cf->name),
            .layout = pll,
            .compute = {.module = mod, .entryPoint = sv("main"), .constantCount = d.noverrides, .constants = constants}
        });
    } else if (g_err_count == 0 && mod) {
        WGPUColorTargetState states[MAX_TARGETS];
        for (size_t i = 0; i < d.ntargets; i++) {
            states[i] = (WGPUColorTargetState){.format = d.targets[i]->format, .writeMask = WGPUColorWriteMask_All};
            targets[i] = target_texture(r, d.targets[i], d.samples);
            if (d.samples > 1) resolved[i] = target_texture(r, d.targets[i], 1);
        }
        render = wgpuDeviceCreateRenderPipeline(r->device, &(WGPURenderPipelineDescriptor){
            .label = sv(cf->name),
            .layout = pll,
            .vertex = {.module = mod, .entryPoint = sv("vs"), .constantCount = d.noverrides, .constants = constants},
            .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
            .multisample = {.count = d.samples, .mask = ~0u},
            .fragment = &(WGPUFragmentState){.module = mod, .entryPoint = sv("fs"), .constantCount = d.noverrides, .constants = constants,
                .targetCount = d.ntargets, .targets = states},
        });
    }
    wgpuDevicePoll(r->device, false, NULL);

    struct {
        char name[32];
        uint64_t offset;
        uint32_t row, rows;
    } parts[1 + MAX_TARGETS + MAX_BINDINGS] = {{.row = sizeof zeros, .rows = 1}};
    size_t nparts = 1;
    static uint8_t results[1 << 20];
    if (g_err_count == 0 && (compute || render)) {
        wgpuQueueWriteBuffer(r->queue, r->out_buf, 0, zeros, sizeof zeros);
        WGPUBuffer read_buf = wgpuDeviceCreateBuffer(r->device, &(WGPUBufferDescriptor){
            .label = sv("readback"), .size = sizeof results, .usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst});
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(r->device, NULL);
        if (compute) {
            WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(enc, NULL);
            wgpuComputePassEncoderSetPipeline(pass, compute);
            wgpuComputePassEncoderSetBindGroup(pass, 0, r->bg, 0, NULL);
            if (res.group) wgpuComputePassEncoderSetBindGroup(pass, 1, res.group, 0, NULL);
            wgpuComputePassEncoderDispatchWorkgroups(pass, d.dx, d.dy, d.dz);
            wgpuComputePassEncoderEnd(pass);
            wgpuComputePassEncoderRelease(pass);
        } else {
            WGPURenderPassColorAttachment colors[MAX_TARGETS] = {0};
            for (size_t i = 0; i < d.ntargets; i++) {
                colors[i] = (WGPURenderPassColorAttachment){.view = wgpuTextureCreateView(targets[i], NULL),
                    .resolveTarget = resolved[i] ? wgpuTextureCreateView(resolved[i], NULL) : NULL,
                    .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store};
            }
            WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
                .colorAttachmentCount = d.ntargets, .colorAttachments = colors});
            wgpuRenderPassEncoderSetPipeline(pass, render);
            wgpuRenderPassEncoderSetBindGroup(pass, 0, r->bg, 0, NULL);
            if (res.group) wgpuRenderPassEncoderSetBindGroup(pass, 1, res.group, 0, NULL);
            wgpuRenderPassEncoderDraw(pass, d.vertices, d.instances, 0, 0);
            wgpuRenderPassEncoderEnd(pass);
            wgpuRenderPassEncoderRelease(pass);
            for (size_t i = 0; i < d.ntargets; i++) {
                wgpuTextureViewRelease(colors[i].view);
                if (colors[i].resolveTarget) wgpuTextureViewRelease(colors[i].resolveTarget);
            }
        }
        wgpuCommandEncoderCopyBufferToBuffer(enc, r->out_buf, 0, read_buf, 0, sizeof zeros);
        uint64_t end = sizeof zeros;
        for (size_t i = 0; i < d.ntargets + d.nbindings; i++) {
            const Binding *b = i < d.ntargets ? NULL : &d.bindings[i - d.ntargets];
            if (b && (!b->access || b->access == WGPUStorageTextureAccess_ReadOnly)) continue;
            WGPUTexture from = b ? res.textures[i - d.ntargets] : resolved[i] ? resolved[i] : targets[i];
            WGPUExtent3D size = b ? b->size : (WGPUExtent3D){SIDE, SIDE, 1};
            uint32_t bytes = b ? b->format->bytes : d.targets[i]->bytes;
            wgpuCommandEncoderCopyTextureToBuffer(enc, &(WGPUTexelCopyTextureInfo){.texture = from},
                &(WGPUTexelCopyBufferInfo){.buffer = read_buf, .layout = {.offset = end, .bytesPerRow = ROW, .rowsPerImage = size.height}}, &size);
            snprintf(parts[nparts].name, sizeof parts->name, "%s%u", b ? "texture" : "target", b ? b->binding : (uint32_t)i);
            parts[nparts].offset = end;
            parts[nparts].row = size.width * bytes;
            parts[nparts++].rows = size.height * size.depthOrArrayLayers;
            end += (uint64_t)ROW * size.height * size.depthOrArrayLayers;
        }
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, NULL);
        wgpuCommandEncoderRelease(enc);
        wgpuDevicePoll(r->device, false, NULL);
        if (g_err_count == 0 && cb) {
            wgpuQueueSubmit(r->queue, 1, &cb);
            if (!read_buffer(r, read_buf, results, sizeof results) && g_err_count++ == 0) snprintf(g_err_msg, sizeof g_err_msg, "readback map failed");
        }
        if (cb) wgpuCommandBufferRelease(cb);
        wgpuBufferRelease(read_buf);
    }

    if (compute) wgpuComputePipelineRelease(compute);
    if (render) wgpuRenderPipelineRelease(render);
    if (pll) wgpuPipelineLayoutRelease(pll);
    for (size_t i = 0; i < d.ntargets; i++) {
        if (targets[i]) wgpuTextureRelease(targets[i]);
        if (resolved[i]) wgpuTextureRelease(resolved[i]);
    }
    for (size_t i = 0; i < d.nbindings; i++) if (res.textures[i]) wgpuTextureRelease(res.textures[i]);
    if (res.group) wgpuBindGroupRelease(res.group);
    if (res.layout) wgpuBindGroupLayoutRelease(res.layout);
    if (mod) wgpuShaderModuleRelease(mod);
    free(src);

    if (g_err_count > 0) {
        int n = snprintf(buf, sizeof buf, "%s error: %s\n", cf->name, g_err_msg[0] ? g_err_msg : "unknown error");
        emit_raw(buf, (size_t)n);
        return;
    }
    size_t pos = (size_t)snprintf(buf, sizeof buf, "%s ok ", cf->name);
    for (size_t i = 0; i < nparts; i++) {
        static uint32_t words[SIDE * SIDE * SIDE * 4];
        size_t size = 0;
        memset(words, 0, sizeof words);
        for (uint32_t y = 0; y < parts[i].rows; y++, size += parts[i].row) memcpy((uint8_t *)words + size, results + parts[i].offset + y * ROW, parts[i].row);
        if (i) pos += (size_t)snprintf(buf + pos, sizeof buf - pos, " | %s ", parts[i].name);
        pos += print_words(buf + pos, sizeof buf - pos, words, (size + 3) / 4);
    }
    buf[pos++] = '\n';
    emit_raw(buf, pos);
}

static int run_child(const CaseFile *cases, size_t count, size_t skip) {
    static const int sigs[] = {SIGABRT, SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE, SIGALRM, SIGSYS};
    for (size_t i = 0; i < sizeof sigs / sizeof sigs[0]; i++) signal(sigs[i], on_death);

    alarm(CASE_TIMEOUT_SEC);
    Runner r;
    if (!runner_init(&r)) {
        emit_raw("!nodev\n", 7);
        _exit(3);
    }
    for (size_t i = skip; i < count; i++) {
        char hdr[320];
        int n = snprintf(hdr, sizeof hdr, "#%zu %s\n", i, cases[i].name);
        emit_raw(hdr, (size_t)n);
        alarm(CASE_TIMEOUT_SEC);
        run_one_case(&r, &cases[i]);
    }
    alarm(CASE_TIMEOUT_SEC);
    runner_destroy(&r);
    emit_raw("#done\n", 6);
    _exit(0);
}

int main(int argc, char **argv) {
    bool is_child = false;
    size_t skip = 0;
    CaseFile *cases = NULL;
    size_t count = 0, cap = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--child") == 0 && i + 1 < argc) {
            is_child = true;
            skip = (size_t)strtoull(argv[++i], NULL, 10);
        } else {
            add_case(&cases, &count, &cap, argv[i]);
        }
    }
    if (count == 0) {
        fprintf(stderr, "usage: %s case.{wgsl,spv,comp}...\n", argv[0]);
        return 2;
    }

    if (is_child) {
        return run_child(cases, count, skip);
    }

    /* Parent supervisor: run cases in a child process and resume past any crash. */
    size_t cur = 0;
    while (cur < count) {
        int fd[2];
        if (pipe(fd) != 0) { perror("pipe"); return 2; }
        posix_spawn_file_actions_t fa;
        posix_spawn_file_actions_init(&fa);
        posix_spawn_file_actions_adddup2(&fa, fd[1], 1);
        posix_spawn_file_actions_addclose(&fa, fd[0]);
        posix_spawn_file_actions_addclose(&fa, fd[1]);

        char skip_str[32];
        snprintf(skip_str, sizeof skip_str, "%zu", cur);
        size_t nargv = (size_t)argc + 3;
        char **cargv = calloc(nargv, sizeof *cargv);
        if (!cargv) abort();
        int k = 0;
        cargv[k++] = argv[0];
        cargv[k++] = "--child";
        cargv[k++] = skip_str;
        for (int a = 1; a < argc; a++) cargv[k++] = argv[a];
        cargv[k] = NULL;

        pid_t pid = 0;
        int e = posix_spawn(&pid, argv[0], &fa, NULL, cargv, environ);
        posix_spawn_file_actions_destroy(&fa);
        close(fd[1]);
        free(cargv);
        if (e != 0) {
            fprintf(stderr, "posix_spawn failed: %s\n", strerror(e));
            close(fd[0]);
            return 2;
        }

        FILE *in = fdopen(fd[0], "r");
        static char line[MAX_LINE + 2];
        char cur_name[256] = "startup";
        bool started = false, done = false, nodev = false;
        int sig = 0;
        while (fgets(line, sizeof line, in)) {
            line[strcspn(line, "\n")] = '\0';
            if (strcmp(line, "#done") == 0) {
                done = true;
            } else if (strcmp(line, "!nodev") == 0) {
                nodev = true;
            } else if (strncmp(line, "!sig ", 5) == 0) {
                sig = atoi(line + 5);
            } else if (line[0] == '#') {
                unsigned long idx = 0;
                char cname[256] = "";
                if (sscanf(line + 1, "%lu %255s", &idx, cname) == 2) {
                    cur = (size_t)idx;
                    snprintf(cur_name, sizeof cur_name, "%s", cname);
                    started = true;
                }
            } else {
                puts(line);
                fflush(stdout);
            }
        }
        fclose(in);
        int st = 0;
        while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
        if (done) break;
        if (nodev || (WIFEXITED(st) && WEXITSTATUS(st) == 3)) {
            fprintf(stderr, "cannot open WebGPU device\n");
            return 2;
        }
        if (WIFSIGNALED(st)) sig = WTERMSIG(st);
        const char *what = sig == SIGABRT ? "abort"
                         : sig == SIGALRM ? "timeout"
                         : (sig == SIGSEGV || sig == SIGBUS) ? "segfault"
                         : sig ? "signal"
                         : "exit";
        if (started) {
            printf("%s error: crash (%s %d)\n", cur_name, what, sig);
            fflush(stdout);
            cur++;
        } else {
            fprintf(stderr, "child died before starting (%s %d)\n", what, sig);
            return 2;
        }
    }

    for (size_t i = 0; i < count; i++) {
        free(cases[i].path);
        free(cases[i].name);
    }
    free(cases);
    return 0;
}
