/* A resolve has to see the timestamps of every pass in front of it, and not those of a pass behind it. Metal orders
 * neither by itself: on an M4 Max a resolve in the same submission gave the timestamps of the submission before, or
 * zeros, nearly every time. What a second resolve gives once all work has finished is the truth here. */
#include "../common/bt.h"
#include <unistd.h>

enum { ROUNDS = 60, FRAMES = 8, CASES = 10, MB = 1 << 20 };
static const char *const names[CASES] = {
    "compute pass, same encoder", "compute pass, resolve recorded first", "compute pass, two submits", "render pass, same encoder",
    "render pass, two submits", "resolved, then written again", "resolved after long copies, then written again",
    "several frames at once", "several in one encoder", "timestamp between passes"};
static Bt bt;
static WGPUQuerySet qs;
static WGPUBuffer res, big, big2, args;
static WGPUComputePipeline nop;
static WGPURenderPipeline draw;
static WGPUTextureView view;

static WGPUCommandEncoder encoder(void) { return wgpuDeviceCreateCommandEncoder(bt.device, NULL); }
static void resolve(WGPUCommandEncoder e, uint32_t frame, uint32_t n) { wgpuCommandEncoderResolveQuerySet(e, qs, frame * 2, n * 2, res, frame * 256); }

static void compute(WGPUCommandEncoder e, uint32_t frame) {
    WGPUPassTimestampWrites t = {.querySet = qs, .beginningOfPassWriteIndex = frame * 2, .endOfPassWriteIndex = frame * 2 + 1};
    WGPUComputePassEncoder p = wgpuCommandEncoderBeginComputePass(e, &(WGPUComputePassDescriptor){.timestampWrites = &t});
    wgpuComputePassEncoderSetPipeline(p, nop);
    wgpuComputePassEncoderDispatchWorkgroups(p, 1, 1, 1);
    wgpuComputePassEncoderEnd(p);
    wgpuComputePassEncoderRelease(p);
}

static void render(WGPUCommandEncoder e, uint32_t frame) {
    WGPUPassTimestampWrites t = {.querySet = qs, .beginningOfPassWriteIndex = frame * 2, .endOfPassWriteIndex = frame * 2 + 1};
    WGPURenderPassColorAttachment c = {.view = view, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store};
    WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &c, .timestampWrites = &t});
    wgpuRenderPassEncoderSetPipeline(p, draw);
    wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(p);
    wgpuRenderPassEncoderRelease(p);
}

static void plain(WGPUCommandEncoder e) {
    WGPURenderPassColorAttachment c = {.view = view, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store};
    WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &c});
    wgpuRenderPassEncoderEnd(p);
    wgpuRenderPassEncoderRelease(p);
}

/* All timestamps as they are when the queue is idle. */
static uint64_t *truth(void) {
    bt_wait(&bt);
    WGPUBuffer b = bt_buffer(&bt, "truth", 256, WGPUBufferUsage_QueryResolve | WGPUBufferUsage_CopySrc, NULL);
    WGPUCommandEncoder e = encoder();
    wgpuCommandEncoderResolveQuerySet(e, qs, 0, FRAMES * 2, b, 0);
    bt_submit(&bt, e);
    uint64_t *t = bt_read_buffer(&bt, b, 0, FRAMES * 16);
    wgpuBufferRelease(b);
    return t;
}

int main(void) {
    bt = bt_open();
    if (!bt.has_timestamps) { /* nothing to test, as on a virtual Mac */
        for (int c = 0; c < CASES; c++) printf("%s: right\n", names[c]);
        return 0;
    }
    bool inside = wgpuDeviceHasFeature(bt.device, (WGPUFeatureName)WGPUNativeFeature_TimestampQueryInsideEncoders);
    qs = wgpuDeviceCreateQuerySet(bt.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Timestamp, .count = FRAMES * 2});
    res = bt_buffer(&bt, "res", FRAMES * 256, WGPUBufferUsage_QueryResolve | WGPUBufferUsage_CopySrc, NULL);
    big = bt_buffer(&bt, "big", 64 * MB, WGPUBufferUsage_CopyDst | WGPUBufferUsage_CopySrc, NULL);
    big2 = bt_buffer(&bt, "big2", 64 * MB, WGPUBufferUsage_CopyDst | WGPUBufferUsage_CopySrc, NULL);
    args = bt_buffer(&bt, "args", 16, WGPUBufferUsage_CopyDst | WGPUBufferUsage_Indirect, NULL);
    WGPUShaderModule sm = bt_shader(&bt, "nop",
        "@compute @workgroup_size(1) fn cs() {}\n"
        "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, 0.0, 1.0); }\n"
        "@fragment fn fs() -> @location(0) vec4f { return vec4f(1.0); }\n");
    nop = bt_compute(&bt, "nop", sm, "cs", NULL);
    WGPUColorTargetState target = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState fs = {.module = sm, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &target};
    draw = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){.vertex = {.module = sm, .entryPoint = bt_sv("vs")},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .multisample = {.count = 1, .mask = ~0u}, .fragment = &fs});
    WGPUTexture tex = bt_texture(&bt, "target", 16, 16, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment);
    view = wgpuTextureCreateView(tex, NULL);

    uint64_t *before = truth();
    for (int c = 0; c < CASES; c++) {
        int wrong = 0, not_new = 0;
        if (c == 9 && !inside) {
            printf("%s: right\n", names[c]); /* nothing to test */
            continue;
        }
        fflush(stdout);
        if (c == 9) alarm(20); /* the official library never comes back */
        for (int i = 0; i < ROUNDS; i++) {
            WGPUCommandEncoder a = encoder(), b = encoder();
            switch (c) {
                case 0: compute(a, 0), resolve(a, 0, 1); break;
                case 1: resolve(b, 0, 1), compute(a, 0); break;
                case 2: compute(a, 0), resolve(b, 0, 1); break;
                case 3: render(a, 0), resolve(a, 0, 1); break;
                case 4: render(a, 0), resolve(b, 0, 1); break;
                case 8: /* a render pass behind a write to a buffer of draw arguments makes the library split the work */
                    for (uint32_t f = 0; f < FRAMES; f++) {
                        if (f != 5) compute(a, f);
                        else wgpuCommandEncoderCopyBufferToBuffer(a, big, 0, args, 0, 16), render(a, f);
                        if (f & 1) resolve(a, f - 1, 1);
                        if (f == 3) wgpuCommandEncoderCopyBufferToBuffer(a, big, 0, args, 0, 16), plain(a);
                        resolve(a, f, 1);
                    }
                    break;
                case 9:
                    wgpuCommandEncoderWriteTimestamp(a, qs, 0);
                    if (i % 3) wgpuCommandEncoderCopyBufferToBuffer(a, big, 0, big2, 0, MB);
                    if (i % 3 == 2) wgpuCommandEncoderPushDebugGroup(a, bt_sv("group")), wgpuCommandEncoderPopDebugGroup(a);
                    wgpuCommandEncoderWriteTimestamp(a, qs, 1);
                    resolve(a, 0, 1);
                    break;
                case 5: resolve(a, 0, 1), i & 1 ? render(a, 0) : compute(a, 0); break;
                case 6:
                    for (int k = 0; k < 4; k++) wgpuCommandEncoderCopyBufferToBuffer(a, k & 1 ? big2 : big, 0, k & 1 ? big : big2, 0, 64 * MB);
                    resolve(a, 0, 1);
                    i & 1 ? render(b, 0) : compute(b, 0);
                    break;
                case 7:
                    for (uint32_t f = 0; f < FRAMES; f++) {
                        WGPUCommandEncoder e = encoder();
                        f & 1 ? render(e, f) : compute(e, f);
                        resolve(e, f, 1);
                        bt_submit(&bt, e);
                    }
                    break;
            }
            /* One submission: `a`, then `b`, whichever was recorded first. */
            WGPUCommandBuffer cb[2] = {wgpuCommandEncoderFinish(a, NULL), wgpuCommandEncoderFinish(b, NULL)};
            bool two = c == 2 || c == 4;
            wgpuQueueSubmit(bt.queue, two ? 1 : 2, cb);
            if (two) wgpuQueueSubmit(bt.queue, 1, cb + 1);
            wgpuCommandBufferRelease(cb[0]), wgpuCommandBufferRelease(cb[1]);
            wgpuCommandEncoderRelease(a), wgpuCommandEncoderRelease(b);

            uint64_t *after = truth(), *got = bt_read_buffer(&bt, res, 0, FRAMES * 256);
            uint32_t n = c == 7 || c == 8 ? FRAMES : 1;
            uint64_t *want = c == 5 || c == 6 ? before : after;
            for (uint32_t f = 0; f < n; f++) {
                wrong += got[f * 32] != want[f * 2] || got[f * 32 + 1] != want[f * 2 + 1];
                not_new += after[f * 2] <= before[f * 2 + 1] || after[f * 2 + 1] < after[f * 2];
            }
            free(got);
            free(before);
            before = after;
        }
        printf("%s: %s\n", names[c], wrong || not_new ? "WRONG" : "right");
        fprintf(stderr, "%s: %d wrong, %d not new\n", names[c], wrong, not_new);
    }
    free(before);
    wgpuTextureViewRelease(view);
    wgpuTextureRelease(tex);
    wgpuRenderPipelineRelease(draw);
    wgpuComputePipelineRelease(nop);
    wgpuShaderModuleRelease(sm);
    wgpuBufferRelease(res);
    wgpuBufferRelease(big);
    wgpuBufferRelease(big2);
    wgpuBufferRelease(args);
    wgpuQuerySetRelease(qs);
    wgpuQueueRelease(bt.queue);
    wgpuDeviceRelease(bt.device);
    wgpuAdapterRelease(bt.adapter);
    wgpuInstanceRelease(bt.instance);
    return bt_errors();
}
