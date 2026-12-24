/* Depth and stencil tests, operations, masks, bias, clipping. */
#include "cf.h"

static const char *const CMP[] = {"undefined", "never", "less", "equal", "less-equal", "greater", "not-equal", "greater-equal", "always"};
static const char *const SOP[] = {"undefined", "keep", "zero", "replace", "invert", "increment-clamp", "decrement-clamp", "increment-wrap", "decrement-wrap"};
static bool passes(int c, double a, double b) {
    switch (c) { case 1: return false; case 2: return a < b; case 3: return a == b; case 4: return a <= b; case 5: return a > b; case 6: return a != b; case 7: return a >= b; default: return true; }
}
#define ALWAYS {.compare = WGPUCompareFunction_Always, .failOp = WGPUStencilOperation_Keep, .depthFailOp = WGPUStencilOperation_Keep, .passOp = WGPUStencilOperation_Keep}

static float *depth_values(CfTarget *t, uint32_t n) {
    char src[400];
    snprintf(src, sizeof src, "@group(0) @binding(0) var t: texture_depth_2d;\n@group(0) @binding(1) var<storage, read_write> o: array<f32>;\n"
             "@compute @workgroup_size(%u) fn main(@builtin(local_invocation_index) i: u32) { o[i] = textureLoad(t, vec2u(i, 0u), 0); }\n", n);
    WGPUTextureView v = cf_view(t->depth, WGPUTextureViewDimension_2D, WGPUTextureAspect_DepthOnly, 0, 1, 0, 1);
    WGPUBuffer b = cf_buf(n * 4, NULL);
    cf_run(src, (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, v), CF_BIND_BUF(1, b)}, 2, 1, 1, 1);
    float *o = bt_read_buffer(&g, b, 0, n * 4);
    wgpuBufferRelease(b);
    wgpuTextureViewRelease(v);
    return o;
}

/* Depths 0.2, 0.4 and 0.6 (exact in 16 bits) against 0.4: colour says who passed, depth says what was stored. */
static void depth_compare(uint32_t n) {
    static const WGPUTextureFormat F[] = {WGPUTextureFormat_Depth32Float, WGPUTextureFormat_Depth16Unorm, WGPUTextureFormat_Depth24Plus};
    int c = (int)(n % 9), f = (int)(n / 9);
    cf_name("compare/%s/%s", (const char *[]){"depth32float", "depth16unorm", "depth24plus"}[f], CMP[c]);
    WGPUDepthStencilState ds = {.format = F[f], .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = (WGPUCompareFunction)c, .stencilFront = ALWAYS, .stencilBack = ALWAYS};
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = CF_QUAD_WGSL CF_QUAD_FS, .ds = &ds, .vb = &cf_quad_layout, .nvb = 1});
    CfTarget t = cf_target(3, 1, WGPUTextureFormat_RGBA8Unorm, 1, F[f]);
    t.zclear = 0.4f;
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    cf_quads(rp, &t, (CfQuad[]){{0, 0, 1, 1, 0.2f, {1, 0, 0, 1}}, {1, 0, 2, 1, 0.4f, {1, 0, 0, 1}}, {2, 0, 3, 1, 0.6f, {1, 0, 0, 1}}}, 3);
    cf_end(&t, rp);
    uint8_t *px = cf_pixels(&t, 4);
    float *z = depth_values(&t, 3);
    const float zs[3] = {0.2f, 0.4f, 0.6f};
    char s[4] = "...", w[4] = "...";
    bool ok = true;
    for (int i = 0; i < 3; i++) {
        bool want = passes(c, zs[i], zs[1]);
        s[i] = px[i * 4] ? '1' : '0';
        w[i] = want ? '1' : '0';
        ok &= fabsf(z[i] - (px[i * 4] ? zs[i] : zs[1])) < 1e-4f;
    }
    cf_out(NULL, "%s%s%s, depth %s", s, strcmp(s, w) ? " WRONG, expected " : " ok", strcmp(s, w) ? w : "", ok ? "ok" : "WRONG");
    free(px); free(z);
    cf_target_free(&t);
    wgpuRenderPipelineRelease(p);
}
static void depth_write_off(uint32_t i0) {
    (void)i0;
    WGPUDepthStencilState ds = {.format = WGPUTextureFormat_Depth32Float, .depthWriteEnabled = WGPUOptionalBool_False, .depthCompare = WGPUCompareFunction_Less, .stencilFront = ALWAYS, .stencilBack = ALWAYS};
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = CF_QUAD_WGSL CF_QUAD_FS, .ds = &ds, .vb = &cf_quad_layout, .nvb = 1});
    CfTarget t = cf_target(3, 1, WGPUTextureFormat_RGBA8Unorm, 1, ds.format);
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    cf_quads(rp, &t, (CfQuad[]){{0, 0, 2, 1, 0.25f, {1, 0, 0, 1}}, {1, 0, 3, 1, 0.5f, {0, 1, 0, 1}}}, 2);
    cf_end(&t, rp);
    uint8_t *px = cf_pixels(&t, 4);
    float *z = depth_values(&t, 3);
    cf_hex("color", px, 12);
    cf_floats("depth", z, 3);
    free(px); free(z);
    cf_target_free(&t);
    wgpuRenderPipelineRelease(p);
}

static uint8_t stencil_apply(int op, uint8_t v, uint8_t ref) {
    switch (op) { case 2: return 0; case 3: return ref; case 4: return (uint8_t)~v; case 5: return v == 255 ? 255 : (uint8_t)(v + 1); case 6: return v ? (uint8_t)(v - 1) : 0; case 7: return (uint8_t)(v + 1); case 8: return (uint8_t)(v - 1); default: return v; }
}
/* Each operation as the pass, depth-fail and stencil-fail action, starting from 0, 100 and 255. */
static void stencil_op(uint32_t n) {
    int op = (int)n;
    cf_name("stencil-op/%s", SOP[op]);
    for (int when = 0; when < 3; when++) {
        WGPUStencilFaceState s = {.compare = when == 2 ? WGPUCompareFunction_Never : WGPUCompareFunction_Always, .failOp = WGPUStencilOperation_Keep, .depthFailOp = WGPUStencilOperation_Keep, .passOp = WGPUStencilOperation_Keep};
        if (when == 0) s.passOp = (WGPUStencilOperation)op; else if (when == 1) s.depthFailOp = (WGPUStencilOperation)op; else s.failOp = (WGPUStencilOperation)op;
        WGPUDepthStencilState ds = {.format = WGPUTextureFormat_Depth24PlusStencil8, .depthWriteEnabled = WGPUOptionalBool_False, .depthCompare = when == 1 ? WGPUCompareFunction_Never : WGPUCompareFunction_Always, .stencilFront = s, .stencilBack = s, .stencilReadMask = 255, .stencilWriteMask = 255};
        WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = CF_QUAD_WGSL, .fs = "", .ds = &ds, .vb = &cf_quad_layout, .nvb = 1, .ncolor = ~0u});
        uint8_t got[3], want[3];
        for (int i = 0; i < 3; i++) {
            const uint8_t start = (uint8_t[]){0, 100, 255}[i];
            CfTarget t = cf_target(1, 1, 0, 1, ds.format);
            t.sclear = start;
            WGPURenderPassEncoder rp = cf_begin(&t);
            wgpuRenderPassEncoderSetPipeline(rp, p);
            wgpuRenderPassEncoderSetStencilReference(rp, 77);
            cf_quads(rp, &t, &(CfQuad){0, 0, 1, 1, 0.5f, {0}}, 1);
            cf_end(&t, rp);
            uint8_t *b = cf_read(t.depth, WGPUTextureAspect_StencilOnly, 0, 0, 0, 0, 1, 1, 1, 1, 1);
            got[i] = b[0];
            want[i] = stencil_apply(op, start, 77);
            free(b);
            cf_target_free(&t);
        }
        cf_expect((const char *[]){"pass", "depth-fail", "fail"}[when], got, want, 3);
        wgpuRenderPipelineRelease(p);
    }
}
/* reference 5 against stored 4, 5 and 6, then again with a read mask that hides the low two bits. */
static void stencil_compare(uint32_t n) {
    int c = (int)n;
    cf_name("stencil-compare/%s", CMP[c]);
    for (int masked = 0; masked < 2; masked++) {
        WGPUStencilFaceState s = {.compare = (WGPUCompareFunction)c, .failOp = WGPUStencilOperation_Keep, .depthFailOp = WGPUStencilOperation_Keep, .passOp = WGPUStencilOperation_Zero};
        WGPUDepthStencilState ds = {.format = WGPUTextureFormat_Stencil8, .depthWriteEnabled = WGPUOptionalBool_False, .depthCompare = WGPUCompareFunction_Always, .stencilFront = s, .stencilBack = s, .stencilReadMask = masked ? 0xfc : 0xff, .stencilWriteMask = 0xff};
        WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = CF_QUAD_WGSL, .fs = "", .ds = &ds, .vb = &cf_quad_layout, .nvb = 1, .ncolor = ~0u});
        uint8_t got[3], want[3];
        for (uint32_t i = 0; i < 3; i++) {
            CfTarget t = cf_target(1, 1, 0, 1, ds.format);
            t.sclear = 4 + i;
            WGPURenderPassEncoder rp = cf_begin(&t);
            wgpuRenderPassEncoderSetPipeline(rp, p);
            wgpuRenderPassEncoderSetStencilReference(rp, 5);
            cf_quads(rp, &t, &(CfQuad){0, 0, 1, 1, 0.5f, {0}}, 1);
            cf_end(&t, rp);
            uint8_t *b = cf_read(t.depth, WGPUTextureAspect_StencilOnly, 0, 0, 0, 0, 1, 1, 1, 1, 1);
            got[i] = b[0] == 0;
            want[i] = passes(c, masked ? 4 : 5, masked ? (4 + i) & 0xfc : 4 + i);
            free(b);
            cf_target_free(&t);
        }
        cf_expect(masked ? "read-mask" : "plain", got, want, 3);
        wgpuRenderPipelineRelease(p);
    }
}
/* Front and back faces take their own state, the write mask keeps the other bits, and the reference changes mid-pass. */
static void stencil_faces(uint32_t i0) {
    (void)i0;
    WGPUStencilFaceState f = {WGPUCompareFunction_Always, WGPUStencilOperation_Keep, WGPUStencilOperation_Keep, WGPUStencilOperation_Replace}, b = {WGPUCompareFunction_Always, WGPUStencilOperation_Keep, WGPUStencilOperation_Keep, WGPUStencilOperation_Invert};
    WGPUDepthStencilState ds = {.format = WGPUTextureFormat_Stencil8, .depthWriteEnabled = WGPUOptionalBool_False, .depthCompare = WGPUCompareFunction_Always, .stencilFront = f, .stencilBack = b, .stencilReadMask = 255, .stencilWriteMask = 0x3c};
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = CF_QUAD_WGSL, .fs = "", .ds = &ds, .vb = &cf_quad_layout, .nvb = 1, .ncolor = ~0u});
    CfTarget t = cf_target(4, 1, 0, 1, ds.format);
    t.sclear = 0xa5;
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderSetStencilReference(rp, 0xff);
    cf_quads(rp, &t, &(CfQuad){0, 0, 1, 1, 0, {0}}, 1);
    cf_quads(rp, &t, &(CfQuad){2, 0, 1, 1, 0, {0}}, 1);           /* x0 > x1: the other winding */
    wgpuRenderPassEncoderSetStencilReference(rp, 0x10);
    cf_quads(rp, &t, &(CfQuad){2, 0, 3, 1, 0, {0}}, 1);
    wgpuRenderPassEncoderSetStencilReference(rp, 0x110);
    cf_quads(rp, &t, &(CfQuad){3, 0, 4, 1, 0, {0}}, 1);
    cf_end(&t, rp);
    uint8_t *px = cf_read(t.depth, WGPUTextureAspect_StencilOnly, 0, 0, 0, 0, 4, 1, 1, 4, 1);
    cf_expect(NULL, px, (uint8_t[]){0xbd, 0x99, 0x91}, 3);
    cf_hex("reference-over-255", px + 3, 1);
    free(px);
    cf_target_free(&t);
    wgpuRenderPipelineRelease(p);
}
/* Constant, slope and clamp; on an unorm format one unit is 1/65535, on a float one it follows the exponent. */
static void depth_bias(uint32_t n) {
    static const struct { const char *name; int32_t c; float s, clamp; } B[] = {{"none", 0, 0, 0}, {"constant", 100, 0, 0}, {"negative", -2000, 0, 0}, {"slope", 0, 2, 0}, {"both-clamped", 5000, 4, 0.01f}, {"negative-clamp", -5000, -4, -0.01f}};
    uint32_t b = n % 6;
    WGPUTextureFormat f = n / 6 ? WGPUTextureFormat_Depth32Float : WGPUTextureFormat_Depth16Unorm;
    cf_name("bias/%s/%s", n / 6 ? "depth32float" : "depth16unorm", B[b].name);
    WGPUDepthStencilState ds = {.format = f, .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Always, .stencilFront = ALWAYS, .stencilBack = ALWAYS, .depthBias = B[b].c, .depthBiasSlopeScale = B[b].s, .depthBiasClamp = B[b].clamp};
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl =
        "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { let x = f32(i / 2u) * 4.0 - 1.0; return vec4f(x, f32(i % 2u) * 4.0 - 1.0, 0.4 + 0.1 * x, 1.0); }\n", .fs = "", .ds = &ds, .ncolor = ~0u});
    CfTarget t = cf_target(4, 4, 0, 1, f);
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
    cf_end(&t, rp);
    float *z = depth_values(&t, 4);
    cf_floats(NULL, z, 4);
    free(z);
    cf_target_free(&t);
    wgpuRenderPipelineRelease(p);
}
/* Geometry beyond the near and far planes is cut, or clamped with unclippedDepth. */
static void depth_range(uint32_t n) {
    cf_name("range/%s", (const char *[]){"clipped", "unclipped", "frag-depth", "frag-depth-viewport"}[n]);
    if (n == 1 && !cf_has(WGPUFeatureName_DepthClipControl)) { cf_out(NULL, "no depth clip control"); return; }
    WGPUDepthStencilState ds = {.format = WGPUTextureFormat_Depth32Float, .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Always, .stencilFront = ALWAYS, .stencilBack = ALWAYS};
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = n < 2 ? CF_QUAD_WGSL CF_QUAD_FS :
        CF_QUAD_WGSL "struct O { @location(0) c: vec4f, @builtin(frag_depth) z: f32 }\n@fragment fn fs(v: V) -> O { return O(v.c, v.c.g); }\n", .ds = &ds, .vb = &cf_quad_layout, .nvb = 1, .unclipped = n == 1});
    CfTarget t = cf_target(4, 1, WGPUTextureFormat_RGBA8Unorm, 1, ds.format);
    t.zclear = 0.33f;
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    if (n == 3) wgpuRenderPassEncoderSetViewport(rp, 0, 0, 4, 1, 0.25f, 0.5f);
    const float z[4] = {-0.5f, 0.1f, 0.9f, 1.5f};
    CfQuad q[4];
    for (int i = 0; i < 4; i++) q[i] = (CfQuad){(float)i, 0, (float)i + 1, 1, n < 2 ? z[i] : 0.5f, {1, z[i], 0, 1}};
    cf_quads(rp, &t, q, 4);
    cf_end(&t, rp);
    uint8_t *px = cf_pixels(&t, 4);
    float *d = depth_values(&t, 4);
    cf_out(NULL, "drawn %d%d%d%d depth %.6g %.6g %.6g %.6g", px[0] > 0, px[4] > 0, px[8] > 0, px[12] > 0, (double)d[0], (double)d[1], (double)d[2], (double)d[3]);
    free(px); free(d);
    cf_target_free(&t);
    wgpuRenderPipelineRelease(p);
}
/* A depth texture tested and sampled in the same pass, both read-only. */
static void read_only(uint32_t i0) {
    (void)i0;
    WGPUDepthStencilState ds = {.format = WGPUTextureFormat_Depth32Float, .depthWriteEnabled = WGPUOptionalBool_False, .depthCompare = WGPUCompareFunction_Less, .stencilFront = ALWAYS, .stencilBack = ALWAYS};
    CfTarget t = cf_target(2, 1, WGPUTextureFormat_RGBA8Unorm, 1, ds.format);
    t.zclear = 0.6f;
    cf_end(&t, cf_begin(&t));
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = CF_QUAD_WGSL "@group(0) @binding(0) var d: texture_depth_2d;\n@fragment fn fs(v: V) -> @location(0) vec4f { return vec4f(textureLoad(d, vec2u(v.p.xy), 0), v.c.g, 0.0, 1.0); }\n", .ds = &ds, .vb = &cf_quad_layout, .nvb = 1});
    WGPUBindGroupLayout l = wgpuRenderPipelineGetBindGroupLayout(p, 0);
    WGPUBindGroup bg = cf_group(l, &(WGPUBindGroupEntry)CF_BIND_VIEW(0, t.dview), 1);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPURenderPassColorAttachment ca = {.view = t.cview, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store};
    WGPURenderPassDepthStencilAttachment da = {.view = t.dview, .depthReadOnly = true};
    WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &ca, .depthStencilAttachment = &da});
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderSetBindGroup(rp, 0, bg, 0, NULL);
    cf_quads(rp, &t, (CfQuad[]){{0, 0, 1, 1, 0.5f, {0, 1, 0, 1}}, {1, 0, 2, 1, 0.7f, {0, 1, 0, 1}}}, 2);
    wgpuRenderPassEncoderEnd(rp);
    wgpuRenderPassEncoderRelease(rp);
    bt_submit(&g, e);
    uint8_t *px = cf_pixels(&t, 4);
    cf_hex(NULL, px, 8);
    free(px);
    wgpuBindGroupRelease(bg); wgpuBindGroupLayoutRelease(l);
    cf_target_free(&t);
    wgpuRenderPipelineRelease(p);
}
/* A small shadow map: depth-only pass, then comparison sampling with a linear filter. */
static void shadow(uint32_t i0) {
    (void)i0;
    WGPUDepthStencilState ds = {.format = WGPUTextureFormat_Depth32Float, .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Less, .stencilFront = ALWAYS, .stencilBack = ALWAYS};
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = CF_QUAD_WGSL, .fs = "", .ds = &ds, .vb = &cf_quad_layout, .nvb = 1, .ncolor = ~0u});
    CfTarget t = cf_target(16, 16, 0, 1, ds.format);
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    cf_quads(rp, &t, &(CfQuad){4, 4, 12, 12, 0.4f, {0}}, 1);
    cf_end(&t, rp);
    WGPUBuffer b = cf_buf(64 * 4, NULL);
    WGPUSampler s = cf_sampler(WGPUFilterMode_Linear, WGPUAddressMode_ClampToEdge, WGPUCompareFunction_LessEqual);
    cf_run("@group(0) @binding(0) var t: texture_depth_2d;\n@group(0) @binding(1) var<storage, read_write> o: array<f32, 64>;\n@group(0) @binding(2) var s: sampler_comparison;\n"
           "@compute @workgroup_size(8, 8) fn main(@builtin(local_invocation_id) i: vec3u, @builtin(local_invocation_index) n: u32) {\n"
           "  o[n] = textureSampleCompareLevel(t, s, (vec2f(i.xy) * 2.0 + 0.7) / 16.0, 0.5); }\n", (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, t.dview), CF_BIND_BUF(1, b), CF_BIND_SAMPLER(2, s)}, 3, 1, 1, 1);
    float *o = bt_read_buffer(&g, b, 0, 256);
    cf_floats(NULL, o, 64);
    free(o);
    wgpuSamplerRelease(s); wgpuBufferRelease(b);
    cf_target_free(&t);
    wgpuRenderPipelineRelease(p);
}

static const CfCheck CHECKS[] = {{"compare", depth_compare, 27}, {"write-off", depth_write_off, 0}, {"stencil-op", stencil_op, 9}, {"stencil-compare", stencil_compare, 9}, {"stencil-faces", stencil_faces, 0},
                                 {"bias", depth_bias, 12}, {"range", depth_range, 4}, {"read-only", read_only, 0}, {"shadow", shadow, 0}};
CF_GROUP(cf_depth, CHECKS, false);
