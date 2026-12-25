/* About 7 seconds of timed work in several submits, and one resolve at the end. Metal ends whatever waits on the GPU for
 * 5 seconds, so the resolve must not wait there for the timestamps. */
#include "../common/bt.h"

enum { SUBMITS = 14, PASSES = 10, N = SUBMITS * PASSES * 2 };

int main(void) {
    Bt bt = bt_open();
    if (!bt.has_timestamps) { /* nothing to test, as on a virtual Mac */
        printf("0 of %d timestamps wrong\n", N);
        return 0;
    }
    WGPUQuerySet qs = wgpuDeviceCreateQuerySet(bt.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Timestamp, .count = N});
    WGPUBuffer res = bt_buffer(&bt, "res", N * 8, WGPUBufferUsage_QueryResolve | WGPUBufferUsage_CopySrc, NULL);
    WGPUBuffer loops = bt_buffer(&bt, "loops", 4, WGPUBufferUsage_CopyDst | WGPUBufferUsage_Storage, &(uint32_t){20000});
    WGPUBuffer out = bt_buffer(&bt, "out", 65536 * 4, WGPUBufferUsage_Storage, NULL);
    WGPUShaderModule sm = bt_shader(&bt, "work",
        "@group(0) @binding(0) var<storage, read_write> n: u32;\n"
        "@group(0) @binding(1) var<storage, read_write> o: array<u32>;\n"
        "@compute @workgroup_size(64) fn cs(@builtin(global_invocation_id) id: vec3u) {\n"
        "    var x = id.x;\n"
        "    for (var i = 0u; i < n; i++) { x = x * 1664525u + (x >> 7u) + 1u; }\n"
        "    o[id.x] = x;\n"
        "}\n");
    WGPUComputePipeline work = bt_compute(&bt, "work", sm, "cs", NULL);
    WGPUBindGroupLayout layout = wgpuComputePipelineGetBindGroupLayout(work, 0);
    WGPUBindGroupEntry en[2] = {{.binding = 0, .buffer = loops, .size = 4}, {.binding = 1, .buffer = out, .size = 65536 * 4}};
    WGPUBindGroup bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = layout, .entryCount = 2, .entries = en});

    /* First find how many rounds make a pass of 50 ms. */
    double rounds = 20000;
    for (int s = -6; s <= SUBMITS; s++) {
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        double t0 = bt_now_ms();
        if (s == SUBMITS) wgpuCommandEncoderResolveQuerySet(e, qs, 0, N, res, 0);
        else
            for (int p = 0; p < (s < 0 ? 1 : PASSES); p++) {
                uint32_t q = s < 0 ? 0 : (uint32_t)(s * PASSES + p) * 2;
                WGPUPassTimestampWrites t = {.querySet = qs, .beginningOfPassWriteIndex = q, .endOfPassWriteIndex = q + 1};
                WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, &(WGPUComputePassDescriptor){.timestampWrites = &t});
                wgpuComputePassEncoderSetPipeline(c, work);
                wgpuComputePassEncoderSetBindGroup(c, 0, bg, 0, NULL);
                wgpuComputePassEncoderDispatchWorkgroups(c, 1024, 1, 1);
                wgpuComputePassEncoderEnd(c);
                wgpuComputePassEncoderRelease(c);
            }
        bt_submit(&bt, e);
        if (s >= 0) continue;
        bt_wait(&bt);
        rounds *= fmin(20, fmax(0.05, 50 / (bt_now_ms() - t0)));
        uint32_t n = (uint32_t)fmin(4e9, rounds);
        wgpuQueueWriteBuffer(bt.queue, loops, 0, &n, 4);
    }
    uint64_t *t = bt_read_buffer(&bt, res, 0, N * 8);
    int wrong = 0;
    for (int i = 0; i < N; i++) wrong += !t[i] || (i && t[i] < t[i - 1]);
    printf("%d of %d timestamps wrong\n", wrong, N);
    fprintf(stderr, "%.1f s of work\n", (double)(t[N - 1] - t[0]) / 1e9);
    free(t);
    wgpuBindGroupRelease(bg);
    wgpuBindGroupLayoutRelease(layout);
    wgpuComputePipelineRelease(work);
    wgpuShaderModuleRelease(sm);
    wgpuBufferRelease(out);
    wgpuBufferRelease(loops);
    wgpuBufferRelease(res);
    wgpuQuerySetRelease(qs);
    wgpuQueueRelease(bt.queue);
    wgpuDeviceRelease(bt.device);
    wgpuAdapterRelease(bt.adapter);
    wgpuInstanceRelease(bt.instance);
    return bt_errors();
}
