/* Runs the programs of gen.py and compares what they write with the answers.
 *   loops DIR COUNT   reads DIR/K.wgsl and DIR/answers; prints the numbers of the wrong programs, exits 1 if any */
#include "../common/bt.h"

enum { BYTES = 32 * 64 * 4, BATCH = 50 };
static const char *const KINDS[] = {"plain", "break", "continue", "return", "nested", "switch", "break if", "mix"};

int main(int argc, char **argv) {
    if (argc != 3) { fprintf(stderr, "usage: loops DIR COUNT\n"); return 2; }
    uint32_t count = (uint32_t)atoi(argv[2]), first[BYTES / 4], shared[64], wrong[8] = {0}, total = 0;
    char path[4096];
    snprintf(path, sizeof path, "%s/answers", argv[1]);
    FILE *f = fopen(path, "rb");
    uint32_t *want = malloc((size_t)count * BYTES);
    if (!f || !want || fread(want, BYTES, count, f) != count) { fprintf(stderr, "no answers in %s\n", path); return 2; }
    fclose(f);
    for (uint32_t i = 0; i < BYTES / 4; i++) first[i] = i % 64 + 1 + (i % 64 > 2) * (i / 64 * 5 & 15);
    for (uint32_t i = 0; i < 64; i++) shared[i] = i + 1;

    Bt bt = bt_open();
    WGPUBuffer u = bt_buffer(&bt, "u", sizeof shared, WGPUBufferUsage_Storage, shared);
    WGPUBuffer all = bt_buffer(&bt, "all", (uint64_t)count * BYTES, WGPUBufferUsage_CopyDst | WGPUBufferUsage_CopySrc, NULL);
    WGPUCommandEncoder enc = NULL;
    for (uint32_t k = 0; k < count; k++) {
        snprintf(path, sizeof path, "%s/%u.wgsl", argv[1], k);
        char *wgsl = bt_read_file(path);
        WGPUShaderModule m = bt_shader(&bt, path, wgsl);
        WGPUComputePipeline p = bt_compute(&bt, path, m, "main", NULL);
        WGPUBuffer o = bt_buffer(&bt, "o", BYTES, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, first);
        WGPUBindGroupLayout layout = wgpuComputePipelineGetBindGroupLayout(p, 0);
        WGPUBindGroupEntry entries[2] = {{.binding = 0, .buffer = o, .size = BYTES}, {.binding = 1, .buffer = u, .size = sizeof shared}};
        WGPUBindGroup g = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = layout, .entryCount = 2, .entries = entries});
        if (!enc) enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(enc, NULL);
        wgpuComputePassEncoderSetPipeline(pass, p);
        wgpuComputePassEncoderSetBindGroup(pass, 0, g, 0, NULL);
        wgpuComputePassEncoderDispatchWorkgroups(pass, 1, 1, 1);
        wgpuComputePassEncoderEnd(pass);
        wgpuComputePassEncoderRelease(pass);
        wgpuCommandEncoderCopyBufferToBuffer(enc, o, 0, all, (uint64_t)k * BYTES, BYTES);
        if (k % BATCH == BATCH - 1 || k == count - 1) { bt_submit(&bt, enc); bt_wait(&bt); enc = NULL; }
        wgpuBindGroupRelease(g);
        wgpuBindGroupLayoutRelease(layout);
        wgpuBufferRelease(o);
        wgpuComputePipelineRelease(p);
        wgpuShaderModuleRelease(m);
        free(wgsl);
    }
    uint32_t *got = bt_read_buffer(&bt, all, 0, (uint64_t)count * BYTES);
    printf("wrong:");
    for (uint32_t k = 0; k < count; k++)
        if (memcmp(got + (size_t)k * BYTES / 4, want + (size_t)k * BYTES / 4, BYTES)) { printf(" %u", k); wrong[k / 2 % 8]++; total++; }
    printf("\n%u of %u programs wrong (", total, count);
    for (int i = 0; i < 8; i++) printf("%s%s %u", i ? ", " : "", KINDS[i], wrong[i]);
    printf("), %d errors\n", bt.errors);
    return total || bt.errors;
}
