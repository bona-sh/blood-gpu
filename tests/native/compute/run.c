/* Compute shader differential runner.
 * Loads every *.wgsl file from a directory (default: tests/native/neon_shaders/cases)
 * or explicit file arguments, runs each as a compute shader (entry point "main",
 * group 0 binding 0 = 256 u32 read-only storage input, binding 1 = 1024 u32 read_write
 * storage output), and prints one deterministic line per case:
 *   <name> ok hash=<fnv64> nz=<nonzero_count> <idx>=<hex> ...
 *   <name> error: <message>
 *
 * Optional leading comment directives in a .wgsl file:
 *   // dispatch: X Y Z
 *   // override: KEY=VALUE
 */
#include <ctype.h>
#include <dirent.h>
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
    CASE_TIMEOUT_SEC = 15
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

static int cmp_case(const void *a, const void *b) {
    const CaseFile *ca = (const CaseFile *)a;
    const CaseFile *cb = (const CaseFile *)b;
    return strcmp(ca->name, cb->name);
}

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
    if (n > 5 && strcmp(base + n - 5, ".wgsl") == 0) n -= 5;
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

static void scan_dir(const char *dir, CaseFile **list, size_t *count, size_t *cap) {
    DIR *dp = opendir(dir);
    if (!dp) {
        fprintf(stderr, "cannot open directory %s: %s\n", dir, strerror(errno));
        exit(2);
    }
    struct dirent *de;
    while ((de = readdir(dp)) != NULL) {
        size_t n = strlen(de->d_name);
        if (n <= 5 || strcmp(de->d_name + n - 5, ".wgsl") != 0) continue;
        size_t plen = strlen(dir) + 1 + n + 1;
        char *path = malloc(plen);
        if (!path) abort();
        snprintf(path, plen, "%s/%s", dir, de->d_name);
        add_case(list, count, cap, path);
        free(path);
    }
    closedir(dp);
    qsort(*list, *count, sizeof **list, cmp_case);
}

static char *read_text_file(const char *path) {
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
    fclose(f);
    return buf;
}

typedef struct {
    uint32_t dx, dy, dz;
    size_t noverrides;
    char keys[MAX_OVERRIDES][64];
    double values[MAX_OVERRIDES];
} Directives;

static void parse_directives(const char *src, Directives *d) {
    d->dx = 1; d->dy = 1; d->dz = 1;
    d->noverrides = 0;
    const char *p = src;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (p[0] != '/' || p[1] != '/') break;
        const char *line = p + 2;
        while (*line == ' ' || *line == '\t') line++;
        const char *eol = strchr(line, '\n');
        size_t llen = eol ? (size_t)(eol - line) : strlen(line);
        if (llen > 0 && line[llen - 1] == '\r') llen--;
        char tmp[256];
        if (llen >= sizeof tmp) llen = sizeof tmp - 1;
        memcpy(tmp, line, llen);
        tmp[llen] = '\0';

        if (strncmp(tmp, "dispatch:", 9) == 0) {
            unsigned x = 1, y = 1, z = 1;
            if (sscanf(tmp + 9, "%u %u %u", &x, &y, &z) >= 1) {
                if (x > 0) d->dx = x;
                if (y > 0) d->dy = y;
                if (z > 0) d->dz = z;
            }
        } else if (strncmp(tmp, "override:", 9) == 0 && d->noverrides < MAX_OVERRIDES) {
            char *s = tmp + 9;
            while (*s == ' ' || *s == '\t') s++;
            char *eq = strchr(s, '=');
            if (eq) {
                *eq = '\0';
                char *endk = eq;
                while (endk > s && (endk[-1] == ' ' || endk[-1] == '\t')) *--endk = '\0';
                char *val = eq + 1;
                while (*val == ' ' || *val == '\t') val++;
                if (*s && *val) {
                    snprintf(d->keys[d->noverrides], sizeof d->keys[0], "%s", s);
                    d->values[d->noverrides] = strtod(val, NULL);
                    d->noverrides++;
                }
            }
        }
        if (!eol) break;
        p = eol + 1;
    }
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
    WGPUBuffer read_buf;
    WGPUBindGroupLayout bgl;
    WGPUPipelineLayout pll;
    WGPUBindGroup bg;
    bool has_f16;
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

    WGPUFeatureName feats[2];
    size_t nf = 0;
    if (wgpuAdapterHasFeature(r->adapter, WGPUFeatureName_ShaderF16)) {
        feats[nf++] = WGPUFeatureName_ShaderF16;
        r->has_f16 = true;
    }
    WGPULimits limits = {0};
    wgpuAdapterGetLimits(r->adapter, &limits);
    limits.nextInChain = NULL;
    WGPUDeviceDescriptor dd = {
        .label = sv("neon_shaders"),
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
        .usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst
    });
    wgpuQueueWriteBuffer(r->queue, r->in_buf, 0, input, sizeof input);

    r->out_buf = wgpuDeviceCreateBuffer(r->device, &(WGPUBufferDescriptor){
        .label = sv("output"),
        .size = OUTPUT_WORDS * sizeof(uint32_t),
        .usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst | WGPUBufferUsage_CopySrc
    });
    r->read_buf = wgpuDeviceCreateBuffer(r->device, &(WGPUBufferDescriptor){
        .label = sv("readback"),
        .size = OUTPUT_WORDS * sizeof(uint32_t),
        .usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst
    });

    WGPUBindGroupLayoutEntry bgl_entries[2] = {
        {
            .binding = 0,
            .visibility = WGPUShaderStage_Compute,
            .buffer = {.type = WGPUBufferBindingType_ReadOnlyStorage, .hasDynamicOffset = false, .minBindingSize = 0}
        },
        {
            .binding = 1,
            .visibility = WGPUShaderStage_Compute,
            .buffer = {.type = WGPUBufferBindingType_Storage, .hasDynamicOffset = false, .minBindingSize = 0}
        }
    };
    r->bgl = wgpuDeviceCreateBindGroupLayout(r->device, &(WGPUBindGroupLayoutDescriptor){
        .label = sv("bgl0"), .entryCount = 2, .entries = bgl_entries
    });
    r->pll = wgpuDeviceCreatePipelineLayout(r->device, &(WGPUPipelineLayoutDescriptor){
        .label = sv("pll"), .bindGroupLayoutCount = 1, .bindGroupLayouts = &r->bgl
    });
    WGPUBindGroupEntry bg_entries[2] = {
        {.binding = 0, .buffer = r->in_buf, .offset = 0, .size = INPUT_WORDS * sizeof(uint32_t)},
        {.binding = 1, .buffer = r->out_buf, .offset = 0, .size = OUTPUT_WORDS * sizeof(uint32_t)}
    };
    r->bg = wgpuDeviceCreateBindGroup(r->device, &(WGPUBindGroupDescriptor){
        .label = sv("bg0"), .layout = r->bgl, .entryCount = 2, .entries = bg_entries
    });
    return true;
}

static void runner_destroy(Runner *r) {
    if (r->bg) wgpuBindGroupRelease(r->bg);
    if (r->pll) wgpuPipelineLayoutRelease(r->pll);
    if (r->bgl) wgpuBindGroupLayoutRelease(r->bgl);
    if (r->read_buf) wgpuBufferRelease(r->read_buf);
    if (r->out_buf) wgpuBufferRelease(r->out_buf);
    if (r->in_buf) wgpuBufferRelease(r->in_buf);
    if (r->queue) wgpuQueueRelease(r->queue);
    if (r->device) wgpuDeviceRelease(r->device);
    if (r->adapter) wgpuAdapterRelease(r->adapter);
    if (r->instance) wgpuInstanceRelease(r->instance);
}

static void run_one_case(Runner *r, const CaseFile *cf) {
    static const uint32_t zeros[OUTPUT_WORDS] = {0};
    char *src = read_text_file(cf->path);
    if (!src) {
        char line[512];
        int n = snprintf(line, sizeof line, "%s error: cannot read file\n", cf->name);
        emit_raw(line, (size_t)n);
        return;
    }

    Directives dir;
    parse_directives(src, &dir);

    g_err_count = 0;
    g_err_msg[0] = '\0';

    WGPUShaderSourceWGSL wgsl = {
        .chain = {.sType = WGPUSType_ShaderSourceWGSL},
        .code = sv(src)
    };
    WGPUShaderModule mod = wgpuDeviceCreateShaderModule(r->device, &(WGPUShaderModuleDescriptor){
        .nextInChain = &wgsl.chain,
        .label = sv(cf->name)
    });
    wgpuDevicePoll(r->device, false, NULL);

    WGPUComputePipeline pipe = NULL;
    if (g_err_count == 0 && mod) {
        WGPUConstantEntry constants[MAX_OVERRIDES];
        for (size_t i = 0; i < dir.noverrides; i++) {
            constants[i] = (WGPUConstantEntry){
                .nextInChain = NULL,
                .key = sv(dir.keys[i]),
                .value = dir.values[i]
            };
        }
        WGPUComputePipelineDescriptor cpd = {
            .label = sv(cf->name),
            .layout = r->pll,
            .compute = {
                .module = mod,
                .entryPoint = sv("main"),
                .constantCount = dir.noverrides,
                .constants = dir.noverrides ? constants : NULL
            }
        };
        pipe = wgpuDeviceCreateComputePipeline(r->device, &cpd);
        wgpuDevicePoll(r->device, false, NULL);
    }

    uint32_t out_words[OUTPUT_WORDS];
    memset(out_words, 0, sizeof out_words);

    if (g_err_count == 0 && pipe) {
        wgpuQueueWriteBuffer(r->queue, r->out_buf, 0, zeros, sizeof zeros);
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(r->device, NULL);
        WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(enc, NULL);
        wgpuComputePassEncoderSetPipeline(pass, pipe);
        wgpuComputePassEncoderSetBindGroup(pass, 0, r->bg, 0, NULL);
        wgpuComputePassEncoderDispatchWorkgroups(pass, dir.dx, dir.dy, dir.dz);
        wgpuComputePassEncoderEnd(pass);
        wgpuComputePassEncoderRelease(pass);
        wgpuCommandEncoderCopyBufferToBuffer(enc, r->out_buf, 0, r->read_buf, 0, sizeof out_words);
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, NULL);
        wgpuCommandEncoderRelease(enc);
        wgpuDevicePoll(r->device, false, NULL);
        if (g_err_count == 0 && cb) {
            wgpuQueueSubmit(r->queue, 1, &cb);
            int map_state = 0;
            wgpuBufferMapAsync(r->read_buf, WGPUMapMode_Read, 0, sizeof out_words, (WGPUBufferMapCallbackInfo){
                .mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_map, .userdata1 = &map_state});
            while (map_state == 0) wgpuDevicePoll(r->device, true, NULL);
            if (map_state > 0) {
                const void *ptr = wgpuBufferGetConstMappedRange(r->read_buf, 0, sizeof out_words);
                if (ptr) memcpy(out_words, ptr, sizeof out_words);
                wgpuBufferUnmap(r->read_buf);
            } else if (g_err_count == 0) {
                g_err_count = 1;
                snprintf(g_err_msg, sizeof g_err_msg, "readback map failed");
            }
        }
        if (cb) wgpuCommandBufferRelease(cb);
    }

    if (pipe) wgpuComputePipelineRelease(pipe);
    if (mod) wgpuShaderModuleRelease(mod);
    free(src);

    char buf[8192];
    int pos = 0;
    if (g_err_count > 0) {
        pos = snprintf(buf, sizeof buf, "%s error: %s\n", cf->name, g_err_msg[0] ? g_err_msg : "unknown error");
        emit_raw(buf, (size_t)pos);
        return;
    }

    uint64_t hash = fnv64_words(out_words, OUTPUT_WORDS);
    uint32_t nz_idx[OUTPUT_WORDS];
    size_t nz = 0;
    for (uint32_t i = 0; i < OUTPUT_WORDS; i++) {
        if (out_words[i] != 0) nz_idx[nz++] = i;
    }

    pos += snprintf(buf + pos, sizeof buf - (size_t)pos, "%s ok hash=%016llx nz=%zu",
                    cf->name, (unsigned long long)hash, nz);
    if (nz == 0) {
        pos += snprintf(buf + pos, sizeof buf - (size_t)pos, " (all-zero)");
    } else if (nz <= 128) {
        for (size_t k = 0; k < nz && pos < (int)sizeof buf - 32; k++) {
            uint32_t idx = nz_idx[k];
            pos += snprintf(buf + pos, sizeof buf - (size_t)pos, " %u=%08x", idx, out_words[idx]);
        }
    } else {
        for (size_t k = 0; k < 64 && pos < (int)sizeof buf - 32; k++) {
            uint32_t idx = nz_idx[k];
            pos += snprintf(buf + pos, sizeof buf - (size_t)pos, " %u=%08x", idx, out_words[idx]);
        }
        pos += snprintf(buf + pos, sizeof buf - (size_t)pos, " ...");
        for (size_t k = nz - 16; k < nz && pos < (int)sizeof buf - 32; k++) {
            uint32_t idx = nz_idx[k];
            pos += snprintf(buf + pos, sizeof buf - (size_t)pos, " %u=%08x", idx, out_words[idx]);
        }
    }
    if (pos >= (int)sizeof buf - 2) pos = (int)sizeof buf - 2;
    buf[pos++] = '\n';
    emit_raw(buf, (size_t)pos);
}

static int run_child(const CaseFile *cases, size_t count, size_t skip) {
    static const int sigs[] = {SIGABRT, SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE, SIGALRM, SIGSYS};
    for (size_t i = 0; i < sizeof sigs / sizeof sigs[0]; i++) signal(sigs[i], on_death);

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
    bool check_f16 = false;
    bool is_child = false;
    size_t skip = 0;
    const char *dir = NULL;
    CaseFile *cases = NULL;
    size_t count = 0, cap = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--check-f16") == 0) {
            check_f16 = true;
        } else if (strcmp(argv[i], "--child") == 0 && i + 1 < argc) {
            is_child = true;
            skip = (size_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--dir") == 0 && i + 1 < argc) {
            dir = argv[++i];
        } else {
            add_case(&cases, &count, &cap, argv[i]);
        }
    }

    if (check_f16) {
        Runner r;
        if (!runner_init(&r)) {
            fprintf(stderr, "cannot open WebGPU device\n");
            return 2;
        }
        printf("shader_f16=%d\n", r.has_f16 ? 1 : 0);
        runner_destroy(&r);
        return 0;
    }

    if (count == 0) {
        scan_dir(dir ? dir : "tests/native/neon_shaders/cases", &cases, &count, &cap);
    }
    if (count == 0) {
        fprintf(stderr, "no .wgsl cases found\n");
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
        char line[9000];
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
