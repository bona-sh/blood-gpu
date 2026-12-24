/* Every vertex format read as a full vec4 (missing components become 0, 0, 1), plus strides,
 * offsets, step modes and several buffers. Then every value bit for bit, and indices outside the buffer. */
#include "cf.h"

static const struct { const char *name; WGPUVertexFormat f; uint8_t comps, size; char type; } V[] = {
#define T(N, U8, S8, X) {N, WGPUVertexFormat_##U8, X, 1, S8}
    T("uint8", Uint8, 'u', 1), T("uint8x2", Uint8x2, 'u', 2), T("uint8x4", Uint8x4, 'u', 4), T("sint8", Sint8, 'i', 1), T("sint8x2", Sint8x2, 'i', 2), T("sint8x4", Sint8x4, 'i', 4),
    T("unorm8", Unorm8, 'n', 1), T("unorm8x2", Unorm8x2, 'n', 2), T("unorm8x4", Unorm8x4, 'n', 4), T("snorm8", Snorm8, 's', 1), T("snorm8x2", Snorm8x2, 's', 2), T("snorm8x4", Snorm8x4, 's', 4),
#undef T
#define T(N, U16, S16, X) {N, WGPUVertexFormat_##U16, X, 2, S16}
    T("uint16", Uint16, 'u', 1), T("uint16x2", Uint16x2, 'u', 2), T("uint16x4", Uint16x4, 'u', 4), T("sint16", Sint16, 'i', 1), T("sint16x2", Sint16x2, 'i', 2), T("sint16x4", Sint16x4, 'i', 4),
    T("unorm16", Unorm16, 'n', 1), T("unorm16x2", Unorm16x2, 'n', 2), T("unorm16x4", Unorm16x4, 'n', 4), T("snorm16", Snorm16, 's', 1), T("snorm16x2", Snorm16x2, 's', 2), T("snorm16x4", Snorm16x4, 's', 4),
    T("float16", Float16, 'f', 1), T("float16x2", Float16x2, 'f', 2), T("float16x4", Float16x4, 'f', 4),
#undef T
#define T(N, U32, S32, X) {N, WGPUVertexFormat_##U32, X, 4, S32}
    T("float32", Float32, 'f', 1), T("float32x2", Float32x2, 'f', 2), T("float32x3", Float32x3, 'f', 3), T("float32x4", Float32x4, 'f', 4),
    T("uint32", Uint32, 'u', 1), T("uint32x2", Uint32x2, 'u', 2), T("uint32x3", Uint32x3, 'u', 3), T("uint32x4", Uint32x4, 'u', 4),
    T("sint32", Sint32, 'i', 1), T("sint32x2", Sint32x2, 'i', 2), T("sint32x3", Sint32x3, 'i', 3), T("sint32x4", Sint32x4, 'i', 4),
#undef T
    {"unorm10-10-10-2", WGPUVertexFormat_Unorm10_10_10_2, 4, 0, 'p'}, {"unorm8x4-bgra", WGPUVertexFormat_Unorm8x4BGRA, 4, 0, 'b'}};

static void one_format(uint32_t n) {
    cf_name("%s", V[n].name);
    char t = V[n].type;
    uint32_t bytes = V[n].size ? (uint32_t)V[n].comps * V[n].size : 4, stride = 20, off = 4;
    uint8_t data[20 * 8];
    cf_fill(data, sizeof data, n + 7);
    if (t == 'f') for (uint32_t i = 0; i < 8; i++) for (uint32_t k = 0; k < V[n].comps; k++) {
        uint8_t *p = data + i * stride + off + k * V[n].size;
        if (V[n].size == 4) { float v = (float)(int8_t)p[0] * 1.37f; memcpy(p, &v, 4); } else p[1] = (uint8_t)((p[1] & 0x83) | 0x38);
    }
    float want[32];
    for (uint32_t i = 0; i < 8; i++) {
        const uint8_t *p = data + i * stride + off;
        /* The texture decoder covers the plain layouts; only the packed ones need their own names. */
        CfFormat f = {.format = t == 'p' ? WGPUTextureFormat_RGB10A2Unorm : t == 'b' ? WGPUTextureFormat_BGRA8Unorm : 0, .bytes = (uint8_t)bytes, .comps = V[n].comps, .type = t == 'p' || t == 'b' ? 'n' : t};
        cf_decode(&f, p, want + i * 4);
    }
    const char *ty = t == 'u' ? "u32" : t == 'i' ? "i32" : "f32";
    char src[900];
    snprintf(src, sizeof src,
             "struct V { @builtin(position) p: vec4f, @location(0) @interpolate(flat) c: vec4<%s> }\n"
             "@vertex fn vs(@builtin(vertex_index) i: u32, @builtin(instance_index) n: u32, @location(3) a: vec4<%s>) -> V {\n"
             "  let u = array<vec2f, 6>(vec2f(0, 0), vec2f(0, 1), vec2f(1, 0), vec2f(1, 0), vec2f(0, 1), vec2f(1, 1))[i];\n"
             "  return V(vec4f((f32(n) + u.x) / 4.0 - 1.0, u.y * 2.0 - 1.0, 0.0, 1.0), a);\n}\n"
             "@fragment fn fs(v: V) -> @location(0) vec4<%s> { return v.c; }\n", ty, ty, ty);
    WGPUVertexAttribute at = {.format = V[n].f, .offset = off, .shaderLocation = 3};
    WGPUVertexBufferLayout vb = {.stepMode = WGPUVertexStepMode_Instance, .arrayStride = stride, .attributeCount = 1, .attributes = &at};
    WGPUTextureFormat tf = t == 'u' ? WGPUTextureFormat_RGBA32Uint : t == 'i' ? WGPUTextureFormat_RGBA32Sint : WGPUTextureFormat_RGBA32Float;
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = src, .color = {tf}, .vb = &vb, .nvb = 1});
    if (cf_failed()) { cf_out(NULL, "no pipeline"); wgpuRenderPipelineRelease(p); return; }
    WGPUBuffer b = cf_buf(sizeof data, data);
    CfTarget tg = cf_target(8, 1, tf, 1, 0);
    WGPURenderPassEncoder rp = cf_begin(&tg);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderSetVertexBuffer(rp, 0, b, 0, WGPU_WHOLE_SIZE);
    wgpuRenderPassEncoderDraw(rp, 6, 8, 0, 0);
    cf_end(&tg, rp);
    float got[32];
    void *px = cf_pixels(&tg, 16);
    for (int i = 0; i < 32; i++) got[i] = t == 'u' ? (float)((uint32_t *)px)[i] : t == 'i' ? (float)((int32_t *)px)[i] : ((float *)px)[i];
    cf_near(NULL, got, want, 32, 1e-6f);
    free(px);
    cf_target_free(&tg);
    wgpuBufferRelease(b);
    wgpuRenderPipelineRelease(p);
}

/* A buffer per vertex and one per instance, bound at offsets. The second variant has a slot without attributes between them. */
static void layouts(uint32_t gap) {
    cf_name(gap ? "several-buffers-with-unused-slot" : "several-buffers");
    float verts[3 + 9 * 3] = {9, 9, 9}, inst[2 + 8] = {9, 9, 0, 0.1f, 0.2f, 0.3f, 0.5f, 0.4f, 0.6f, 0.8f};
    const float tri[9] = {-1, 1, 0, -1, -3, 0, 1, 1, 0};
    for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) verts[3 + i * 9 + 4 + k] = tri[i * 3 + k];
    WGPUVertexAttribute a0 = {.format = WGPUVertexFormat_Float32x3, .offset = 16, .shaderLocation = 7}, a2[2] = {{.format = WGPUVertexFormat_Float32, .offset = 0, .shaderLocation = 1}, {.format = WGPUVertexFormat_Float32x3, .offset = 4, .shaderLocation = 0}};
    WGPUVertexBufferLayout vb[3] = {{.stepMode = WGPUVertexStepMode_Vertex, .arrayStride = 36, .attributeCount = 1, .attributes = &a0},
                                    {.stepMode = WGPUVertexStepMode_Vertex, .arrayStride = 4},
                                    {.stepMode = WGPUVertexStepMode_Instance, .arrayStride = 16, .attributeCount = 2, .attributes = a2}};
    if (!gap) vb[1] = vb[2];
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl =
        "struct V { @builtin(position) p: vec4f, @location(0) c: vec3f }\n"
        "@vertex fn vs(@location(7) q: vec3f, @location(1) dx: f32, @location(0) c: vec3f) -> V { return V(vec4f(q.x + dx * 2.0, q.yz, 1.0), c); }\n"
        "@fragment fn fs(v: V) -> @location(0) vec4f { return vec4f(v.c, 1.0); }\n", .color = {WGPUTextureFormat_RGBA32Float}, .vb = vb, .nvb = 2 + gap});
    WGPUBuffer b0 = cf_buf(sizeof verts, verts), b1 = cf_buf(64, NULL), b2 = cf_buf(sizeof inst, inst);
    CfTarget t = cf_target(4, 2, WGPUTextureFormat_RGBA32Float, 1, 0);
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderSetVertexBuffer(rp, 0, b0, 12, 108);
    if (gap) wgpuRenderPassEncoderSetVertexBuffer(rp, 1, b1, 0, WGPU_WHOLE_SIZE);
    wgpuRenderPassEncoderSetVertexBuffer(rp, 1 + gap, b2, 8, WGPU_WHOLE_SIZE);
    wgpuRenderPassEncoderDraw(rp, 3, 2, 0, 0);
    cf_end(&t, rp);
    float *px = (float *)cf_pixels(&t, 16);
    cf_floats(NULL, px, 32);
    free(px);
    cf_target_free(&t);
    wgpuBufferRelease(b0); wgpuBufferRelease(b1); wgpuBufferRelease(b2);
    wgpuRenderPipelineRelease(p);
}
/* Stride 0: every vertex reads the same element. */
static void stride_zero(uint32_t i0) {
    (void)i0;
    WGPUVertexAttribute a = {.format = WGPUVertexFormat_Float32x4, .offset = 0, .shaderLocation = 0};
    WGPUVertexBufferLayout vb = {.stepMode = WGPUVertexStepMode_Vertex, .arrayStride = 0, .attributeCount = 1, .attributes = &a};
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl =
        "struct V { @builtin(position) p: vec4f, @location(0) c: vec4f }\n"
        "@vertex fn vs(@builtin(vertex_index) i: u32, @location(0) c: vec4f) -> V { return V(vec4f(f32(i / 2u) * 4.0 - 1.0, f32(i % 2u) * 4.0 - 1.0, 0.0, 1.0), c); }\n"
        "@fragment fn fs(v: V) -> @location(0) vec4f { return v.c; }\n", .color = {WGPUTextureFormat_RGBA32Float}, .vb = &vb, .nvb = 1});
    WGPUBuffer b = cf_buf(16, (float[]){1, 2, 3, 4});
    CfTarget t = cf_target(1, 1, WGPUTextureFormat_RGBA32Float, 1, 0);
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderSetVertexBuffer(rp, 0, b, 0, 16);
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
    cf_end(&t, rp);
    float *px = (float *)cf_pixels(&t, 16);
    cf_floats(NULL, px, 4);
    free(px);
    cf_target_free(&t);
    wgpuBufferRelease(b);
    wgpuRenderPipelineRelease(p);
}
/* One point per vertex on a 256x256 target, so that a pixel holds the bits of what a vertex got. */
static void vertex_bits(const char *sub, const char *type, WGPUVertexBufferLayout vb, WGPUBuffer b, uint64_t size, const uint32_t *index, uint32_t n) {
    bool half = type[strlen(type) - 1] == 'h', scalar = strstr(type, "vec") == NULL;
    char comps = scalar ? '1' : type[3], value[64], src[900];
    if (half) snprintf(value, sizeof value, scalar ? "f32(a)" : "vec%cf(a)", comps);
    else snprintf(value, sizeof value, "a");
    char wide[96];
    snprintf(wide, sizeof wide, comps == '1' ? "vec4u(bitcast<u32>(%s), 0, 0, 0)" : comps == '2' ? "vec4u(bitcast<vec2u>(%s), 0, 0)" : comps == '3' ? "vec4u(bitcast<vec3u>(%s), 0)" : "bitcast<vec4u>(%s)", value);
    snprintf(src, sizeof src,
             "%sstruct V { @builtin(position) p: vec4f, @location(0) @interpolate(flat) c: vec4u }\n"
             "@vertex fn vs(@builtin(instance_index) i: u32, @location(0) a: %s) -> V {\n"
             "  return V(vec4f((f32(i %% 256) + 0.5) / 128.0 - 1.0, 1.0 - (f32(i / 256) + 0.5) / 128.0, 0.0, 1.0), %s);\n}\n"
             "@fragment fn fs(v: V) -> @location(0) vec4u { return v.c; }\n", half ? "enable f16;\n" : "", type, wide);
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = src, .color = {WGPUTextureFormat_RGBA32Uint}, .vb = &vb, .nvb = 1, .topology = WGPUPrimitiveTopology_PointList});
    if (cf_failed()) { cf_out(sub, "no pipeline"); wgpuRenderPipelineRelease(p); return; }
    CfTarget t = cf_target(256, 256, WGPUTextureFormat_RGBA32Uint, 1, 0);
    t.clear = (WGPUColor){7, 7, 7, 7};
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderSetVertexBuffer(rp, 0, b, 4, size);
    if (index) {
        WGPUBuffer ib = cf_buf(n * 4, index);
        wgpuRenderPassEncoderSetIndexBuffer(rp, ib, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
        for (uint32_t i = 0; i < n; i++) wgpuRenderPassEncoderDrawIndexed(rp, 1, 1, i, i == 1 ? -1 : 0, i);
        wgpuBufferRelease(ib);
    } else wgpuRenderPassEncoderDraw(rp, 1, n, 0, 0);
    cf_end(&t, rp);
    uint8_t *px = cf_pixels(&t, 16);
    cf_hex(sub, px, n * 16);
    free(px);
    cf_target_free(&t);
    wgpuRenderPipelineRelease(p);
}

/* Each format with every value of its components (32-bit ones: 65536 of them), read as each type a shader may use. */
static void every_value(uint32_t n) {
    cf_name("every-%s", V[n].name);
    enum { COUNT = 65536 };
    uint32_t bytes = V[n].size ? (uint32_t)V[n].comps * V[n].size : 4, stride = (bytes + 3) & ~3u;
    uint8_t *data = calloc(1, 4 + COUNT * stride);
    cf_fill(data, 4 + COUNT * stride, n + 1);
    if (V[n].size && V[n].size < 4) for (uint32_t i = 0; i < COUNT; i++) for (uint32_t k = 0; k < V[n].comps; k++) {
        uint16_t v = (uint16_t)(i * (2 * k + 1) + k * 77);
        memcpy(data + 4 + i * stride + k * V[n].size, &v, V[n].size);
    }
    WGPUBuffer b = cf_buf(4 + COUNT * stride, data);
    WGPUVertexAttribute a = {.format = V[n].f, .offset = 0, .shaderLocation = 0};
    WGPUVertexBufferLayout vb = {.stepMode = WGPUVertexStepMode_Instance, .arrayStride = stride, .attributeCount = 1, .attributes = &a};
    static const char *const types[3][8] = {{"u32", "vec2u", "vec3u", "vec4u"}, {"i32", "vec2i", "vec3i", "vec4i"}, {"f32", "vec2f", "vec3f", "vec4f", "vec2h", "vec3h", "vec4h"}};
    const char *const *t = types[V[n].type == 'u' ? 0 : V[n].type == 'i' ? 1 : 2];
    for (int i = 0; i < 8 && t[i]; i++) vertex_bits(t[i], t[i], vb, b, COUNT * stride, NULL, COUNT);
    wgpuBufferRelease(b);
    free(data);
}

/* An index past the end of the vertex buffer, also one that only reaches into the last element. */
static void out_of_range(uint32_t i0) {
    (void)i0;
    uint32_t data[64];
    for (uint32_t i = 0; i < 64; i++) data[i] = 1000 + i;
    WGPUBuffer b = cf_buf(sizeof data, data);
    WGPUVertexAttribute a = {.format = WGPUVertexFormat_Uint32x2, .offset = 4, .shaderLocation = 0};
    WGPUVertexBufferLayout vb = {.stepMode = WGPUVertexStepMode_Vertex, .arrayStride = 16, .attributeCount = 1, .attributes = &a};
    const uint32_t index[] = {0, 1, 2, 3, 4, 5, 15, 16, 1000, 0x10000000, 0x7fffffff, 0xffffffff};
    vertex_bits("whole", "vec4u", vb, b, 64, index, 12);
    vertex_bits("cut", "vec4u", vb, b, 60, index, 12);
    vertex_bits("short", "vec4u", vb, b, 8, index, 12);
    wgpuBufferRelease(b);
}
static const CfCheck CHECKS[] = {{"format", one_format, sizeof V / sizeof V[0]}, {"several-buffers", layouts, 2}, {"stride-zero", stride_zero, 0},
                                 {"every-value", every_value, sizeof V / sizeof V[0]}, {"out-of-range", out_of_range, 0}};
CF_GROUP(cf_vertex, CHECKS, false);
