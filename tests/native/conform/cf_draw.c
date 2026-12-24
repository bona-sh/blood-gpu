/* Every way to draw and dispatch: direct, indexed, indirect, multi-draw and bundles, with what the
 * vertex shader saw for each vertex read back from the target. */
#include "cf.h"

typedef struct { const char *name; bool indexed; uint32_t count, instances, first; int32_t base; uint32_t first_instance; uint64_t vb_off, ib_off; WGPUIndexFormat fmt; } Draw;
static const Draw DRAWS[] = {
    {"plain", false, 3, 2, 0, 0, 0, 0, 0, 0}, {"first-vertex", false, 3, 1, 5, 0, 0, 0, 0, 0}, {"first-instance", false, 2, 2, 0, 0, 3, 0, 0, 0}, {"vertex-offset", false, 4, 1, 1, 0, 1, 16, 0, 0},
    {"nothing", false, 0, 1, 0, 0, 0, 0, 0, 0}, {"no-instances", false, 3, 0, 0, 0, 0, 0, 0, 0},
    {"indexed16", true, 3, 2, 0, 0, 0, 0, 0, WGPUIndexFormat_Uint16}, {"indexed32", true, 3, 1, 2, 0, 0, 0, 0, WGPUIndexFormat_Uint32}, {"index-offset", true, 4, 1, 1, 0, 0, 0, 4, WGPUIndexFormat_Uint16},
    {"base-vertex", true, 3, 1, 0, 6, 0, 0, 0, WGPUIndexFormat_Uint16}, {"negative-base", true, 2, 1, 4, -2, 0, 0, 0, WGPUIndexFormat_Uint32}, {"indexed-all", true, 3, 2, 1, 3, 4, 8, 4, WGPUIndexFormat_Uint16}};
enum { NDRAWS = sizeof DRAWS / sizeof DRAWS[0], W = 16, H = 8 };
static const uint32_t INDICES[8] = {4, 0, 2, 7, 5, 3, 6, 1};

typedef struct { WGPURenderPipeline p; WGPUBuffer v, i16, i32; } Kit;
static Kit kit_new(void) {
    WGPUVertexAttribute a = {.format = WGPUVertexFormat_Uint32, .shaderLocation = 0}, b = {.format = WGPUVertexFormat_Uint32, .shaderLocation = 1};
    WGPUVertexBufferLayout vb[2] = {{.stepMode = WGPUVertexStepMode_Vertex, .arrayStride = 4, .attributeCount = 1, .attributes = &a}, {.stepMode = WGPUVertexStepMode_Instance, .arrayStride = 4, .attributeCount = 1, .attributes = &b}};
    Kit k;
    k.p = cf_pipe((CfPipe){.wgsl =
        "struct V { @builtin(position) p: vec4f, @location(0) @interpolate(flat) c: vec4u }\n"
        "@vertex fn vs(@builtin(vertex_index) v: u32, @builtin(instance_index) i: u32, @location(0) a: u32, @location(1) b: u32) -> V {\n"
        "  return V(vec4f((f32(v) + 0.5) / 8.0 - 1.0, 1.0 - (f32(i) + 0.5) / 4.0, 0.0, 1.0), vec4u(v + 1u, i, a, b)); }\n"
        "@fragment fn fs(v: V) -> @location(0) vec4u { return v.c; }\n", .color = {WGPUTextureFormat_RGBA32Uint}, .topology = WGPUPrimitiveTopology_PointList, .vb = vb, .nvb = 2});
    uint32_t v[32];
    uint16_t s[8];
    for (uint32_t i = 0; i < 32; i++) v[i] = 100 + i;
    for (int i = 0; i < 8; i++) s[i] = (uint16_t)INDICES[i];
    k.v = cf_buf(sizeof v, v);
    k.i16 = cf_buf(sizeof s, s);
    k.i32 = cf_buf(sizeof INDICES, INDICES);
    return k;
}
static void kit_free(Kit *k) { wgpuRenderPipelineRelease(k->p); wgpuBufferRelease(k->v); wgpuBufferRelease(k->i16); wgpuBufferRelease(k->i32); }
/* Lists what each vertex saw: vertex_index, instance_index, per-vertex value, per-instance value. */
static void show(const char *sub, CfTarget *t) {
    uint32_t *px = (uint32_t *)cf_pixels(t, 16);
    char s[1500];
    int n = 0;
    s[0] = 0;
    for (int i = 0; i < W * H; i++) {
        uint32_t *p = px + i * 4;
        if (p[0]) n += snprintf(s + n, sizeof s - (size_t)n, "%sv%u i%u %u %u", n ? ", " : "", p[0] - 1, p[1], p[2], p[3]);
        if (p[0] && (p[0] - 1 != (uint32_t)(i % W) || p[1] != (uint32_t)(i / W))) n += snprintf(s + n, sizeof s - (size_t)n, " MISPLACED");
        if (n > 1300) break;
    }
    cf_out(sub, "%s", n ? s : "nothing drawn");
    free(px);
}
/* The same calls exist on the pass and on the bundle encoder. */
#define SETUP(NAME, E, K, D) do { \
    NAME##SetPipeline(E, (K)->p); \
    NAME##SetVertexBuffer(E, 0, (K)->v, (D)->vb_off, WGPU_WHOLE_SIZE); \
    NAME##SetVertexBuffer(E, 1, (K)->v, 64, 64); \
    if ((D)->indexed) NAME##SetIndexBuffer(E, (D)->fmt == WGPUIndexFormat_Uint16 ? (K)->i16 : (K)->i32, (D)->fmt, (D)->ib_off, WGPU_WHOLE_SIZE); \
} while (0)
#define ISSUE(NAME, E, D, ARGS, OFF) do { \
    if (ARGS) { if ((D)->indexed) NAME##DrawIndexedIndirect(E, ARGS, OFF); else NAME##DrawIndirect(E, ARGS, OFF); } \
    else if ((D)->indexed) NAME##DrawIndexed(E, (D)->count, (D)->instances, (D)->first, (D)->base, (D)->first_instance); \
    else NAME##Draw(E, (D)->count, (D)->instances, (D)->first, (D)->first_instance); \
} while (0)
static size_t args_of(const Draw *d, uint32_t *a) {
    a[0] = d->count; a[1] = d->instances; a[2] = d->first;
    if (d->indexed) { a[3] = (uint32_t)d->base; a[4] = d->first_instance; return 5; }
    a[3] = d->first_instance;
    return 4;
}
static WGPURenderBundleEncoder bundle_encoder(void) {
    WGPUTextureFormat f = WGPUTextureFormat_RGBA32Uint;
    return wgpuDeviceCreateRenderBundleEncoder(g.device, &(WGPURenderBundleEncoderDescriptor){.colorFormatCount = 1, .colorFormats = &f, .sampleCount = 1});
}
static void draw_way(uint32_t n, bool indirect, bool bundle) {
    const Draw *d = &DRAWS[n];
    cf_name("%s%s/%s", bundle ? "bundle" : "pass", indirect ? "-indirect" : "", d->name);
    Kit k = kit_new();
    CfTarget t = cf_target(W, H, WGPUTextureFormat_RGBA32Uint, 1, 0);
    WGPUBuffer args = NULL;
    if (indirect) { uint32_t a[9] = {99, 99, 99}; args_of(d, a + 3); args = cf_buf(36, a); }
    WGPURenderBundle b = NULL;
    if (bundle) {
        WGPURenderBundleEncoder e = bundle_encoder();
        SETUP(wgpuRenderBundleEncoder, e, &k, d);
        ISSUE(wgpuRenderBundleEncoder, e, d, args, 12);
        b = wgpuRenderBundleEncoderFinish(e, NULL);
        wgpuRenderBundleEncoderRelease(e);
    }
    WGPURenderPassEncoder p = cf_begin(&t);
    if (bundle) wgpuRenderPassEncoderExecuteBundles(p, 1, &b);
    else { SETUP(wgpuRenderPassEncoder, p, &k, d); ISSUE(wgpuRenderPassEncoder, p, d, args, 12); }
    cf_end(&t, p);
    show(NULL, &t);
    if (b) wgpuRenderBundleRelease(b);
    if (args) wgpuBufferRelease(args);
    cf_target_free(&t);
    kit_free(&k);
}
static void pass(uint32_t n) { draw_way(n, false, false); }
static void pass_indirect(uint32_t n) { draw_way(n, true, false); }
static void bundle(uint32_t n) { draw_way(n, false, true); }
static void bundle_indirect(uint32_t n) { draw_way(n, true, true); }

static void multi(uint32_t n) {
    static const char *const NAME[] = {"draw", "indexed", "draw-count", "indexed-count", "count-zero", "count-over-max"};
    cf_name("multi/%s", NAME[n]);
    bool indexed = n == 1 || n == 3, counted = n >= 2;
    if (counted && !cf_has(WGPUNativeFeature_MultiDrawIndirectCount)) { cf_out(NULL, "not supported"); return; }
    Kit k = kit_new();
    CfTarget t = cf_target(W, H, WGPUTextureFormat_RGBA32Uint, 1, 0);
    uint32_t a[40] = {0};
    size_t at = 2;
    const Draw D[3] = {{"", indexed, 2, 1, 0, 0, 0, 0, 0, WGPUIndexFormat_Uint32}, {"", indexed, 3, 2, 1, 1, 2, 0, 0, 0}, {"", indexed, 1, 1, 6, 0, 6, 0, 0, 0}};
    for (int i = 0; i < 3; i++) at += args_of(&D[i], a + at);
    const uint32_t counts[3] = {9, n == 4 ? 0 : n == 5 ? 50 : 2, 9};
    WGPUBuffer args = cf_buf(sizeof a, a), count = cf_buf(sizeof counts, counts);
    WGPURenderPassEncoder p = cf_begin(&t);
    SETUP(wgpuRenderPassEncoder, p, &k, &D[0]);
    if (n == 0) wgpuRenderPassEncoderMultiDrawIndirect(p, args, 8, 3);
    else if (n == 1) wgpuRenderPassEncoderMultiDrawIndexedIndirect(p, args, 8, 3);
    else if (n == 3) wgpuRenderPassEncoderMultiDrawIndexedIndirectCount(p, args, 8, count, 4, 3);
    else wgpuRenderPassEncoderMultiDrawIndirectCount(p, args, 8, count, 4, 3);
    cf_end(&t, p);
    show(NULL, &t);
    wgpuBufferRelease(args); wgpuBufferRelease(count);
    cf_target_free(&t);
    kit_free(&k);
}

/* Arguments written by a compute pass in the same command buffer, then used by a draw and a dispatch. */
static void gpu_args(uint32_t i0) {
    (void)i0;
    Kit k = kit_new();
    WGPUBuffer args = cf_buf(32, NULL), out = cf_buf(16, NULL);
    WGPUShaderModule m = bt_shader(&g, "args", "@group(0) @binding(0) var<storage, read_write> a: array<u32, 8>;\n@compute @workgroup_size(1) fn main() { a[0] = 2; a[1] = 3; a[2] = 4; a[3] = 1; a[4] = 3; a[5] = 2; a[6] = 1; }\n"),
        m2 = bt_shader(&g, "count", "@group(0) @binding(0) var<storage, read_write> o: array<atomic<u32>, 4>;\n@compute @workgroup_size(2) fn main(@builtin(num_workgroups) n: vec3u) { atomicAdd(&o[0], 1u); atomicStore(&o[1], n.x); atomicStore(&o[2], n.y); atomicStore(&o[3], n.z); }\n");
    WGPUComputePipeline p1 = bt_compute(&g, "args", m, "main", NULL), p2 = bt_compute(&g, "count", m2, "main", NULL);
    WGPUBindGroupLayout l1 = wgpuComputePipelineGetBindGroupLayout(p1, 0), l2 = wgpuComputePipelineGetBindGroupLayout(p2, 0);
    WGPUBindGroup b1 = cf_group(l1, &(WGPUBindGroupEntry)CF_BIND_BUF(0, args), 1), b2 = cf_group(l2, &(WGPUBindGroupEntry)CF_BIND_BUF(0, out), 1);
    CfTarget t = cf_target(W, H, WGPUTextureFormat_RGBA32Uint, 1, 0);
    t.enc = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(t.enc, NULL);
    wgpuComputePassEncoderSetPipeline(c, p1);
    wgpuComputePassEncoderSetBindGroup(c, 0, b1, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(c, 1, 1, 1);
    wgpuComputePassEncoderSetPipeline(c, p2);
    wgpuComputePassEncoderSetBindGroup(c, 0, b2, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroupsIndirect(c, args, 16);
    wgpuComputePassEncoderEnd(c);
    wgpuComputePassEncoderRelease(c);
    WGPURenderPassEncoder p = cf_begin(&t);
    SETUP(wgpuRenderPassEncoder, p, &k, &DRAWS[0]);
    wgpuRenderPassEncoderDrawIndirect(p, args, 0);
    cf_end(&t, p);
    show("draw", &t);
    uint32_t *o = bt_read_buffer(&g, out, 0, 16);
    cf_out("dispatch", "%u runs, %ux%ux%u groups", o[0], o[1], o[2], o[3]);
    free(o);
    cf_target_free(&t);
    wgpuBindGroupRelease(b1); wgpuBindGroupRelease(b2); wgpuBindGroupLayoutRelease(l1); wgpuBindGroupLayoutRelease(l2); wgpuComputePipelineRelease(p1); wgpuComputePipelineRelease(p2);
    wgpuShaderModuleRelease(m); wgpuShaderModuleRelease(m2); wgpuBufferRelease(args); wgpuBufferRelease(out);
    kit_free(&k);
}
static void dispatch_indirect(uint32_t n) {
    static const struct { const char *name; uint32_t a[3]; } C[] = {{"some", {3, 2, 2}}, {"zero", {3, 0, 2}}, {"over-limit", {70000, 1, 1}}, {"at-limit", {65535, 1, 1}}};
    cf_name("dispatch-indirect/%s", C[n].name);
    uint32_t a[4] = {7, C[n].a[0], C[n].a[1], C[n].a[2]};
    WGPUBuffer args = cf_buf(16, a), out = cf_buf(16, NULL);
    WGPUShaderModule m = bt_shader(&g, "count", "@group(0) @binding(0) var<storage, read_write> o: array<atomic<u32>, 4>;\n@compute @workgroup_size(1) fn main(@builtin(num_workgroups) n: vec3u) { atomicAdd(&o[0], 1u); atomicStore(&o[1], n.x); atomicStore(&o[2], n.y); atomicStore(&o[3], n.z); }\n");
    WGPUComputePipeline p = bt_compute(&g, "count", m, "main", NULL);
    WGPUBindGroupLayout l = wgpuComputePipelineGetBindGroupLayout(p, 0);
    WGPUBindGroup b = cf_group(l, &(WGPUBindGroupEntry)CF_BIND_BUF(0, out), 1);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
    wgpuComputePassEncoderSetPipeline(c, p);
    wgpuComputePassEncoderSetBindGroup(c, 0, b, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroupsIndirect(c, args, 4);
    wgpuComputePassEncoderEnd(c);
    wgpuComputePassEncoderRelease(c);
    bt_submit(&g, e);
    uint32_t *o = bt_read_buffer(&g, out, 0, 16);
    cf_out(NULL, "%u runs, %ux%ux%u groups", o[0], o[1], o[2], o[3]);
    free(o);
    wgpuBindGroupRelease(b); wgpuBindGroupLayoutRelease(l); wgpuComputePipelineRelease(p); wgpuShaderModuleRelease(m); wgpuBufferRelease(args); wgpuBufferRelease(out);
}
/* Vertices or indices past the end of what is bound, given by the GPU: must not read outside. */
static void indirect_out_of_range(uint32_t n) {
    static const char *const NAME[] = {"vertices", "instances", "indices"};
    cf_name("indirect-out-of-range/%s", NAME[n]);
    Kit k = kit_new();
    CfTarget t = cf_target(W, H, WGPUTextureFormat_RGBA32Uint, 1, 0);
    uint32_t a[3][5] = {{40, 1, 0, 0, 0}, {2, 30, 0, 0, 0}, {20, 1, 0, 0, 0}};
    WGPUBuffer args = cf_buf(20, a[n]);
    WGPURenderPassEncoder p = cf_begin(&t);
    const Draw *d = &DRAWS[n == 2 ? 7 : 0];
    SETUP(wgpuRenderPassEncoder, p, &k, d);
    ISSUE(wgpuRenderPassEncoder, p, d, args, 0);
    cf_end(&t, p);
    show(NULL, &t);
    wgpuBufferRelease(args);
    cf_target_free(&t);
    kit_free(&k);
}

/* 384 sets of arguments written on the GPU just before they are used, inside a debug group that spans it all. The first
 * 256 are out of range and draw nothing; so is every seventh of the others. */
static void gpu_args_many(uint32_t n) {
    static const char *const NAME[] = {"compute", "copy", "bundle", "multi", "rewritten"};
    cf_name("gpu-args-many/%s", NAME[n]);
    enum { SETS = 384 };
    Kit k = kit_new();
    uint32_t *a = calloc(SETS, 16);
    for (uint32_t i = 0; i < SETS; i++) { uint32_t *x = a + i * 4; x[0] = 1; x[1] = 1; x[2] = i < 256 || i % 7 == 0 ? 32 : i % 16; x[3] = i / 16 % 8; }
    WGPUBuffer from = cf_buf(SETS * 16, a), args = cf_buf(SETS * 16, NULL);
    free(a);
    CfTarget t = cf_target(W, H, WGPUTextureFormat_RGBA32Uint, 1, 0);
    t.enc = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    wgpuCommandEncoderPushDebugGroup(t.enc, bt_sv("outside"));
    if (n == 1) wgpuCommandEncoderCopyBufferToBuffer(t.enc, from, 0, args, 0, SETS * 16);
    else {
        WGPUShaderModule m = bt_shader(&g, "args", "@group(0) @binding(0) var<storage> a: array<vec4u>;\n@group(0) @binding(1) var<storage, read_write> o: array<vec4u>;\n@compute @workgroup_size(64) fn main(@builtin(global_invocation_id) i: vec3u) { o[i.x] = a[i.x]; }\n");
        WGPUComputePipeline p = bt_compute(&g, "args", m, "main", NULL);
        WGPUBindGroupLayout l = wgpuComputePipelineGetBindGroupLayout(p, 0);
        WGPUBindGroup b = cf_group(l, (WGPUBindGroupEntry[]){CF_BIND_BUF(0, from), CF_BIND_BUF(1, args)}, 2);
        WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(t.enc, NULL);
        wgpuComputePassEncoderSetPipeline(c, p);
        wgpuComputePassEncoderSetBindGroup(c, 0, b, 0, NULL);
        wgpuComputePassEncoderDispatchWorkgroups(c, SETS / 64, 1, 1);
        wgpuComputePassEncoderEnd(c);
        wgpuComputePassEncoderRelease(c);
        wgpuBindGroupRelease(b); wgpuBindGroupLayoutRelease(l); wgpuComputePipelineRelease(p); wgpuShaderModuleRelease(m);
    }
    WGPURenderBundle b = NULL;
    if (n == 2) {
        WGPURenderBundleEncoder e = bundle_encoder();
        SETUP(wgpuRenderBundleEncoder, e, &k, &DRAWS[0]);
        for (uint32_t i = 0; i < SETS; i++) wgpuRenderBundleEncoderDrawIndirect(e, args, i * 16);
        b = wgpuRenderBundleEncoderFinish(e, NULL);
        wgpuRenderBundleEncoderRelease(e);
    }
    for (uint32_t pass = 0; pass < (n == 4 ? 2 : 1); pass++) {
        if (pass) { /* the first pass must have used what was there before this */
            wgpuCommandEncoderClearBuffer(t.enc, args, 0, 320 * 16);
            t.load = WGPULoadOp_Load;
        }
        WGPURenderPassEncoder p = cf_begin(&t);
        SETUP(wgpuRenderPassEncoder, p, &k, &DRAWS[0]);
        if (b) wgpuRenderPassEncoderExecuteBundles(p, 1, &b);
        else if (n == 3) wgpuRenderPassEncoderMultiDrawIndirect(p, args, 0, SETS);
        else for (uint32_t i = n == 4 && !pass ? 0 : n == 4 ? 300 : 0; i < (n == 4 && !pass ? 288 : SETS); i++) wgpuRenderPassEncoderDrawIndirect(p, args, i * 16);
        wgpuRenderPassEncoderEnd(p);
        wgpuRenderPassEncoderRelease(p);
    }
    wgpuCommandEncoderPopDebugGroup(t.enc);
    bt_submit(&g, t.enc);
    t.enc = NULL;
    show(NULL, &t);
    if (b) wgpuRenderBundleRelease(b);
    wgpuBufferRelease(from); wgpuBufferRelease(args);
    cf_target_free(&t);
    kit_free(&k);
}
/* A first instance in indirect arguments needs a feature: without it such a draw does nothing. */
static void first_instance_without_feature(uint32_t n) {
    static const char *const NAME[] = {"zero", "three"};
    cf_name("indirect-first-instance-not-enabled/%s", NAME[n]);
    Bt all = g;
    g.device = cf_open_device(false);
    g.queue = wgpuDeviceGetQueue(g.device);
    Kit k = kit_new();
    CfTarget t = cf_target(W, H, WGPUTextureFormat_RGBA32Uint, 1, 0);
    WGPUBuffer args = cf_buf(16, (uint32_t[]){3, 2, 1, n * 3});
    WGPURenderPassEncoder p = cf_begin(&t);
    SETUP(wgpuRenderPassEncoder, p, &k, &DRAWS[0]);
    wgpuRenderPassEncoderDrawIndirect(p, args, 0);
    cf_end(&t, p);
    show(NULL, &t);
    wgpuBufferRelease(args);
    cf_target_free(&t);
    kit_free(&k);
    wgpuQueueRelease(g.queue); wgpuDeviceRelease(g.device);
    g = all;
}
static void got_adapter(WGPURequestAdapterStatus s, WGPUAdapter a, WGPUStringView m, void *u1, void *u2) { (void)s; (void)m; (void)u2; *(WGPUAdapter *)u1 = a; }
/* An instance that doesn't check indirect arguments still draws and dispatches with good ones. */
static void unchecked(uint32_t n) {
    cf_name("indirect-unchecked/%s", DRAWS[n].name);
    Bt checked = g;
    WGPUInstanceExtras x = {.chain = {.sType = (WGPUSType)WGPUSType_InstanceExtras}, .backends = WGPUInstanceBackend_Metal, .flags = WGPUInstanceFlag_Empty};
    g.instance = wgpuCreateInstance(&(WGPUInstanceDescriptor){.nextInChain = &x.chain});
    wgpuInstanceRequestAdapter(g.instance, NULL, (WGPURequestAdapterCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous, .callback = got_adapter, .userdata1 = &g.adapter});
    wgpuInstanceProcessEvents(g.instance);
    g.device = cf_open_device(true);
    g.queue = wgpuDeviceGetQueue(g.device);
    const Draw *d = &DRAWS[n];
    Kit k = kit_new();
    CfTarget t = cf_target(W, H, WGPUTextureFormat_RGBA32Uint, 1, 0);
    uint32_t a[5] = {0};
    args_of(d, a);
    WGPUBuffer args = cf_buf(20, a);
    WGPURenderPassEncoder p = cf_begin(&t);
    SETUP(wgpuRenderPassEncoder, p, &k, d);
    ISSUE(wgpuRenderPassEncoder, p, d, args, 0);
    cf_end(&t, p);
    show(NULL, &t);
    wgpuBufferRelease(args);
    cf_target_free(&t);
    kit_free(&k);
    wgpuQueueRelease(g.queue); wgpuDeviceRelease(g.device); wgpuAdapterRelease(g.adapter); wgpuInstanceRelease(g.instance);
    g = checked;
}

/* Several bundles in one call, one of them twice, between draws of the pass itself, in two passes. */
static void bundle_mix(uint32_t i0) {
    (void)i0;
    Kit k = kit_new();
    WGPURenderBundle b[2];
    static const Draw D[3] = {{"", false, 2, 1, 0, 0, 0, 0, 0, 0}, {"", true, 2, 1, 3, 0, 2, 0, 0, WGPUIndexFormat_Uint32}, {"", false, 3, 1, 8, 0, 5, 0, 0, 0}};
    for (int i = 0; i < 2; i++) {
        WGPURenderBundleEncoder e = bundle_encoder();
        wgpuRenderBundleEncoderPushDebugGroup(e, bt_sv("a"));
        SETUP(wgpuRenderBundleEncoder, e, &k, &D[i]);
        ISSUE(wgpuRenderBundleEncoder, e, &D[i], (WGPUBuffer)NULL, 0);
        wgpuRenderBundleEncoderInsertDebugMarker(e, bt_sv("b"));
        wgpuRenderBundleEncoderPopDebugGroup(e);
        b[i] = wgpuRenderBundleEncoderFinish(e, &(WGPURenderBundleDescriptor){.label = bt_sv("bundle")});
        wgpuRenderBundleEncoderRelease(e);
    }
    CfTarget t = cf_target(W, H, WGPUTextureFormat_RGBA32Uint, 1, 0);
    for (int i = 0; i < 2; i++) {
        WGPURenderPassEncoder p = cf_begin(&t);
        if (i == 0) {
            wgpuRenderPassEncoderExecuteBundles(p, 0, NULL);
            wgpuRenderPassEncoderSetScissorRect(p, 0, 0, 7, H);           /* kept through the bundle */
            wgpuRenderPassEncoderExecuteBundles(p, 1, &b[1]);
            SETUP(wgpuRenderPassEncoder, p, &k, &D[2]);
            wgpuRenderPassEncoderSetScissorRect(p, 0, 0, 10, H);
            ISSUE(wgpuRenderPassEncoder, p, &D[2], (WGPUBuffer)NULL, 0);
            wgpuRenderPassEncoderExecuteBundles(p, 1, &b[0]);
        } else wgpuRenderPassEncoderExecuteBundles(p, 3, (WGPURenderBundle[]){b[0], b[1], b[0]});
        cf_end(&t, p);
        show(i ? "second-pass" : "first-pass", &t);
    }
    for (int i = 0; i < 2; i++) wgpuRenderBundleRelease(b[i]);
    cf_target_free(&t);
    kit_free(&k);
}
/* Bind groups with dynamic offsets, and immediates, inside a bundle. */
static void bundle_bindings(uint32_t i0) {
    (void)i0;
    bool imm = cf_has(WGPUNativeFeature_Immediates);
    WGPUBindGroupLayout l = wgpuDeviceCreateBindGroupLayout(g.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 1, .entries = &(WGPUBindGroupLayoutEntry){.binding = 0, .visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment, .buffer = {.type = WGPUBufferBindingType_Uniform, .hasDynamicOffset = true}}});
    WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(g.device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = 1, .bindGroupLayouts = &l, .immediateSize = imm ? 16 : 0});
    char src[900];
    snprintf(src, sizeof src, "struct U { x: f32, c: f32 }\n@group(0) @binding(0) var<uniform> u: U;\n%s@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(u.x + f32(i / 2u) * 0.5, f32(i %% 2u) * 2.0 - 1.0, 0.0, 1.0); }\n"
             "@fragment fn fs() -> @location(0) vec4f { return vec4f(u.c, %s, 0.0, 1.0); }\n", imm ? "var<immediate> k: vec4f;\n" : "", imm ? "k.y" : "1.0");
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = src, .topology = WGPUPrimitiveTopology_TriangleStrip, .layout = pl});
    float u[4][64] = {{0}};
    for (int i = 0; i < 4; i++) { u[i][0] = (float)i * 0.5f - 1; u[i][1] = (float)(i + 1) / 5; }
    WGPUBuffer b = cf_buf(sizeof u, u);
    WGPUBindGroup bg = cf_group(l, &(WGPUBindGroupEntry){.binding = 0, .buffer = b, .size = 8}, 1);
    WGPUTextureFormat f = WGPUTextureFormat_RGBA8Unorm;
    WGPURenderBundleEncoder e = wgpuDeviceCreateRenderBundleEncoder(g.device, &(WGPURenderBundleEncoderDescriptor){.colorFormatCount = 1, .colorFormats = &f, .sampleCount = 1});
    wgpuRenderBundleEncoderSetPipeline(e, p);
    for (uint32_t i = 0; i < 4; i++) {
        uint32_t off = (3 - i) * 256;
        float k[4] = {0, (float)i / 5, 0, 0};
        wgpuRenderBundleEncoderSetBindGroup(e, 0, bg, 1, &off);
        if (imm) wgpuRenderBundleEncoderSetImmediates(e, 0, k, 16);
        wgpuRenderBundleEncoderDraw(e, 4, 1, 0, 0);
    }
    WGPURenderBundle rb = wgpuRenderBundleEncoderFinish(e, NULL);
    wgpuRenderBundleEncoderRelease(e);
    CfTarget t = cf_target(4, 1, f, 1, 0);
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderExecuteBundles(rp, 1, &rb);
    cf_end(&t, rp);
    uint8_t *px = cf_pixels(&t, 4);
    cf_hex(NULL, px, 16);
    free(px);
    cf_target_free(&t);
    wgpuRenderBundleRelease(rb); wgpuBindGroupRelease(bg); wgpuBufferRelease(b); wgpuRenderPipelineRelease(p); wgpuPipelineLayoutRelease(pl); wgpuBindGroupLayoutRelease(l);
}
/* A thousand small draws with their own dynamic offset, each adding one to its pixel. */
static void many(uint32_t i0) {
    (void)i0;
    WGPUBlendState add = {.color = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_One, .dstFactor = WGPUBlendFactor_One}, .alpha = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_One, .dstFactor = WGPUBlendFactor_One}};
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = CF_QUAD_WGSL CF_QUAD_FS, .vb = &cf_quad_layout, .nvb = 1, .blend = &add});
    CfTarget t = cf_target(8, 8, WGPUTextureFormat_RGBA8Unorm, 1, 0);
    float q[64][9] = {{0}};
    for (int i = 0; i < 64; i++) {
        float x = (float)(i % 8), y = (float)(i / 8);
        float v[9] = {x / 4 - 1, 1 - y / 4, (x + 1) / 4 - 1, 1 - (y + 1) / 4, 0, 1 / 255.f, 0, 0, 0};
        memcpy(q[i], v, sizeof v);
    }
    WGPUBuffer b = cf_buf(sizeof q, q);
    WGPURenderPassEncoder rp = cf_begin(&t);
    for (uint32_t i = 0; i < 3000; i++) {
        uint32_t at = i * 7 % 64;
        wgpuRenderPassEncoderSetPipeline(rp, p);
        wgpuRenderPassEncoderSetVertexBuffer(rp, 0, b, at * sizeof q[0], sizeof q[0]);
        wgpuRenderPassEncoderDraw(rp, 6, 1, 0, 0);
    }
    cf_end(&t, rp);
    uint8_t *px = cf_pixels(&t, 4), want[256] = {0};
    for (uint32_t i = 0; i < 3000; i++) want[(i * 7 % 64) * 4]++;
    cf_expect(NULL, px, want, 256);
    free(px);
    wgpuBufferRelease(b); wgpuRenderPipelineRelease(p);
    cf_target_free(&t);
}
static const CfCheck CHECKS[] = {{"pass", pass, NDRAWS}, {"pass-indirect", pass_indirect, NDRAWS}, {"bundle", bundle, NDRAWS}, {"bundle-indirect", bundle_indirect, NDRAWS}, {"multi", multi, 6}, {"gpu-args", gpu_args, 0},
                                 {"dispatch-indirect", dispatch_indirect, 4}, {"indirect-out-of-range", indirect_out_of_range, 3}, {"gpu-args-many", gpu_args_many, 5},
                                 {"indirect-first-instance-not-enabled", first_instance_without_feature, 2}, {"indirect-unchecked", unchecked, NDRAWS}, {"bundle-mix", bundle_mix, 0}, {"bundle-bindings", bundle_bindings, 0}, {"many", many, 0}};
CF_GROUP(cf_draw, CHECKS, false);
