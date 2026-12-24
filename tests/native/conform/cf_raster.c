/* Fixed-function rasterization: blending, write masks, topologies, culling, viewport, scissor,
 * multisampling, several targets, load and store operations. */
#include "cf.h"

#define F16 WGPUTextureFormat_RGBA16Float
static const char *const FACTORS[] = {"", "zero", "one", "src", "one-minus-src", "src-alpha", "one-minus-src-alpha", "dst", "one-minus-dst", "dst-alpha", "one-minus-dst-alpha",
                                      "src-alpha-saturated", "constant", "one-minus-constant", "src1", "one-minus-src1", "src1-alpha", "one-minus-src1-alpha"};
static const char *const OPS[] = {"", "add", "subtract", "reverse-subtract", "min", "max"};
static const float SRC[4] = {0.8f, 0.3f, 0.1f, 0.6f}, SRC1[4] = {0.2f, 0.9f, 0.4f, 0.7f}, DST[4] = {0.25f, 0.5f, 0.75f, 0.35f}, CST[4] = {0.45f, 0.15f, 0.95f, 0.55f};
static const char *const DUAL_WGSL =
    "enable dual_source_blending;\nstruct O { @location(0) @blend_src(0) a: vec4f, @location(0) @blend_src(1) b: vec4f }\n"
    "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(f32(i / 2u) * 4.0 - 1.0, f32(i % 2u) * 4.0 - 1.0, 0.0, 1.0); }\n"
    "@fragment fn fs() -> O { return O(vec4f(0.8, 0.3, 0.1, 0.6), vec4f(0.2, 0.9, 0.4, 0.7)); }\n";
static const char *const ONE_WGSL =
    "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(f32(i / 2u) * 4.0 - 1.0, f32(i % 2u) * 4.0 - 1.0, 0.0, 1.0); }\n"
    "@fragment fn fs() -> @location(0) vec4f { return vec4f(0.8, 0.3, 0.1, 0.6); }\n";

static float factor(int f, int c) {
    switch (f) {
    case 1: return 0; case 2: return 1; case 3: return SRC[c]; case 4: return 1 - SRC[c]; case 5: return SRC[3]; case 6: return 1 - SRC[3];
    case 7: return DST[c]; case 8: return 1 - DST[c]; case 9: return DST[3]; case 10: return 1 - DST[3];
    case 11: return c == 3 ? 1 : fminf(SRC[3], 1 - DST[3]);
    case 12: return CST[c]; case 13: return 1 - CST[c]; case 14: return SRC1[c]; case 15: return 1 - SRC1[c]; case 16: return SRC1[3]; default: return 1 - SRC1[3];
    }
}
static float combine(int op, float s, float d) { return op == 1 ? s + d : op == 2 ? s - d : op == 3 ? d - s : op == 4 ? fminf(s, d) : fmaxf(s, d); }

static void blend_draw(CfTarget *t, const char *wgsl, WGPUBlendState bs, float out[4]) {
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = wgsl, .color = {t->format}, .blend = &bs});
    t->clear = (WGPUColor){DST[0], DST[1], DST[2], DST[3]};
    WGPURenderPassEncoder rp = cf_begin(t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderSetBlendConstant(rp, &(WGPUColor){CST[0], CST[1], CST[2], CST[3]});
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
    cf_end(t, rp);
    uint16_t *px = (uint16_t *)cf_pixels(t, 8);
    for (int i = 0; i < 4; i++) out[i] = cf_half(px[i]);
    free(px);
    wgpuRenderPipelineRelease(p);
}
/* One source factor against every destination factor; alpha uses the pair the other way round. */
static void blend_factor(uint32_t n) {
    int s = (int)n + 1;
    cf_name("blend/%s", FACTORS[s]);
    bool dual = cf_has(WGPUFeatureName_DualSourceBlending);
    if (s > 13 && !dual) { cf_out(NULL, "no dual source blending"); return; }
    CfTarget t = cf_target(1, 1, F16, 1, 0);
    for (int d = 1; d <= (dual ? 17 : 13); d++) {
        float got[4], want[4];
        for (int c = 0; c < 4; c++) want[c] = c < 3 ? SRC[c] * factor(s, c) + DST[c] * factor(d, c) : SRC[3] * factor(d, 3) + DST[3] * factor(s, 3);
        blend_draw(&t, s > 13 || d > 13 ? DUAL_WGSL : ONE_WGSL, (WGPUBlendState){{WGPUBlendOperation_Add, (WGPUBlendFactor)s, (WGPUBlendFactor)d}, {WGPUBlendOperation_Add, (WGPUBlendFactor)d, (WGPUBlendFactor)s}}, got);
        cf_near(FACTORS[d], got, want, 4, 2e-3f);
    }
    cf_target_free(&t);
}
static void blend_op(uint32_t n) {
    int o = (int)n + 1;
    cf_name("blend-op/%s", OPS[o]);
    CfTarget t = cf_target(1, 1, F16, 1, 0);
    float got[4], want[4];
    int s = o > 3 ? 2 : 5, d = o > 3 ? 2 : 12, o2 = o % 5 + 1, s2 = o2 > 3 ? 2 : 5, d2 = o2 > 3 ? 2 : 12;
    for (int c = 0; c < 4; c++) want[c] = c < 3 ? combine(o, SRC[c] * factor(s, c), DST[c] * factor(d, c)) : combine(o2, SRC[3] * factor(s2, 3), DST[3] * factor(d2, 3));
    blend_draw(&t, ONE_WGSL, (WGPUBlendState){{(WGPUBlendOperation)o, (WGPUBlendFactor)s, (WGPUBlendFactor)d}, {(WGPUBlendOperation)o2, (WGPUBlendFactor)s2, (WGPUBlendFactor)d2}}, got);
    cf_near(NULL, got, want, 4, 2e-3f);
    /* Zeroed blend components mean add, one, zero. */
    if (!n) { blend_draw(&t, ONE_WGSL, (WGPUBlendState){0}, got); cf_floats("undefined-fields", got, 4); }
    cf_target_free(&t);
}
static void write_mask(uint32_t n) {
    cf_name("write-mask/%u", n);
    CfTarget t = cf_target(1, 1, WGPUTextureFormat_RGBA8Unorm, 1, 0);
    t.clear = (WGPUColor){0.2, 0.2, 0.2, 0.2};
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = ONE_WGSL, .mask = n, .mask_none = !n});
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
    cf_end(&t, rp);
    uint8_t *px = cf_pixels(&t, 4), want[4];
    for (int c = 0; c < 4; c++) want[c] = (uint8_t)lroundf(255 * (n >> c & 1 ? SRC[c] : 0.2f));
    cf_expect(NULL, px, want, 4);
    free(px);
    cf_target_free(&t);
    wgpuRenderPipelineRelease(p);
}

/* A coverage picture as text: '.' untouched, otherwise a digit from the red channel. */
static void picture(const char *sub, CfTarget *t) {
    uint8_t *px = cf_pixels(t, 4);
    char s[1200];
    uint32_t n = 0;
    for (uint32_t y = 0; y < t->h; y++) {
        for (uint32_t x = 0; x < t->w; x++) { uint8_t r = px[(y * t->w + x) * 4]; s[n++] = r ? "0123456789abcdefg"[(r + 8) / 16] : '.'; }
        s[n++] = y + 1 < t->h ? '|' : 0;
    }
    cf_out(sub, "%s", s);
    free(px);
}
static const char *const PTS_WGSL =
    "struct V { @builtin(position) p: vec4f, @location(0) @interpolate(flat) c: f32 }\n"
    "@vertex fn vs(@builtin(vertex_index) i: u32, @location(0) a: vec2f) -> V { return V(vec4f(a.x / 6.0 - 1.0, 1.0 - a.y / 6.0, 0.0, 1.0), f32(i % 15u + 1u) / 16.0); }\n"
    "@fragment fn fs(v: V) -> @location(0) vec4f { return vec4f(v.c, 0.0, 0.0, 1.0); }\n";
static const char *const TOPO[] = {"", "point-list", "line-list", "line-strip", "triangle-list", "triangle-strip"};
static void topology(uint32_t n) {
    WGPUPrimitiveTopology tp = (WGPUPrimitiveTopology)(n % 5 + 1);
    int mode = (int)(n / 5);          /* 0 not indexed, 1 uint16, 2 uint32 */
    cf_name("topology/%s/%s", TOPO[tp], mode == 0 ? "plain" : mode == 1 ? "uint16" : "uint32");
    const float v[] = {1.5f, 1.5f, 1.5f, 10.5f, 5.5f, 1.5f, 5.5f, 10.5f, 10.5f, 1.5f, 10.5f, 10.5f, 8.5f, 6.5f};
    bool strip = tp == WGPUPrimitiveTopology_LineStrip || tp == WGPUPrimitiveTopology_TriangleStrip;
    /* The all-ones index cuts a strip in two. */
    uint32_t i32[] = {0, 1, 2, strip ? 0xffffffffu : 3, 3, 4, 5, 6};
    uint16_t i16[] = {0, 1, 2, strip ? 0xffffu : 3, 3, 4, 5, 6};
    WGPUVertexAttribute a = {.format = WGPUVertexFormat_Float32x2, .shaderLocation = 0};
    WGPUVertexBufferLayout vb = {.stepMode = WGPUVertexStepMode_Vertex, .arrayStride = 8, .attributeCount = 1, .attributes = &a};
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = PTS_WGSL, .topology = tp, .strip = strip && mode ? (WGPUIndexFormat)mode : WGPUIndexFormat_Undefined, .vb = &vb, .nvb = 1});
    WGPUBuffer b = cf_buf(sizeof v, v), ib = mode == 1 ? cf_buf(sizeof i16, i16) : cf_buf(sizeof i32, i32);
    CfTarget t = cf_target(12, 12, WGPUTextureFormat_RGBA8Unorm, 1, 0);
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderSetVertexBuffer(rp, 0, b, 0, WGPU_WHOLE_SIZE);
    if (mode) { wgpuRenderPassEncoderSetIndexBuffer(rp, ib, (WGPUIndexFormat)mode, 0, WGPU_WHOLE_SIZE); wgpuRenderPassEncoderDrawIndexed(rp, 8, 1, 0, 0, 0); }
    else wgpuRenderPassEncoderDraw(rp, 7, 1, 0, 0);
    cf_end(&t, rp);
    picture(NULL, &t);
    cf_target_free(&t);
    wgpuBufferRelease(b); wgpuBufferRelease(ib);
    wgpuRenderPipelineRelease(p);
}
/* Left triangle counter-clockwise, right one clockwise; front_facing in the colour. */
static void cull(uint32_t n) {
    WGPUFrontFace ff = (WGPUFrontFace)(n / 3 + 1);
    WGPUCullMode cm = (WGPUCullMode)(n % 3 + 1);
    cf_name("cull/%s/%s", ff == WGPUFrontFace_CCW ? "ccw" : "cw", (const char *[]){"none", "front", "back"}[n % 3]);
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl =
        "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {\n"
        "  let p = array<vec2f, 6>(vec2f(-1, 1), vec2f(-1, -1), vec2f(0, 1), vec2f(0, 1), vec2f(1, 1), vec2f(1, -1))[i]; return vec4f(p, 0.0, 1.0); }\n"
        "@fragment fn fs(@builtin(front_facing) f: bool) -> @location(0) vec4f { return vec4f(select(0.25, 0.75, f), 0.0, 0.0, 1.0); }\n", .front = ff, .cull = cm});
    CfTarget t = cf_target(8, 4, WGPUTextureFormat_RGBA8Unorm, 1, 0);
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderDraw(rp, 6, 1, 0, 0);
    cf_end(&t, rp);
    picture(NULL, &t);
    cf_target_free(&t);
    wgpuRenderPipelineRelease(p);
}
static const char *const POS_WGSL =
    "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(f32(i / 2u) * 2.0 - 1.0, f32(i % 2u) * 2.0 - 1.0, 0.5, 1.0); }\n"
    "@fragment fn fs(@builtin(position) p: vec4f) -> @location(0) vec4f { return p; }\n";
static void viewport(uint32_t n) {
    static const struct { const char *name; float vp[6]; uint32_t sc[4]; } C[] = {
        {"whole", {0, 0, 8, 8, 0, 1}, {0, 0, 8, 8}}, {"part", {2, 1, 4, 6, 0.25f, 0.75f}, {0, 0, 8, 8}}, {"fraction", {1.5f, 0.5f, 3.25f, 5.5f, 0, 1}, {0, 0, 8, 8}},
        {"overhang", {-3, -2, 10, 9, 0, 0.5f}, {0, 0, 8, 8}}, {"scissor", {0, 0, 8, 8, 0, 1}, {3, 2, 4, 3}}, {"both", {1, 1, 6, 6, 1, 1}, {0, 3, 5, 5}},
        {"empty-scissor", {0, 0, 8, 8, 0, 1}, {2, 2, 0, 0}}, {"empty-viewport", {2, 2, 0, 0, 0, 1}, {0, 0, 8, 8}}};
    cf_name("viewport/%s", C[n].name);
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = POS_WGSL, .topology = WGPUPrimitiveTopology_TriangleStrip, .color = {WGPUTextureFormat_RGBA32Float}});
    CfTarget t = cf_target(8, 8, WGPUTextureFormat_RGBA32Float, 1, 0);
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderSetViewport(rp, C[n].vp[0], C[n].vp[1], C[n].vp[2], C[n].vp[3], C[n].vp[4], C[n].vp[5]);
    wgpuRenderPassEncoderSetScissorRect(rp, C[n].sc[0], C[n].sc[1], C[n].sc[2], C[n].sc[3]);
    wgpuRenderPassEncoderDraw(rp, 4, 1, 0, 0);
    cf_end(&t, rp);
    float *px = (float *)cf_pixels(&t, 16);
    char s[80];
    uint32_t k = 0;
    float z = -1;
    for (uint32_t y = 0; y < 8; y++) { for (uint32_t x = 0; x < 8; x++) { const float *q = px + (y * 8 + x) * 4; bool on = q[3] == 1; s[k++] = !on ? '.' : q[0] == (float)x + 0.5f && q[1] == (float)y + 0.5f ? '#' : '?'; if (on) z = q[2]; } s[k++] = y < 7 ? '|' : 0; }
    cf_out(NULL, "%s z %.6g", s, (double)z);
    free(px);
    cf_target_free(&t);
    wgpuRenderPipelineRelease(p);
}

/* ---- Multisampling ---- */
static const char *const EDGE_WGSL =
    "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { let p = array<vec2f, 3>(vec2f(-1, 1), vec2f(-1, -0.7), vec2f(0.8, 1))[i]; return vec4f(p, 0.0, 1.0); }\n"
    "@fragment fn fs() -> @location(0) vec4f { return vec4f(1.0); }\n"
    "@fragment fn per_sample(@builtin(sample_index) s: u32) -> @location(0) vec4f { return vec4f(f32(s + 1u) / 8.0); }\n"
    "@fragment fn mask_in(@builtin(sample_mask) m: u32) -> @location(0) vec4f { return vec4f(f32(m) / 15.0); }\n"
    "struct M { @location(0) c: vec4f, @builtin(sample_mask) m: u32 }\n@fragment fn mask_out() -> M { return M(vec4f(1.0), 5u); }\n"
    "@vertex fn full(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(f32(i / 2u) * 4.0 - 1.0, f32(i % 2u) * 4.0 - 1.0, 0.0, 1.0); }\n"
    "@fragment fn alpha(@builtin(position) p: vec4f) -> @location(0) vec4f { return vec4f(1.0, 1.0, 1.0, p.x / 8.0); }\n";
static void msaa(uint32_t n) {
    static const struct { const char *name, *vs, *fs; uint32_t mask; bool a2c; } C[] = {
        {"edge", "vs", "fs", 0, false}, {"sample-index", "full", "per_sample", 0, false}, {"mask-in", "vs", "mask_in", 0, false}, {"mask-out", "full", "mask_out", 0, false},
        {"mask-1", "full", "fs", 1, false}, {"mask-6", "full", "fs", 6, false}, {"mask-15", "full", "fs", 15, false}, {"mask-6-and-out", "full", "mask_out", 6, false},
        {"alpha-to-coverage", "full", "alpha", 0, true}, {"alpha-to-coverage-mask", "full", "alpha", 3, true}};
    uint32_t c = n % 10, samples = n / 10 == 0 ? 4 : 2;
    cf_name("msaa%u/%s", samples, C[c].name);
    if (samples == 2 && !cf_has(WGPUNativeFeature_TextureAdapterSpecificFormatFeatures)) { cf_out(NULL, "only 4 samples"); return; }
    cf_failed();
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = EDGE_WGSL, .vs = C[c].vs, .fs = C[c].fs, .samples = samples, .sample_mask = C[c].mask, .a2c = C[c].a2c});
    CfTarget t = cf_target(8, 8, WGPUTextureFormat_RGBA8Unorm, samples, 0);
    if (cf_failed()) cf_out(NULL, "not allowed");
    else {
        WGPURenderPassEncoder rp = cf_begin(&t);
        wgpuRenderPassEncoderSetPipeline(rp, p);
        wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
        cf_end(&t, rp);
        picture(NULL, &t);
        /* Each sample of one row, read without a resolve. */
        char src[500];
        snprintf(src, sizeof src, "@group(0) @binding(0) var t: texture_multisampled_2d<f32>;\n@group(0) @binding(1) var<storage, read_write> o: array<f32>;\n"
                 "@compute @workgroup_size(8, %u) fn main(@builtin(local_invocation_id) i: vec3u) { o[i.x * %uu + i.y] = textureLoad(t, vec2u(i.x, 4u), i32(i.y)).r; }\n", samples, samples);
        WGPUBuffer b = cf_buf(8 * samples * 4, NULL);
        cf_run(src, (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, t.cview), CF_BIND_BUF(1, b)}, 2, 1, 1, 1);
        float *v = bt_read_buffer(&g, b, 0, 8 * samples * 4);
        char s[200];
        int k = 0;
        for (uint32_t i = 0; i < 8 * samples; i++) k += snprintf(s + k, sizeof s - (size_t)k, "%s%d", i && i % samples == 0 ? " " : "", (int)lroundf(v[i] * 9));
        cf_out("samples", "%s", s);
        free(v);
        wgpuBufferRelease(b);
    }
    cf_target_free(&t);
    wgpuRenderPipelineRelease(p);
}

/* ---- Attachments ---- */
static void targets(uint32_t i0) {
    (void)i0;
    const WGPUTextureFormat F[4] = {WGPUTextureFormat_RGBA8Unorm, WGPUTextureFormat_R32Uint, 0, WGPUTextureFormat_RG16Float};
    const uint32_t B[4] = {4, 4, 0, 4};
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl =
        "struct O { @location(0) a: vec4f, @location(1) b: u32, @location(3) d: vec2f }\n"
        "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(f32(i / 2u) * 4.0 - 1.0, f32(i % 2u) * 4.0 - 1.0, 0.0, 1.0); }\n"
        "@fragment fn fs() -> O { return O(vec4f(1.0, 0.5, 0.25, 1.0), 0xdeadbeefu, vec2f(-2.0, 3.0)); }\n", .color = {F[0], F[1], F[2], F[3]}, .ncolor = 4});
    WGPUTexture t[4] = {0};
    WGPURenderPassColorAttachment ca[4] = {{.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED}, {.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED}, {.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED}, {.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED}};
    for (int i = 0; i < 4; i++) if (F[i]) {
        t[i] = cf_tex(2, 2, 1, 1, F[i], WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
        ca[i] = (WGPURenderPassColorAttachment){.view = wgpuTextureCreateView(t[i], NULL), .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store};
    }
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 4, .colorAttachments = ca});
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(rp);
    wgpuRenderPassEncoderRelease(rp);
    bt_submit(&g, e);
    for (int i = 0; i < 4; i++) if (F[i]) {
        char s[8];
        snprintf(s, sizeof s, "%d", i);
        void *px = bt_read_texture(&g, t[i], 2, 2, B[i]);
        cf_hex(s, px, B[i]);
        free(px);
        wgpuTextureViewRelease(ca[i].view);
        wgpuTextureRelease(t[i]);
    }
    wgpuRenderPipelineRelease(p);
}
/* Rendering into one layer, one mip and one 3D slice leaves the others alone. */
static void subresources(uint32_t i0) {
    (void)i0;
    const WGPUTextureUsage U = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst;
    WGPUTexture t = cf_tex(8, 8, 3, 3, WGPUTextureFormat_R8Unorm, U);
    WGPUTextureDescriptor d3 = {.usage = U, .dimension = WGPUTextureDimension_3D, .size = {4, 4, 4}, .format = WGPUTextureFormat_R8Unorm, .mipLevelCount = 1, .sampleCount = 1};
    WGPUTexture t3 = wgpuDeviceCreateTexture(g.device, &d3);
    WGPUTextureView v = cf_view(t, WGPUTextureViewDimension_2D, 0, 1, 1, 2, 1), v3 = wgpuTextureCreateView(t3, NULL);
    for (int k = 0; k < 2; k++) {
        WGPURenderPassColorAttachment ca = {.view = k ? v3 : v, .depthSlice = k ? 2 : WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {1, 0, 0, 1}};
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
        WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &ca});
        wgpuRenderPassEncoderEnd(rp);
        wgpuRenderPassEncoderRelease(rp);
        bt_submit(&g, e);
    }
    for (uint32_t m = 0; m < 3; m++) for (uint32_t l = 0; l < 3; l++) {
        char s[24];
        snprintf(s, sizeof s, "mip%u-layer%u", m, l);
        uint32_t w = 8 >> m;
        uint8_t *px = cf_read(t, 0, m, 0, 0, l, w, w, 1, w, w);
        cf_hex(s, px, 2);
        free(px);
    }
    uint8_t *px = cf_read(t3, 0, 0, 0, 0, 0, 4, 4, 4, 4, 4), s4[4] = {px[0], px[16], px[32], px[48]};
    cf_hex("slices", s4, 4);
    free(px);
    wgpuTextureViewRelease(v); wgpuTextureViewRelease(v3); wgpuTextureRelease(t); wgpuTextureRelease(t3);
}
/* Load keeps what was stored; an attachment that was discarded reads as zero. */
static void load_store(uint32_t i0) {
    (void)i0;
    CfTarget t = cf_target(4, 4, WGPUTextureFormat_RGBA8Unorm, 1, WGPUTextureFormat_Depth32Float);
    WGPUDepthStencilState ds = {.format = t.dsformat, .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Less, .stencilFront = {.compare = WGPUCompareFunction_Always}, .stencilBack = {.compare = WGPUCompareFunction_Always}};
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = CF_QUAD_WGSL CF_QUAD_FS, .ds = &ds, .vb = &cf_quad_layout, .nvb = 1});
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    cf_quads(rp, &t, &(CfQuad){0, 0, 4, 2, 0.5f, {1, 0, 0, 1}}, 1);
    cf_end(&t, rp);
    t.load = WGPULoadOp_Load;
    rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    cf_quads(rp, &t, &(CfQuad){0, 0, 2, 4, 0.7f, {0, 1, 0, 1}}, 1);
    cf_end(&t, rp);
    uint8_t *px = cf_pixels(&t, 4);
    cf_hex("load", px, 64);
    free(px);
    t.load = WGPULoadOp_Clear;
    t.store = WGPUStoreOp_Discard;
    t.clear = (WGPUColor){1, 1, 1, 1};
    rp = cf_begin(&t);
    cf_end(&t, rp);
    px = cf_pixels(&t, 4);
    cf_hex("discard", px, 64);
    free(px);
    cf_target_free(&t);
    wgpuRenderPipelineRelease(p);
}
static void clear_values(uint32_t i0) {
    (void)i0;
    CfTarget t = cf_target(1, 1, WGPUTextureFormat_RGBA8Unorm, 1, 0);
    const WGPUColor C[] = {{0.5, 0.25, 0.125, 1}, {-1, 2, 0.999, 0.001}, {1.0 / 3, 2.0 / 3, 0.002, 0.0019}};
    for (int i = 0; i < 3; i++) {
        t.clear = C[i];
        cf_end(&t, cf_begin(&t));
        uint8_t *px = cf_pixels(&t, 4);
        char s[8];
        snprintf(s, sizeof s, "%d", i);
        cf_hex(s, px, 4);
        free(px);
    }
    cf_target_free(&t);
}
/* Barycentric interpolation, perspective, linear, centroid and flat. */
static void interpolation(uint32_t i0) {
    (void)i0;
    static const char *const M[] = {"@interpolate(perspective)", "@interpolate(linear)", "@interpolate(perspective, centroid)", "@interpolate(flat, either)", "@interpolate(flat, first)", "@interpolate(linear, sample)"};
    static const char *const N[] = {"perspective", "linear", "centroid", "flat-either", "flat-first", "linear-sample"};
    for (int k = 0; k < 6; k++) {
        char src[800];
        snprintf(src, sizeof src, "struct V { @builtin(position) p: vec4f, @location(0) %s c: vec4f }\n"
                 "@vertex fn vs(@builtin(vertex_index) i: u32) -> V { let w = f32(i * 2u + 1u); let q = vec2f(f32(i / 2u) * 4.0 - 1.0, f32(i %% 2u) * 4.0 - 1.0);\n"
                 "  return V(vec4f(q * w, 0.25 * w, w), vec4f(f32(i == 0u), f32(i == 1u), f32(i == 2u), f32(i + 1u))); }\n"
                 "@fragment fn fs(v: V) -> @location(0) vec4f { return v.c; }\n", M[k]);
        WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = src, .color = {WGPUTextureFormat_RGBA32Float}});
        if (cf_failed()) { cf_out(N[k], "no pipeline"); wgpuRenderPipelineRelease(p); continue; }
        CfTarget t = cf_target(4, 4, WGPUTextureFormat_RGBA32Float, 1, 0);
        WGPURenderPassEncoder rp = cf_begin(&t);
        wgpuRenderPassEncoderSetPipeline(rp, p);
        wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
        cf_end(&t, rp);
        float *px = (float *)cf_pixels(&t, 16);
        cf_floats(N[k], px + 5 * 4, 8);
        free(px);
        cf_target_free(&t);
        wgpuRenderPipelineRelease(p);
    }
}
static void wireframe(uint32_t i0) {
    (void)i0;
    if (!cf_has(WGPUNativeFeature_PolygonModeLine)) { cf_out(NULL, "no line mode"); return; }
    WGPUPrimitiveStateExtras x = {.chain = {.sType = (WGPUSType)WGPUSType_PrimitiveStateExtras}, .polygonMode = WGPUPolygonMode_Line};
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl =
        "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { let p = array<vec2f, 3>(vec2f(-0.8, 0.8), vec2f(-0.8, -0.8), vec2f(0.8, 0.8))[i]; return vec4f(p, 0.0, 1.0); }\n"
        "@fragment fn fs() -> @location(0) vec4f { return vec4f(1.0); }\n", .primitive_next = &x.chain});
    CfTarget t = cf_target(12, 12, WGPUTextureFormat_RGBA8Unorm, 1, 0);
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
    cf_end(&t, rp);
    picture(NULL, &t);
    cf_target_free(&t);
    wgpuRenderPipelineRelease(p);
}

static const CfCheck CHECKS[] = {{"blend", blend_factor, 17}, {"blend-op", blend_op, 5}, {"write-mask", write_mask, 16}, {"topology", topology, 15}, {"cull", cull, 6},
                                 {"viewport", viewport, 8}, {"msaa", msaa, 20}, {"targets", targets, 0}, {"subresources", subresources, 0}, {"load-store", load_store, 0},
                                 {"clear-values", clear_values, 0}, {"interpolation", interpolation, 0}, {"wireframe", wireframe, 0}};
CF_GROUP(cf_raster, CHECKS, false);
