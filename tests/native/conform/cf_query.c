/* Occlusion, timestamp and pipeline statistics queries. */
#include "cf.h"
#include <unistd.h>

static uint64_t *resolve(WGPUCommandEncoder e, WGPUQuerySet q, uint32_t first, uint32_t n) {
    WGPUBuffer b = cf_buf(256 + n * 8, NULL);
    wgpuCommandEncoderResolveQuerySet(e, q, first, n, b, 256);
    bt_submit(&g, e);
    uint64_t *r = bt_read_buffer(&g, b, 256, n * 8);
    wgpuBufferRelease(b);
    return r;
}
static void show(const char *sub, const uint64_t *v, uint32_t n, bool exact) {
    char s[300];
    int k = 0;
    for (uint32_t i = 0; i < n; i++) k += snprintf(s + k, sizeof s - (size_t)k, "%s%llu", i ? " " : "", (unsigned long long)(exact ? v[i] : v[i] != 0));
    cf_out(sub, "%s", s);
}
static WGPUQuerySet query_set(WGPUQueryType t, uint32_t n) { return wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = t, .count = n}); }

static void occlusion(uint32_t samples) {
    samples = samples ? 4 : 1;
    cf_name("occlusion/x%u", samples);
    WGPUDepthStencilState ds = {.format = WGPUTextureFormat_Depth32Float, .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Less};
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = CF_QUAD_WGSL CF_QUAD_FS, .vb = &cf_quad_layout, .nvb = 1, .ds = &ds, .samples = samples});
    CfTarget t = cf_target(8, 8, WGPUTextureFormat_RGBA8Unorm, samples, WGPUTextureFormat_Depth32Float);
    WGPUQuerySet q = query_set(WGPUQueryType_Occlusion, 7);
    t.occlusion = q;
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    /* Out of order; 5 has nothing drawn, 2 is never begun. */
    static const struct { uint32_t i; CfQuad q; } D[] = {{3, {0, 0, 8, 4, 0.5f, {1}}}, {0, {0, 0, 8, 4, 0.7f, {1}}}, {6, {0, 0, 8, 8, 0.6f, {1}}}, {1, {2, 2, 3, 3, 0.1f, {1}}}, {4, {20, 20, 30, 30, 0.1f, {1}}}};
    for (int i = 0; i < 5; i++) {
        wgpuRenderPassEncoderBeginOcclusionQuery(rp, D[i].i);
        cf_quads(rp, &t, &D[i].q, 1);
        wgpuRenderPassEncoderEndOcclusionQuery(rp);
    }
    wgpuRenderPassEncoderBeginOcclusionQuery(rp, 5);
    wgpuRenderPassEncoderEndOcclusionQuery(rp);
    wgpuRenderPassEncoderEnd(rp);
    wgpuRenderPassEncoderRelease(rp);
    WGPUCommandEncoder e = t.enc;
    t.enc = NULL;
    uint64_t *r = resolve(e, q, 0, 7);
    show("any", r, 7, false);
    show("samples", r, 7, true);
    free(r);
    e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    r = resolve(e, q, 3, 2);
    show("later-part", r, 2, false);
    free(r);
    cf_out("getters", "%u of type %d", wgpuQuerySetGetCount(q), (int)wgpuQuerySetGetType(q));
    wgpuQuerySetRelease(q); wgpuRenderPipelineRelease(p);
    cf_target_free(&t);
}
/* The rest of a query set that was never written reads zero. */
static void unused(uint32_t i0) {
    (void)i0;
    WGPUQuerySet q = query_set(WGPUQueryType_Occlusion, 4);
    uint64_t *r = resolve(wgpuDeviceCreateCommandEncoder(g.device, NULL), q, 0, 4);
    show(NULL, r, 4, true);
    free(r);
    wgpuQuerySetRelease(q);
}
static WGPUComputePipeline busy(void) {
    WGPUShaderModule m = bt_shader(&g, "busy", "@group(0) @binding(0) var<storage, read_write> o: array<u32, 4096>;\n@compute @workgroup_size(64) fn main(@builtin(global_invocation_id) i: vec3u) { var x = i.x; for (var k = 0u; k < 2000u; k++) { x = x * 1664525u + 1013904223u; } o[i.x % 4096u] = x; }\n");
    WGPUComputePipeline p = bt_compute(&g, "busy", m, "main", NULL);
    wgpuShaderModuleRelease(m);
    return p;
}
static void timestamps(uint32_t n) {
    static const char *const NAME[] = {"compute-pass", "render-pass", "encoder", "inside-compute", "inside-render", "begin-only"};
    cf_name("timestamp/%s", NAME[n]);
    uint32_t need = n == 2 ? WGPUNativeFeature_TimestampQueryInsideEncoders : n == 3 || n == 4 ? WGPUNativeFeature_TimestampQueryInsidePasses : 0;
    if (!cf_has(WGPUFeatureName_TimestampQuery) || !cf_has(need)) { cf_out(NULL, "not supported"); return; }
    if (n == 2) alarm(4);                        /* never finishes on wgpu-native 29.0.1.1 */
    WGPUQuerySet q = query_set(WGPUQueryType_Timestamp, 4);
    WGPUComputePipeline p = busy();
    WGPUBuffer b = cf_buf(16384, NULL);
    WGPUBindGroupLayout l = wgpuComputePipelineGetBindGroupLayout(p, 0);
    WGPUBindGroup bg = cf_group(l, &(WGPUBindGroupEntry)CF_BIND_BUF(0, b), 1);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPUPassTimestampWrites w[2] = {{.querySet = q, .beginningOfPassWriteIndex = 0, .endOfPassWriteIndex = n == 5 ? WGPU_QUERY_SET_INDEX_UNDEFINED : 1}, {.querySet = q, .beginningOfPassWriteIndex = 2, .endOfPassWriteIndex = 3}};
    CfTarget t = cf_target(256, 256, WGPUTextureFormat_RGBA8Unorm, 1, 0);
    WGPURenderPipeline rp = cf_pipe((CfPipe){.wgsl = CF_QUAD_WGSL CF_QUAD_FS, .vb = &cf_quad_layout, .nvb = 1});
    CfQuad quad = {0, 0, 256, 256, 0.5f, {1, 1, 1, 1}};
    for (int i = 0; i < 2; i++) {
        uint32_t at = (uint32_t)i * 2;
        if (n == 1 || n == 4) {
            t.enc = e;
            t.timestamps = n == 1 ? &w[i] : NULL;
            WGPURenderPassEncoder r = cf_begin(&t);
            wgpuRenderPassEncoderSetPipeline(r, rp);
            if (n == 4) wgpuRenderPassEncoderWriteTimestamp(r, q, at);
            for (int k = 0; k < 20; k++) cf_quads(r, &t, &quad, 1);
            if (n == 4) wgpuRenderPassEncoderWriteTimestamp(r, q, at + 1);
            wgpuRenderPassEncoderEnd(r);
            wgpuRenderPassEncoderRelease(r);
        } else {
            if (n == 2) wgpuCommandEncoderWriteTimestamp(e, q, at);
            WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, &(WGPUComputePassDescriptor){.timestampWrites = n == 0 || n == 5 ? &w[i] : NULL});
            wgpuComputePassEncoderSetPipeline(c, p);
            wgpuComputePassEncoderSetBindGroup(c, 0, bg, 0, NULL);
            if (n == 3) wgpuComputePassEncoderWriteTimestamp(c, q, at);
            wgpuComputePassEncoderDispatchWorkgroups(c, 256, 1, 1);
            if (n == 3) wgpuComputePassEncoderWriteTimestamp(c, q, at + 1);
            wgpuComputePassEncoderEnd(c);
            wgpuComputePassEncoderRelease(c);
            if (n == 2) wgpuCommandEncoderWriteTimestamp(e, q, at + 1);
        }
    }
    t.enc = NULL;
    /* Resolved in a later submission: from the same command buffer Metal often gives wgpu-native zeros. */
    bt_submit(&g, e);
    bt_wait(&g);
    uint64_t *r = resolve(wgpuDeviceCreateCommandEncoder(g.device, NULL), q, 0, 4);
    float period = wgpuQueueGetTimestampPeriod(g.queue);
    bool later = r[0] <= r[2] && r[2] < r[3];
    if (n == 5) cf_out(NULL, "%s, unused index %s", r[0] && r[0] < r[2] ? "in order" : "OUT OF ORDER", r[1] ? "written" : "zero");
    else cf_out(NULL, "%s, %s", r[0] < r[1] && later ? "in order" : "OUT OF ORDER", (double)(r[3] - r[0]) * period < 1e9 && (double)(r[1] - r[0]) * period > 200 ? "believable" : "ABSURD");
    if (getenv("CF_VERBOSE")) fprintf(stderr, "%llu %llu %llu %llu, period %g\n", (unsigned long long)r[0], (unsigned long long)r[1], (unsigned long long)r[2], (unsigned long long)r[3], (double)period);
    free(r);
    wgpuRenderPipelineRelease(rp); cf_target_free(&t);
    wgpuBindGroupRelease(bg); wgpuBindGroupLayoutRelease(l); wgpuBufferRelease(b); wgpuComputePipelineRelease(p); wgpuQuerySetRelease(q);
}
static void statistics(uint32_t i0) {
    (void)i0;
    if (!cf_has(WGPUNativeFeature_PipelineStatisticsQuery)) { cf_out(NULL, "not supported"); return; }
    WGPUPipelineStatisticName names[] = {WGPUPipelineStatisticName_ComputeShaderInvocations};
    WGPUQuerySetDescriptorExtras x = {.chain = {.sType = (WGPUSType)WGPUSType_QuerySetDescriptorExtras}, .pipelineStatistics = names, .pipelineStatisticCount = 1};
    WGPUQuerySet q = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.nextInChain = &x.chain, .type = (WGPUQueryType)WGPUNativeQueryType_PipelineStatistics, .count = 1});
    cf_out("create", "%s", cf_errors());
    wgpuQuerySetRelease(q);
}
static const CfCheck CHECKS[] = {{"occlusion", occlusion, 2}, {"unused", unused, 0}, {"timestamp", timestamps, 6}, {"statistics", statistics, 0}};
CF_GROUP(cf_query, CHECKS, false);
