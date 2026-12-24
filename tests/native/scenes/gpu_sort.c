/* Sorts 4 million key/payload pairs with a radix sort, 1 million keys with a bitonic sort, and runs
 * a 4 million entry prefix sum. Everything is checked exactly on the CPU; any difference exits 1.
 * The picture plots key against position: top, the input; middle, one radix pass before the end;
 * bottom, sorted. Columns are the four kinds of input. --samples is log2 of the key count. */
#include "../common/b_util.h"

typedef struct {
    uint32_t count, shift, blocks, mode, source, parent, has_parent, panel, k, j, seed, plot_mode, plot_w, plot_h, image_w, image_h;
} Params;
typedef struct { uint32_t inversions, xor_keys, sum_keys, lowest, highest, digits[8][16]; } Stats;
enum { GENERATE, COPY_KEYS, SCAN_REDUCE, SCAN_SPREAD, COUNT, SCATTER, BLOCK_SORT, FLIP, STEP, FINISH, CHECK, PLOT, PIPES };
static const char *const ENTRIES[PIPES] = {"generate", "copy_keys", "scan_reduce", "scan_spread", "radix_count", "radix_scatter",
                                           "bitonic_block", "bitonic_flip", "bitonic_step", "bitonic_finish", "check", "scatter_plot"};
#define MAX_SLOTS 512u

static Bt bt;
static WGPUComputePipeline pipes[PIPES];
static WGPUBuffer b_params;
static WGPUBindGroup g_params;
static uint32_t slot;
static uint64_t dispatches;

static void run(WGPUCommandEncoder e, int pipe, WGPUBindGroup g, Params p, uint32_t groups) {
    if (slot == MAX_SLOTS) { fprintf(stderr, "too many passes\n"); exit(2); }
    wgpuQueueWriteBuffer(bt.queue, b_params, slot * 256, &p, sizeof p);
    WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
    wgpuComputePassEncoderSetPipeline(c, pipes[pipe]);
    wgpuComputePassEncoderSetBindGroup(c, 0, g, 0, NULL);
    wgpuComputePassEncoderSetBindGroup(c, 1, g_params, 1, &(uint32_t){slot++ * 256});
    wgpuComputePassEncoderDispatchWorkgroups(c, groups, 1, 1);
    wgpuComputePassEncoderEnd(c);
    wgpuComputePassEncoderRelease(c);
    dispatches++;
}

/* Exclusive prefix sum of the first `count` words of the group's `sums` buffer; the sums of each
 * level's blocks are stored after it. */
static void scan(WGPUCommandEncoder e, WGPUBindGroup g, Params p, uint32_t count) {
    uint32_t start[4] = {0}, size[4] = {count}, levels = 1;
    while (size[levels - 1] > 256) {
        start[levels] = start[levels - 1] + size[levels - 1];
        size[levels] = (size[levels - 1] + 255) / 256;
        levels++;
    }
    for (uint32_t l = 0; l + 1 < levels; l++) {
        p.count = size[l]; p.source = start[l]; p.parent = start[l + 1];
        run(e, SCAN_REDUCE, g, p, size[l + 1]);
    }
    for (uint32_t l = levels; l-- > 0;) {
        p.count = size[l]; p.source = start[l]; p.has_parent = l + 1 < levels; p.parent = p.has_parent ? start[l + 1] : 0;
        run(e, SCAN_SPREAD, g, p, (size[l] + 255) / 256);
    }
}

static uint32_t pcg(uint32_t v) {
    uint32_t s = v * 747796405u + 2891336453u, w = ((s >> ((s >> 28) + 4)) ^ s) * 277803737u;
    return w >> 22 ^ w;
}
static uint32_t make_key(uint32_t i, uint32_t mode, uint32_t seed) {
    uint32_t r = pcg(i ^ seed);
    if (mode == 0) return r;
    if (mode == 1) return (r >> 28) * 0x0f0f0f0fu + 0x08080808u;
    if (mode == 2) {
        uint32_t r2 = pcg(r), bits;
        float f = (float)((int32_t)((r & 0xffff) + (r >> 16) + (r2 & 0xffff) + (r2 >> 16)) - 131070) / 8192.0f;
        memcpy(&bits, &f, 4);
        return bits ^ ((uint32_t)((int32_t)bits >> 31) | 0x80000000u);
    }
    uint32_t phase = (i * 6 >> 9) & 8191, t = phase < 8191 - phase ? phase : 8191 - phase;
    uint32_t s = ((t * t) >> 12) * (12288 - 2 * t) >> 12;
    return (s < 4095 ? s : 4095) * 900000u + 200000000u + (r >> 5) + (uint32_t)__builtin_popcount(r) * 1000000u;
}
static int by_value(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

static int failures;
static void expect(bool ok, const char *what, uint32_t frame, uint64_t at) {
    if (ok) return;
    failures++;
    fprintf(stderr, "frame %u: %s wrong, first at %llu\n", frame, what, (unsigned long long)at);
}

static void verify(uint32_t f, uint32_t mode, uint32_t seed, uint32_t n, uint32_t n_bitonic, WGPUBuffer sorted, WGPUBuffer sums, WGPUBuffer bitonic, WGPUBuffer stats) {
    uint32_t *input = malloc(n * 4ull), at = 0;
    for (uint32_t i = 0; i < n; i++) input[i] = make_key(i, mode, seed);
    /* Strictly increasing (key, original position) pairs whose keys match the input at that position
     * can only be the one correct stable sort. */
    uint32_t(*out)[2] = bt_read_buffer(&bt, sorted, 0, n * 8ull);
    bool ok = true;
    for (uint32_t i = 0; i < n && ok; i++) {
        at = i;
        ok = out[i][1] < n && input[out[i][1]] == out[i][0] && (!i || out[i - 1][0] < out[i][0] || (out[i - 1][0] == out[i][0] && out[i - 1][1] < out[i][1]));
    }
    expect(ok, "radix sort", f, at);
    free(out);

    uint32_t *ps = bt_read_buffer(&bt, sums, 0, n * 4ull), total = 0;
    ok = true;
    for (uint32_t i = 0; i < n && ok; i++) { at = i; ok = ps[i] == total; total += input[i] & 63; }
    expect(ok, "prefix sum", f, at);
    free(ps);

    Stats want = {.lowest = ~0u}, *got = bt_read_buffer(&bt, stats, 0, sizeof *got);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t k = input[i];
        want.xor_keys ^= k;
        want.sum_keys += k;
        if (k < want.lowest) want.lowest = k;
        if (k > want.highest) want.highest = k;
        for (int d = 0; d < 8; d++) want.digits[d][k >> (4 * d) & 15]++;
    }
    expect(!memcmp(&want, got, sizeof want), "storage atomics", f, 0);
    free(got);

    uint32_t *bs = bt_read_buffer(&bt, bitonic, 0, n_bitonic * 4ull);
    qsort(input, n_bitonic, 4, by_value);
    for (at = 0; at < n_bitonic && bs[at] == input[at]; at++) {}
    expect(at == n_bitonic, "bitonic sort", f, at);
    free(bs);
    free(input);
}

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1920, 1080, 4, 22);
    if (a.samples < 12 || a.samples > 23) { fprintf(stderr, "--samples is log2 of the key count, 12 to 23\n"); return 2; }
    const uint32_t n = 1u << a.samples, n_bitonic = n < 1u << 20 ? n : 1u << 20, blocks = n / 1024, histogram = blocks * 16;
    bt = bt_open();
    WGPUShaderModule m = bt_shader_file(&bt, "gpu_sort.wgsl");
    WGPUBindGroupLayoutEntry le[5];
    for (uint32_t i = 0; i < 5; i++)
        le[i] = (WGPUBindGroupLayoutEntry){.binding = i, .visibility = WGPUShaderStage_Compute,
                                           .buffer = {.type = i ? WGPUBufferBindingType_Storage : WGPUBufferBindingType_ReadOnlyStorage}};
    WGPUBindGroupLayout layouts[2] = {
        wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 5, .entries = le}),
        b_dynamic_uniform_layout(&bt, WGPUShaderStage_Compute, sizeof(Params))};
    WGPUPipelineLayout layout = b_pipeline_layout(&bt, layouts, 2);
    for (int i = 0; i < PIPES; i++) pipes[i] = bt_compute(&bt, ENTRIES[i], m, ENTRIES[i], layout);
    b_params = bt_buffer(&bt, "params", MAX_SLOTS * 256, WGPUBufferUsage_Uniform, NULL);
    g_params = B_GROUP(&bt, layouts[1], B_RANGE(0, b_params, 0, sizeof(Params)));

    WGPUBufferUsage st = WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc;
    WGPUBuffer pairs[2] = {bt_buffer(&bt, "pairs a", n * 8ull, st, NULL), bt_buffer(&bt, "pairs b", n * 8ull, st, NULL)};
    WGPUBuffer counts = bt_buffer(&bt, "digit counts", (histogram + histogram / 128 + 1024) * 4ull, st, NULL);
    WGPUBuffer sums = bt_buffer(&bt, "sums", (n + n / 128 + 1024) * 4ull, st, NULL);
    WGPUBuffer keys = bt_buffer(&bt, "bitonic keys", n_bitonic * 4ull, st, NULL);
    WGPUBuffer stats = bt_buffer(&bt, "stats", sizeof(Stats), st, NULL);
    WGPUBuffer plot = bt_buffer(&bt, "plot", (uint64_t)a.width * a.height * 4, st, NULL);
    WGPUBindGroup g[2], g_sums, g_keys;
    for (int i = 0; i < 2; i++) g[i] = B_GROUP(&bt, layouts[0], B_BUF(0, pairs[i]), B_BUF(1, pairs[1 - i]), B_BUF(2, counts), B_BUF(3, stats), B_BUF(4, plot));
    g_sums = B_GROUP(&bt, layouts[0], B_BUF(0, pairs[0]), B_BUF(1, pairs[1]), B_BUF(2, sums), B_BUF(3, stats), B_BUF(4, plot));
    g_keys = B_GROUP(&bt, layouts[0], B_BUF(0, pairs[0]), B_BUF(1, pairs[1]), B_BUF(2, keys), B_BUF(3, stats), B_BUF(4, plot));

    WGPUTexture image = bt_texture(&bt, "image", a.width, a.height, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_StorageBinding | WGPUTextureUsage_CopySrc);
    WGPUTextureView image_view = wgpuTextureCreateView(image, NULL);
    WGPUComputePipeline show = bt_compute(&bt, "show", m, "show", NULL);
    Params base = {.count = n, .blocks = blocks, .plot_w = a.width / 4, .plot_h = a.height / 3, .image_w = a.width, .image_h = a.height};

    double cpu = 0, wall = 0;
    for (uint32_t f = 0; f < a.frames; f++) {
        Params p = base;
        p.mode = p.plot_mode = f % 4;
        p.seed = pcg(f / 4 + 1);
        slot = 0;
        const Stats zero = {.lowest = ~0u};
        double t0 = bt_now_ms();
        wgpuQueueWriteBuffer(bt.queue, stats, 0, &zero, sizeof zero);

        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        if (f % 4 == 0) wgpuCommandEncoderClearBuffer(e, plot, 0, WGPU_WHOLE_SIZE);
        run(e, GENERATE, g[1], p, n / 256);
        p.panel = f % 4;
        run(e, PLOT, g[0], p, n / 256);
        Params q = p;
        q.k = 63;
        run(e, COPY_KEYS, g_sums, q, n / 256);
        q.k = ~0u;
        q.count = n_bitonic;
        run(e, COPY_KEYS, g_keys, q, n_bitonic / 256);
        scan(e, g_sums, p, n);
        b_submit(&bt, e);

        e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        run(e, BLOCK_SORT, g_keys, q, n_bitonic / 1024);
        for (q.k = 2048; q.k <= n_bitonic; q.k *= 2) {
            run(e, FLIP, g_keys, q, n_bitonic / 512);
            for (q.j = q.k / 2; q.j > 512; q.j /= 2) run(e, STEP, g_keys, q, n_bitonic / 512);
            run(e, FINISH, g_keys, q, n_bitonic / 512);
        }
        b_submit(&bt, e);

        e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        for (uint32_t pass = 0; pass < 8; pass++) {
            p.shift = pass * 4;
            run(e, COUNT, g[pass & 1], p, blocks);
            scan(e, g[pass & 1], p, histogram);
            run(e, SCATTER, g[pass & 1], p, blocks);
            if (pass < 6) continue;
            p.panel = f % 4 + (pass - 5) * 4;
            run(e, PLOT, g[~pass & 1], p, n / 256);
        }
        run(e, CHECK, g[0], p, n / 256);
        cpu += bt_now_ms() - t0;
        cpu += b_submit(&bt, e);
        bt_wait(&bt);
        wall += bt_now_ms() - t0;
        verify(f, p.mode, p.seed, n, n_bitonic, pairs[0], sums, keys, stats);
    }

    WGPUBindGroup g_show = B_CGROUP(&bt, show, 0, B_BUF(4, plot), B_TEX(5, image_view));
    WGPUBindGroupLayout show_params = wgpuComputePipelineGetBindGroupLayout(show, 1);
    WGPUBindGroup shown[2] = {g_show, B_GROUP(&bt, show_params, B_RANGE(0, b_params, 0, sizeof(Params)))};
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    b_dispatch(e, show, shown, 2, (a.width + 7) / 8, (a.height + 7) / 8, 1);
    b_submit(&bt, e);
    void *px = bt_read_texture(&bt, image, a.width, a.height, 4);
    bt_save_rgba8(&a, px, a.width, a.height);
    free(px);
    if (failures) fprintf(stderr, "%d checks failed\n", failures);
    int status = bt_finish(&bt, "gpu_sort", &a, cpu / a.frames, wall / a.frames, 0, dispatches);
    return failures ? 1 : status;
}
