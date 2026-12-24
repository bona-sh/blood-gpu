/* Copies of every kind, checked against a copy made on the CPU; whole textures and buffers are
 * compared, so bytes that should not have been touched count too. */
#include "cf.h"

enum { MIPS = 3 };
typedef struct {
    WGPUTexture t;
    WGPUTextureDimension dim;
    uint32_t w, h, d, bytes, bw, bh;
    uint8_t *level[MIPS];
} Tex;
static uint32_t at_least_1(uint32_t v) { return v ? v : 1; }
static uint32_t blocks_x(const Tex *t, uint32_t m) { return (at_least_1(t->w >> m) + t->bw - 1) / t->bw; }
static uint32_t blocks_y(const Tex *t, uint32_t m) { return t->dim == WGPUTextureDimension_1D ? 1 : (at_least_1(t->h >> m) + t->bh - 1) / t->bh; }
static uint32_t layers(const Tex *t, uint32_t m) { return t->dim == WGPUTextureDimension_3D ? at_least_1(t->d >> m) : t->d; }
static uint32_t mip_count(const Tex *t) { return t->dim == WGPUTextureDimension_1D ? 1 : MIPS; }

static Tex tex_new(WGPUTextureFormat f, WGPUTextureDimension dim, uint32_t w, uint32_t h, uint32_t d, uint32_t bytes, uint32_t bw, uint32_t seed) {
    Tex t = {.dim = dim, .w = w, .h = h, .d = d, .bytes = bytes, .bw = bw, .bh = bw};
    WGPUTextureDescriptor td = {.usage = WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst | WGPUTextureUsage_TextureBinding, .dimension = dim, .size = {w, h, d}, .format = f, .mipLevelCount = mip_count(&t), .sampleCount = 1};
    t.t = wgpuDeviceCreateTexture(g.device, &td);
    for (uint32_t m = 0; m < mip_count(&t); m++) {
        uint32_t x = blocks_x(&t, m), y = blocks_y(&t, m), z = layers(&t, m);
        t.level[m] = calloc((size_t)x * y * z, bytes);
        if (!seed) continue;
        cf_fill(t.level[m], (size_t)x * y * z * bytes, seed + m);
        cf_write(t.t, m, 0, 0, 0, 0, t.level[m], x * bytes, y, x * bw, y * t.bh, z);
    }
    return t;
}
static void tex_check(const char *sub, Tex *t, bool release) {
    for (uint32_t m = 0; m < mip_count(t); m++) {
        uint32_t x = blocks_x(t, m), y = blocks_y(t, m), z = layers(t, m);
        uint8_t *got = cf_read(t->t, WGPUTextureAspect_All, m, 0, 0, 0, x * t->bw, y * t->bh, z, x * t->bytes, y);
        char s[80];
        snprintf(s, sizeof s, "%s%smip%u", sub ? sub : "", sub ? "/" : "", m);
        cf_expect(s, got, t->level[m], (size_t)x * y * z * t->bytes);
        free(got);
        if (release) free(t->level[m]);
    }
    if (release) wgpuTextureRelease(t->t);
}
/* Rows between a linear layout and the model. Sizes in blocks. */
static void rows(Tex *t, uint32_t m, WGPUOrigin3D o, uint8_t *buf, uint64_t off, uint32_t bpr, uint32_t rpi, uint32_t w, uint32_t h, uint32_t d, bool to_texture) {
    uint32_t x = blocks_x(t, m), y = blocks_y(t, m);
    for (uint32_t k = 0; k < d; k++) for (uint32_t j = 0; j < h; j++) {
        uint8_t *a = t->level[m] + (((size_t)(o.z + k) * y + o.y / t->bh + j) * x + o.x / t->bw) * t->bytes, *b = buf + off + ((size_t)k * rpi + j) * bpr;
        memcpy(to_texture ? a : b, to_texture ? b : a, (size_t)w * t->bytes);
    }
}

typedef struct {
    const char *name;
    uint32_t tex;                              /* which texture below */
    uint32_t mip; WGPUOrigin3D o; WGPUExtent3D e;
    uint64_t off; uint32_t bpr, rpi;           /* rpi in block rows */
} Region;
static Tex region_texture(uint32_t kind, uint32_t seed) {
    switch (kind) {
    case 0: return tex_new(WGPUTextureFormat_RGBA8Unorm, WGPUTextureDimension_2D, 20, 12, 4, 4, 1, seed);
    case 1: return tex_new(WGPUTextureFormat_R8Uint, WGPUTextureDimension_2D, 13, 7, 2, 1, 1, seed);
    case 2: return tex_new(WGPUTextureFormat_RGBA16Uint, WGPUTextureDimension_3D, 10, 9, 8, 8, 1, seed);
    case 3: return tex_new(WGPUTextureFormat_R32Uint, WGPUTextureDimension_1D, 40, 1, 1, 4, 1, seed);
    case 4: return tex_new(WGPUTextureFormat_BC1RGBAUnorm, WGPUTextureDimension_2D, 20, 12, 3, 8, 4, seed);
    default: return tex_new(WGPUTextureFormat_RGBA32Uint, WGPUTextureDimension_2D, 9, 5, 1, 16, 1, seed);
    }
}
#define UNDEF WGPU_COPY_STRIDE_UNDEFINED
static const Region REGIONS[] = {
    {"whole", 0, 0, {0, 0, 0}, {20, 12, 4}, 0, 256, 12}, {"corner", 0, 0, {15, 9, 3}, {5, 3, 1}, 512, 256, 3}, {"offset-and-gaps", 0, 0, {3, 2, 1}, {7, 5, 2}, 36, 512, 9},
    {"mip1", 0, 1, {2, 1, 0}, {8, 5, 4}, 4, 256, 5}, {"mip2-last", 0, 2, {4, 2, 3}, {1, 1, 1}, 0, UNDEF, UNDEF}, {"one-row", 0, 0, {1, 11, 2}, {19, 1, 1}, 8, UNDEF, UNDEF},
    {"rows-undefined", 0, 0, {0, 0, 2}, {20, 12, 1}, 0, 256, UNDEF}, {"r8-odd", 1, 0, {3, 1, 0}, {9, 6, 2}, 7, 256, 7}, {"r8-mip", 1, 1, {1, 1, 1}, {5, 2, 1}, 3, 256, 2},
    {"3d-slices", 2, 0, {1, 2, 3}, {8, 6, 4}, 16, 256, 7}, {"3d-mip", 2, 1, {0, 0, 1}, {5, 4, 3}, 0, 256, 4}, {"3d-slices-seeded", 2, 0, {1, 2, 3}, {8, 6, 4}, 16, 256, 7}, {"3d-whole", 2, 0, {0, 0, 0}, {10, 9, 8}, 0, 256, 9},
    {"1d", 3, 0, {5, 0, 0}, {30, 1, 1}, 12, UNDEF, UNDEF}, {"bc1-blocks", 4, 0, {4, 4, 1}, {12, 8, 2}, 8, 256, 3}, {"bc1-mip1", 4, 1, {4, 0, 0}, {8, 8, 3}, 0, 256, 2}, {"bc1-mip2", 4, 2, {0, 0, 2}, {8, 4, 1}, 0, 256, 1},
    {"rgba32", 5, 0, {2, 1, 0}, {7, 4, 1}, 48, 256, 4}, {"empty-width", 0, 0, {3, 3, 1}, {0, 4, 1}, 0, 256, 4}, {"empty-depth", 0, 0, {3, 3, 1}, {4, 4, 0}, 0, 256, 4}};
enum { NREGIONS = sizeof REGIONS / sizeof REGIONS[0], BYTES = 32768 };

static void region(uint32_t n, int how) {
    const Region *r = &REGIONS[n];
    static const char *const HOW[] = {"buffer-to-texture", "texture-to-buffer", "write-texture"};
    cf_name("%s/%s", HOW[how], r->name);
    if (r->tex == 4 && !cf_has(WGPUFeatureName_TextureCompressionBC)) { cf_out(NULL, "no bc"); return; }
    Tex t = region_texture(r->tex, how == 1 ? 50 + n : n % 2 && !strstr(r->name, "seeded") ? 0 : 90);
    uint32_t w = (r->e.width + t.bw - 1) / t.bw, h = (r->e.height + t.bh - 1) / t.bh, d = r->e.depthOrArrayLayers, rpi = r->rpi == UNDEF ? h : r->rpi, bpr = r->bpr == UNDEF ? w * t.bytes : r->bpr;
    uint32_t given = r->bpr;
    if (how == 2) { given = r->bpr == UNDEF ? UNDEF : w * t.bytes + 5; bpr = given == UNDEF ? bpr : given; }   /* writeTexture takes any row pitch */
    uint8_t *mem = malloc(BYTES);
    cf_fill(mem, BYTES, 1000 + n);
    WGPUTexelCopyTextureInfo ti = {.texture = t.t, .mipLevel = r->mip, .origin = r->o, .aspect = WGPUTextureAspect_All};
    WGPUTexelCopyBufferLayout l = {.offset = r->off, .bytesPerRow = given, .rowsPerImage = r->rpi};
    if (how == 2) wgpuQueueWriteTexture(g.queue, &ti, mem, BYTES, &l, &r->e);
    else {
        WGPUBuffer b = cf_buf(BYTES, mem);
        WGPUTexelCopyBufferInfo bi = {.buffer = b, .layout = l};
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
        if (how == 0) wgpuCommandEncoderCopyBufferToTexture(e, &bi, &ti, &r->e); else wgpuCommandEncoderCopyTextureToBuffer(e, &ti, &bi, &r->e);
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
        wgpuCommandEncoderRelease(e);
        if (cf_pending_errors()) { cf_out(NULL, "not allowed"); wgpuCommandBufferRelease(cb); return; }
        wgpuQueueSubmit(g.queue, 1, &cb);
        wgpuCommandBufferRelease(cb);
        if (how == 1) {
            rows(&t, r->mip, r->o, mem, r->off, bpr, rpi, w, h, d, false);
            uint8_t *got = bt_read_buffer(&g, b, 0, BYTES);
            cf_expect("buffer", got, mem, BYTES);
            free(got);
        }
        wgpuBufferRelease(b);
    }
    if (how != 1) rows(&t, r->mip, r->o, mem, r->off, bpr, rpi, w, h, d, true);
    free(mem);
    if (how == 1) { for (uint32_t m = 0; m < mip_count(&t); m++) free(t.level[m]); wgpuTextureRelease(t.t); } else tex_check(NULL, &t, true);
}
static void buffer_to_texture(uint32_t n) { region(n, 0); }
static void texture_to_buffer(uint32_t n) { region(n, 1); }
static void write_texture(uint32_t n) { region(n, 2); }

static void texture_to_texture(uint32_t n) {
    static const struct { const char *name; uint32_t a, b; uint32_t ma, mb; WGPUOrigin3D oa, ob; WGPUExtent3D e; } C[] = {
        {"whole", 0, 0, 0, 0, {0, 0, 0}, {0, 0, 0}, {20, 12, 4}}, {"part", 0, 0, 0, 0, {3, 2, 1}, {9, 6, 2}, {8, 5, 2}}, {"mip-to-mip", 0, 0, 0, 1, {10, 4, 0}, {1, 1, 1}, {9, 5, 3}},
        {"3d", 2, 2, 0, 0, {1, 1, 2}, {0, 3, 4}, {9, 6, 4}}, {"3d-mip", 2, 2, 1, 0, {0, 0, 0}, {5, 5, 4}, {5, 4, 4}}, {"bc1", 4, 4, 0, 0, {4, 0, 0}, {8, 4, 1}, {12, 8, 2}}, {"bc1-mip", 4, 4, 1, 0, {0, 0, 1}, {0, 0, 0}, {8, 4, 2}}, {"r8", 1, 1, 0, 0, {1, 1, 0}, {4, 0, 0}, {9, 6, 2}}};
    if (n == 8) {
        /* Layers of one texture. */
        cf_name("texture-to-texture/same-texture");
        Tex t = region_texture(0, 5);
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
        wgpuCommandEncoderCopyTextureToTexture(e, &(WGPUTexelCopyTextureInfo){.texture = t.t, .origin = {2, 2, 0}, .aspect = WGPUTextureAspect_All}, &(WGPUTexelCopyTextureInfo){.texture = t.t, .origin = {5, 1, 3}, .aspect = WGPUTextureAspect_All}, &(WGPUExtent3D){10, 8, 1});
        bt_submit(&g, e);
        uint8_t *tmp = malloc(10 * 8 * 4);
        rows(&t, 0, (WGPUOrigin3D){2, 2, 0}, tmp, 0, 40, 8, 10, 8, 1, false);
        rows(&t, 0, (WGPUOrigin3D){5, 1, 3}, tmp, 0, 40, 8, 10, 8, 1, true);
        free(tmp);
        tex_check(NULL, &t, true);
        return;
    }
    cf_name("texture-to-texture/%s", C[n].name);
    if (C[n].a == 4 && !cf_has(WGPUFeatureName_TextureCompressionBC)) { cf_out(NULL, "no bc"); return; }
    Tex a = region_texture(C[n].a, 11), b = region_texture(C[n].b, 22);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    wgpuCommandEncoderCopyTextureToTexture(e, &(WGPUTexelCopyTextureInfo){.texture = a.t, .mipLevel = C[n].ma, .origin = C[n].oa, .aspect = WGPUTextureAspect_All}, &(WGPUTexelCopyTextureInfo){.texture = b.t, .mipLevel = C[n].mb, .origin = C[n].ob, .aspect = WGPUTextureAspect_All}, &C[n].e);
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
    wgpuCommandEncoderRelease(e);
    if (cf_pending_errors()) { cf_out(NULL, "not allowed"); wgpuCommandBufferRelease(cb); return; }
    wgpuQueueSubmit(g.queue, 1, &cb);
    wgpuCommandBufferRelease(cb);
    uint32_t w = (C[n].e.width + a.bw - 1) / a.bw, h = (C[n].e.height + a.bh - 1) / a.bh, d = C[n].e.depthOrArrayLayers;
    uint8_t *tmp = malloc((size_t)w * h * d * a.bytes);
    rows(&a, C[n].ma, C[n].oa, tmp, 0, w * a.bytes, h, w, h, d, false);
    rows(&b, C[n].mb, C[n].ob, tmp, 0, w * a.bytes, h, w, h, d, true);
    free(tmp);
    tex_check(NULL, &b, true);
    tex_check("source", &a, true);
}

static void buffer_to_buffer(uint32_t i0) {
    (void)i0;
    static const struct { uint32_t so, d, n; } C[] = {{0, 0, 4096}, {4, 8, 100}, {4092, 0, 4}, {128, 3000, 1096}, {16, 16, 0}, {1000, 2004, 512}};
    uint8_t a[4096], w[4096];
    for (int i = 0; i < 6; i++) {
        cf_fill(a, sizeof a, 1);
        cf_fill(w, sizeof w, 2);
        WGPUBuffer s = cf_buf(sizeof a, a), d = cf_buf(sizeof w, w);
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
        wgpuCommandEncoderCopyBufferToBuffer(e, s, C[i].so, d, C[i].d, C[i].n);
        bt_submit(&g, e);
        memcpy(w + C[i].d, a + C[i].so, C[i].n);
        uint8_t *got = bt_read_buffer(&g, d, 0, sizeof w);
        char sub[8];
        snprintf(sub, sizeof sub, "%d", i);
        cf_expect(sub, got, w, sizeof w);
        free(got);
        wgpuBufferRelease(s); wgpuBufferRelease(d);
    }
}
static void clear_buffer(uint32_t i0) {
    (void)i0;
    static const struct { uint64_t o, n; } C[] = {{0, WGPU_WHOLE_SIZE}, {8, 16}, {1020, 4}, {512, WGPU_WHOLE_SIZE}};
    for (int i = 0; i < 4; i++) {
        uint8_t w[1024];
        cf_fill(w, sizeof w, 3);
        WGPUBuffer b = cf_buf(sizeof w, w);
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
        wgpuCommandEncoderClearBuffer(e, b, C[i].o, C[i].n);
        bt_submit(&g, e);
        memset(w + C[i].o, 0, C[i].n == WGPU_WHOLE_SIZE ? sizeof w - C[i].o : C[i].n);
        uint8_t *got = bt_read_buffer(&g, b, 0, sizeof w);
        char sub[8];
        snprintf(sub, sizeof sub, "%d", i);
        cf_expect(sub, got, w, sizeof w);
        free(got);
        wgpuBufferRelease(b);
    }
}
static void clear_texture(uint32_t n) {
    static const struct { const char *name; uint32_t tex; WGPUImageSubresourceRange r; } C[] = {
        {"all", 0, {WGPUTextureAspect_All, 0, WGPU_MIP_LEVEL_COUNT_UNDEFINED, 0, WGPU_ARRAY_LAYER_COUNT_UNDEFINED}}, {"some", 0, {WGPUTextureAspect_All, 1, 1, 1, 2}}, {"3d", 2, {WGPUTextureAspect_All, 0, 2, 0, 1}}, {"bc1", 4, {WGPUTextureAspect_All, 1, 2, 0, 3}}};
    cf_name("clear-texture/%s", C[n].name);
    if (!cf_has(WGPUNativeFeature_ClearTexture) || (n == 3 && !cf_has(WGPUFeatureName_TextureCompressionBC))) { cf_out(NULL, "not supported"); return; }
    Tex t = region_texture(C[n].tex, 7);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    wgpuCommandEncoderClearTexture(e, t.t, &C[n].r);
    bt_submit(&g, e);
    for (uint32_t m = C[n].r.baseMipLevel; m < MIPS && m - C[n].r.baseMipLevel < C[n].r.mipLevelCount; m++) {
        size_t layer = (size_t)blocks_x(&t, m) * blocks_y(&t, m) * t.bytes;
        uint32_t base = t.dim == WGPUTextureDimension_3D ? 0 : C[n].r.baseArrayLayer, count = t.dim == WGPUTextureDimension_3D ? layers(&t, m) : C[n].r.arrayLayerCount == WGPU_ARRAY_LAYER_COUNT_UNDEFINED ? t.d - base : C[n].r.arrayLayerCount;
        memset(t.level[m] + base * layer, 0, count * layer);
    }
    tex_check(NULL, &t, true);
}
/* Stencil of one layer and mip at a time, with a row pitch on both sides. */
static void stencil_layers(uint32_t i0) {
    (void)i0;
    WGPUTexture t = cf_tex(16, 8, 2, 2, WGPUTextureFormat_Depth24PlusStencil8, WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst | WGPUTextureUsage_RenderAttachment);
    uint8_t px[128];
    cf_fill(px, sizeof px, 4);
    cf_write(t, 1, 0, 0, 1, WGPUTextureAspect_StencilOnly, px, 32, 4, 8, 4, 1);
    uint8_t *got = cf_read(t, WGPUTextureAspect_StencilOnly, 1, 0, 0, 1, 8, 4, 1, 8, 4), want[32];
    for (int i = 0; i < 4; i++) memcpy(want + i * 8, px + i * 32, 8);
    cf_expect("written", got, want, 32);
    free(got);
    got = cf_read(t, WGPUTextureAspect_StencilOnly, 0, 0, 0, 0, 16, 8, 2, 16, 8);
    cf_expect("untouched", got, (uint8_t[256]){0}, 256);
    free(got);
    wgpuTextureRelease(t);
}
static void large(uint32_t i0) {
    (void)i0;
    size_t bytes = 2048 * 2048 * 4;
    uint8_t *in = malloc(bytes);
    cf_fill(in, bytes, 77);
    WGPUTexture a = cf_tex(2048, 2048, 1, 1, WGPUTextureFormat_RGBA8Uint, WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst), b = cf_tex(2048, 2048, 1, 1, WGPUTextureFormat_RGBA8Uint, WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst);
    cf_write(a, 0, 0, 0, 0, 0, in, 8192, 2048, 2048, 2048, 1);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    wgpuCommandEncoderCopyTextureToTexture(e, &(WGPUTexelCopyTextureInfo){.texture = a, .aspect = WGPUTextureAspect_All}, &(WGPUTexelCopyTextureInfo){.texture = b, .aspect = WGPUTextureAspect_All}, &(WGPUExtent3D){2048, 2048, 1});
    bt_submit(&g, e);
    uint8_t *got = cf_read(b, 0, 0, 0, 0, 0, 2048, 2048, 1, 8192, 2048);
    cf_expect(NULL, got, in, bytes);
    free(got); free(in);
    wgpuTextureRelease(a); wgpuTextureRelease(b);
}

static const CfCheck CHECKS[] = {{"buffer-to-buffer", buffer_to_buffer, 0}, {"buffer-to-texture", buffer_to_texture, NREGIONS}, {"texture-to-buffer", texture_to_buffer, NREGIONS}, {"write-texture", write_texture, NREGIONS},
                                 {"texture-to-texture", texture_to_texture, 9}, {"clear-buffer", clear_buffer, 0}, {"clear-texture", clear_texture, 4}, {"stencil-layers", stencil_layers, 0}, {"large", large, 0}};
CF_GROUP(cf_copy, CHECKS, false);
