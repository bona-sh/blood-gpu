/* Every texture format: what it can be used for, exact copies, decoding, filtering, rendering,
 * blending and storage writes. Depth and stencil formats have their own checks at the end. */
#include "cf.h"

const CfFormat cf_format_table[] = {
    {"r8unorm", WGPUTextureFormat_R8Unorm, 1, 1, 1, 1, 'n', 0},
    {"r8snorm", WGPUTextureFormat_R8Snorm, 1, 1, 1, 1, 's', 0},
    {"r8uint", WGPUTextureFormat_R8Uint, 1, 1, 1, 1, 'u', 0},
    {"r8sint", WGPUTextureFormat_R8Sint, 1, 1, 1, 1, 'i', 0},
    {"rg8unorm", WGPUTextureFormat_RG8Unorm, 1, 1, 2, 2, 'n', 0},
    {"rg8snorm", WGPUTextureFormat_RG8Snorm, 1, 1, 2, 2, 's', 0},
    {"rg8uint", WGPUTextureFormat_RG8Uint, 1, 1, 2, 2, 'u', 0},
    {"rg8sint", WGPUTextureFormat_RG8Sint, 1, 1, 2, 2, 'i', 0},
    {"rgba8unorm", WGPUTextureFormat_RGBA8Unorm, 1, 1, 4, 4, 'n', 0},
    {"rgba8snorm", WGPUTextureFormat_RGBA8Snorm, 1, 1, 4, 4, 's', 0},
    {"rgba8uint", WGPUTextureFormat_RGBA8Uint, 1, 1, 4, 4, 'u', 0},
    {"rgba8sint", WGPUTextureFormat_RGBA8Sint, 1, 1, 4, 4, 'i', 0},
    {"r16unorm", WGPUTextureFormat_R16Unorm, 1, 1, 2, 1, 'n', WGPUNativeFeature_TextureFormat16bitNorm},
    {"r16snorm", WGPUTextureFormat_R16Snorm, 1, 1, 2, 1, 's', WGPUNativeFeature_TextureFormat16bitNorm},
    {"r16uint", WGPUTextureFormat_R16Uint, 1, 1, 2, 1, 'u', 0},
    {"r16sint", WGPUTextureFormat_R16Sint, 1, 1, 2, 1, 'i', 0},
    {"r16float", WGPUTextureFormat_R16Float, 1, 1, 2, 1, 'f', 0},
    {"rg16unorm", WGPUTextureFormat_RG16Unorm, 1, 1, 4, 2, 'n', WGPUNativeFeature_TextureFormat16bitNorm},
    {"rg16snorm", WGPUTextureFormat_RG16Snorm, 1, 1, 4, 2, 's', WGPUNativeFeature_TextureFormat16bitNorm},
    {"rg16uint", WGPUTextureFormat_RG16Uint, 1, 1, 4, 2, 'u', 0},
    {"rg16sint", WGPUTextureFormat_RG16Sint, 1, 1, 4, 2, 'i', 0},
    {"rg16float", WGPUTextureFormat_RG16Float, 1, 1, 4, 2, 'f', 0},
    {"rgba16unorm", WGPUTextureFormat_RGBA16Unorm, 1, 1, 8, 4, 'n', WGPUNativeFeature_TextureFormat16bitNorm},
    {"rgba16snorm", WGPUTextureFormat_RGBA16Snorm, 1, 1, 8, 4, 's', WGPUNativeFeature_TextureFormat16bitNorm},
    {"rgba16uint", WGPUTextureFormat_RGBA16Uint, 1, 1, 8, 4, 'u', 0},
    {"rgba16sint", WGPUTextureFormat_RGBA16Sint, 1, 1, 8, 4, 'i', 0},
    {"rgba16float", WGPUTextureFormat_RGBA16Float, 1, 1, 8, 4, 'f', 0},
    {"r32uint", WGPUTextureFormat_R32Uint, 1, 1, 4, 1, 'u', 0},
    {"r32sint", WGPUTextureFormat_R32Sint, 1, 1, 4, 1, 'i', 0},
    {"r32float", WGPUTextureFormat_R32Float, 1, 1, 4, 1, 'f', 0},
    {"rg32uint", WGPUTextureFormat_RG32Uint, 1, 1, 8, 2, 'u', 0},
    {"rg32sint", WGPUTextureFormat_RG32Sint, 1, 1, 8, 2, 'i', 0},
    {"rg32float", WGPUTextureFormat_RG32Float, 1, 1, 8, 2, 'f', 0},
    {"rgba32uint", WGPUTextureFormat_RGBA32Uint, 1, 1, 16, 4, 'u', 0},
    {"rgba32sint", WGPUTextureFormat_RGBA32Sint, 1, 1, 16, 4, 'i', 0},
    {"rgba32float", WGPUTextureFormat_RGBA32Float, 1, 1, 16, 4, 'f', 0},
    {"rgba8unorm-srgb", WGPUTextureFormat_RGBA8UnormSrgb, 1, 1, 4, 4, 'n', 0},
    {"bgra8unorm", WGPUTextureFormat_BGRA8Unorm, 1, 1, 4, 4, 'n', 0},
    {"bgra8unorm-srgb", WGPUTextureFormat_BGRA8UnormSrgb, 1, 1, 4, 4, 'n', 0},
    {"rgb10a2unorm", WGPUTextureFormat_RGB10A2Unorm, 1, 1, 4, 4, 'n', 0},
    {"rgb10a2uint", WGPUTextureFormat_RGB10A2Uint, 1, 1, 4, 4, 'u', 0},
    {"rg11b10ufloat", WGPUTextureFormat_RG11B10Ufloat, 1, 1, 4, 3, 'f', 0},
    {"rgb9e5ufloat", WGPUTextureFormat_RGB9E5Ufloat, 1, 1, 4, 3, 'f', 0},
    {"bc1-rgba-unorm", WGPUTextureFormat_BC1RGBAUnorm, 4, 4, 8, 4, 'c', WGPUFeatureName_TextureCompressionBC},
    {"bc1-rgba-unorm-srgb", WGPUTextureFormat_BC1RGBAUnormSrgb, 4, 4, 8, 4, 'c', WGPUFeatureName_TextureCompressionBC},
    {"bc2-rgba-unorm", WGPUTextureFormat_BC2RGBAUnorm, 4, 4, 16, 4, 'c', WGPUFeatureName_TextureCompressionBC},
    {"bc2-rgba-unorm-srgb", WGPUTextureFormat_BC2RGBAUnormSrgb, 4, 4, 16, 4, 'c', WGPUFeatureName_TextureCompressionBC},
    {"bc3-rgba-unorm", WGPUTextureFormat_BC3RGBAUnorm, 4, 4, 16, 4, 'c', WGPUFeatureName_TextureCompressionBC},
    {"bc3-rgba-unorm-srgb", WGPUTextureFormat_BC3RGBAUnormSrgb, 4, 4, 16, 4, 'c', WGPUFeatureName_TextureCompressionBC},
    {"bc4-r-unorm", WGPUTextureFormat_BC4RUnorm, 4, 4, 8, 1, 'c', WGPUFeatureName_TextureCompressionBC},
    {"bc4-r-snorm", WGPUTextureFormat_BC4RSnorm, 4, 4, 8, 1, 'c', WGPUFeatureName_TextureCompressionBC},
    {"bc5-rg-unorm", WGPUTextureFormat_BC5RGUnorm, 4, 4, 16, 2, 'c', WGPUFeatureName_TextureCompressionBC},
    {"bc5-rg-snorm", WGPUTextureFormat_BC5RGSnorm, 4, 4, 16, 2, 'c', WGPUFeatureName_TextureCompressionBC},
    {"bc6h-rgb-ufloat", WGPUTextureFormat_BC6HRGBUfloat, 4, 4, 16, 3, 'c', WGPUFeatureName_TextureCompressionBC},
    {"bc6h-rgb-float", WGPUTextureFormat_BC6HRGBFloat, 4, 4, 16, 3, 'c', WGPUFeatureName_TextureCompressionBC},
    {"bc7-rgba-unorm", WGPUTextureFormat_BC7RGBAUnorm, 4, 4, 16, 4, 'c', WGPUFeatureName_TextureCompressionBC},
    {"bc7-rgba-unorm-srgb", WGPUTextureFormat_BC7RGBAUnormSrgb, 4, 4, 16, 4, 'c', WGPUFeatureName_TextureCompressionBC},
    {"etc2-rgb8unorm", WGPUTextureFormat_ETC2RGB8Unorm, 4, 4, 8, 3, 'c', WGPUFeatureName_TextureCompressionETC2},
    {"etc2-rgb8unorm-srgb", WGPUTextureFormat_ETC2RGB8UnormSrgb, 4, 4, 8, 3, 'c', WGPUFeatureName_TextureCompressionETC2},
    {"etc2-rgb8a1unorm", WGPUTextureFormat_ETC2RGB8A1Unorm, 4, 4, 8, 4, 'c', WGPUFeatureName_TextureCompressionETC2},
    {"etc2-rgb8a1unorm-srgb", WGPUTextureFormat_ETC2RGB8A1UnormSrgb, 4, 4, 8, 4, 'c', WGPUFeatureName_TextureCompressionETC2},
    {"etc2-rgba8unorm", WGPUTextureFormat_ETC2RGBA8Unorm, 4, 4, 16, 4, 'c', WGPUFeatureName_TextureCompressionETC2},
    {"etc2-rgba8unorm-srgb", WGPUTextureFormat_ETC2RGBA8UnormSrgb, 4, 4, 16, 4, 'c', WGPUFeatureName_TextureCompressionETC2},
    {"eac-r11unorm", WGPUTextureFormat_EACR11Unorm, 4, 4, 8, 1, 'c', WGPUFeatureName_TextureCompressionETC2},
    {"eac-r11snorm", WGPUTextureFormat_EACR11Snorm, 4, 4, 8, 1, 'c', WGPUFeatureName_TextureCompressionETC2},
    {"eac-rg11unorm", WGPUTextureFormat_EACRG11Unorm, 4, 4, 16, 2, 'c', WGPUFeatureName_TextureCompressionETC2},
    {"eac-rg11snorm", WGPUTextureFormat_EACRG11Snorm, 4, 4, 16, 2, 'c', WGPUFeatureName_TextureCompressionETC2},
    {"astc-4x4-unorm", WGPUTextureFormat_ASTC4x4Unorm, 4, 4, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-4x4-unorm-srgb", WGPUTextureFormat_ASTC4x4UnormSrgb, 4, 4, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-5x4-unorm", WGPUTextureFormat_ASTC5x4Unorm, 5, 4, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-5x4-unorm-srgb", WGPUTextureFormat_ASTC5x4UnormSrgb, 5, 4, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-5x5-unorm", WGPUTextureFormat_ASTC5x5Unorm, 5, 5, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-5x5-unorm-srgb", WGPUTextureFormat_ASTC5x5UnormSrgb, 5, 5, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-6x5-unorm", WGPUTextureFormat_ASTC6x5Unorm, 6, 5, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-6x5-unorm-srgb", WGPUTextureFormat_ASTC6x5UnormSrgb, 6, 5, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-6x6-unorm", WGPUTextureFormat_ASTC6x6Unorm, 6, 6, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-6x6-unorm-srgb", WGPUTextureFormat_ASTC6x6UnormSrgb, 6, 6, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-8x5-unorm", WGPUTextureFormat_ASTC8x5Unorm, 8, 5, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-8x5-unorm-srgb", WGPUTextureFormat_ASTC8x5UnormSrgb, 8, 5, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-8x6-unorm", WGPUTextureFormat_ASTC8x6Unorm, 8, 6, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-8x6-unorm-srgb", WGPUTextureFormat_ASTC8x6UnormSrgb, 8, 6, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-8x8-unorm", WGPUTextureFormat_ASTC8x8Unorm, 8, 8, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-8x8-unorm-srgb", WGPUTextureFormat_ASTC8x8UnormSrgb, 8, 8, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-10x5-unorm", WGPUTextureFormat_ASTC10x5Unorm, 10, 5, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-10x5-unorm-srgb", WGPUTextureFormat_ASTC10x5UnormSrgb, 10, 5, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-10x6-unorm", WGPUTextureFormat_ASTC10x6Unorm, 10, 6, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-10x6-unorm-srgb", WGPUTextureFormat_ASTC10x6UnormSrgb, 10, 6, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-10x8-unorm", WGPUTextureFormat_ASTC10x8Unorm, 10, 8, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-10x8-unorm-srgb", WGPUTextureFormat_ASTC10x8UnormSrgb, 10, 8, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-10x10-unorm", WGPUTextureFormat_ASTC10x10Unorm, 10, 10, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-10x10-unorm-srgb", WGPUTextureFormat_ASTC10x10UnormSrgb, 10, 10, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-12x10-unorm", WGPUTextureFormat_ASTC12x10Unorm, 12, 10, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-12x10-unorm-srgb", WGPUTextureFormat_ASTC12x10UnormSrgb, 12, 10, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-12x12-unorm", WGPUTextureFormat_ASTC12x12Unorm, 12, 12, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
    {"astc-12x12-unorm-srgb", WGPUTextureFormat_ASTC12x12UnormSrgb, 12, 12, 16, 4, 'c', WGPUFeatureName_TextureCompressionASTC},
};
const uint32_t cf_format_count = sizeof cf_format_table / sizeof cf_format_table[0];

void cf_fill(uint8_t *p, size_t n, uint32_t seed) { uint32_t s = seed * 2654435761u + 1; for (size_t i = 0; i < n; i++) p[i] = (uint8_t)(bt_rand(&s) >> 11); }

static float small_float(uint32_t v, int mant) {   /* 5-bit exponent, no sign */
    uint32_t e = v >> mant, m = v & ((1u << mant) - 1);
    if (e == 31) return m ? NAN : INFINITY;
    return e ? ldexpf(1.0f + (float)m / (float)(1u << mant), (int)e - 15) : ldexpf((float)m / (float)(1u << mant), -14);
}
float cf_half(uint16_t h) { float f = small_float(h & 0x7fff, 10); return h & 0x8000 ? -f : f; }
static float from_srgb(float c) { return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f); }

bool cf_decode(const CfFormat *f, const uint8_t *t, float o[4]) {
    o[0] = o[1] = o[2] = 0;
    o[3] = 1;
    uint32_t w;
    memcpy(&w, t, f->bytes < 4 ? f->bytes : 4);
    switch (f->format) {
    case WGPUTextureFormat_RGB10A2Unorm:
        for (int i = 0; i < 3; i++) o[i] = (float)(w >> (10 * i) & 1023) / 1023.0f;
        o[3] = (float)(w >> 30) / 3.0f;
        return true;
    case WGPUTextureFormat_RGB10A2Uint:
        for (int i = 0; i < 3; i++) o[i] = (float)(w >> (10 * i) & 1023);
        o[3] = (float)(w >> 30);
        return true;
    case WGPUTextureFormat_RG11B10Ufloat:
        o[0] = small_float(w & 2047, 6); o[1] = small_float(w >> 11 & 2047, 6); o[2] = small_float(w >> 22, 5);
        return true;
    case WGPUTextureFormat_RGB9E5Ufloat:
        for (int i = 0; i < 3; i++) o[i] = ldexpf((float)(w >> (9 * i) & 511), (int)(w >> 27) - 15 - 9);
        return true;
    default: break;
    }
    if (f->type == 'c') return false;
    int size = f->bytes / f->comps;
    for (int i = 0; i < f->comps; i++) {
        uint32_t v = 0;
        memcpy(&v, t + i * size, (size_t)size);
        int32_t sv = size == 1 ? (int8_t)v : size == 2 ? (int16_t)v : (int32_t)v;
        float top = size == 1 ? 255.0f : 65535.0f, stop = size == 1 ? 127.0f : 32767.0f;
        switch (f->type) {
        case 'n': o[i] = (float)v / top; break;
        case 's': o[i] = fmaxf((float)sv / stop, -1); break;
        case 'u': o[i] = (float)v; break;
        case 'i': o[i] = (float)sv; break;
        default: if (size == 2) o[i] = cf_half((uint16_t)v); else memcpy(&o[i], &v, 4);
        }
    }
    bool srgb = f->format == WGPUTextureFormat_RGBA8UnormSrgb || f->format == WGPUTextureFormat_BGRA8UnormSrgb;
    if (f->format == WGPUTextureFormat_BGRA8Unorm || f->format == WGPUTextureFormat_BGRA8UnormSrgb) { float r = o[0]; o[0] = o[2]; o[2] = r; }
    if (srgb) for (int i = 0; i < 3; i++) o[i] = from_srgb(o[i]);
    return true;
}

static bool can_create(WGPUTextureFormat f, uint32_t w, uint32_t h, uint32_t d, WGPUTextureDimension dim, uint32_t samples, WGPUTextureUsage usage) {
    cf_failed();
    WGPUTextureDescriptor td = {.usage = usage, .dimension = dim, .size = {w, h, d}, .format = f, .mipLevelCount = 1, .sampleCount = samples};
    WGPUTexture t = wgpuDeviceCreateTexture(g.device, &td);
    bool ok = !cf_failed();
    wgpuTextureRelease(t);
    return ok;
}
static const char *kind(const CfFormat *f) { return f->type == 'u' ? "u32" : f->type == 'i' ? "i32" : "f32"; }

/* What the format allows on this device. */
static void caps_line(const char *sub, WGPUTextureFormat f, uint32_t w, uint32_t h) {
    const WGPUTextureUsage R = WGPUTextureUsage_RenderAttachment, B = WGPUTextureUsage_TextureBinding;
    cf_out(sub, "copy+bind %d, render %d, storage %d, msaa4 %d, msaa2 %d, msaa8 %d, 1d %d, 3d %d",
           can_create(f, w, h, 1, WGPUTextureDimension_2D, 1, WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc | B),
           can_create(f, w, h, 1, WGPUTextureDimension_2D, 1, R), can_create(f, w, h, 1, WGPUTextureDimension_2D, 1, WGPUTextureUsage_StorageBinding),
           can_create(f, w, h, 1, WGPUTextureDimension_2D, 4, R | B), can_create(f, w, h, 1, WGPUTextureDimension_2D, 2, R | B), can_create(f, w, h, 1, WGPUTextureDimension_2D, 8, R | B),
           can_create(f, w, 1, 1, WGPUTextureDimension_1D, 1, B), can_create(f, w, h, 4, WGPUTextureDimension_3D, 1, B));
}

static void color_format(uint32_t n) {
    const CfFormat *f = &cf_format_table[n];
    cf_name("%s", f->name);
    if (!cf_has(f->feature)) { cf_out(NULL, "needs feature 0x%x", f->feature); return; }
    const uint32_t bx = f->type == 'c' ? 4 : 16, by = bx, w = bx * f->bw, h = by * f->bh;
    caps_line("uses", f->format, w, h);

    /* Bytes in, copied texture to texture, bytes out. */
    size_t bytes = (size_t)bx * by * f->bytes;
    uint8_t *in = malloc(bytes);
    cf_fill(in, bytes, n);
    if (f->type == 'f' && f->bytes / f->comps == 4) for (size_t i = 0; i < bytes; i += 4) { float v = (float)(int8_t)in[i] * 0.37f; memcpy(in + i, &v, 4); }
    if (f->type == 'f' && f->bytes / f->comps == 2) for (size_t i = 1; i < bytes; i += 2) in[i] = (uint8_t)((in[i] & 0x83) | 0x38);
    if (f->format == WGPUTextureFormat_RG11B10Ufloat) for (size_t i = 0; i < bytes; i += 4) { uint32_t v; memcpy(&v, in + i, 4); v &= 0x7bdefbff & ~(1u << 21); memcpy(in + i, &v, 4); }
    /* Shared exponents have several encodings of one value and a copy may pick another: use the shortest. */
    if (f->format == WGPUTextureFormat_RGB9E5Ufloat) for (size_t i = 1; i < bytes; i += 4) in[i] |= 1;
    if (f->feature == WGPUFeatureName_TextureCompressionASTC) memcpy(in, (uint8_t[]){0xfc, 0xfd, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x34, 0x12, 0xcd, 0xab, 0, 0x80, 0xff, 0xff}, 16);
    const WGPUTextureUsage U = WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc | WGPUTextureUsage_TextureBinding;
    WGPUTexture a = cf_tex(w, h, 1, 1, f->format, U), b = cf_tex(w, h, 1, 1, f->format, U);
    cf_write(a, 0, 0, 0, 0, WGPUTextureAspect_All, in, bx * f->bytes, by, w, h, 1);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    wgpuCommandEncoderCopyTextureToTexture(e, &(WGPUTexelCopyTextureInfo){.texture = a, .aspect = WGPUTextureAspect_All}, &(WGPUTexelCopyTextureInfo){.texture = b, .aspect = WGPUTextureAspect_All}, &(WGPUExtent3D){w, h, 1});
    bt_submit(&g, e);
    uint8_t *out = cf_read(b, WGPUTextureAspect_All, 0, 0, 0, 0, w, h, 1, bx * f->bytes, by);
    cf_expect("copy", out, in, bytes);
    free(out);

    /* textureLoad of every texel. */
    char src[1200];
    WGPUTextureView v = wgpuTextureCreateView(b, NULL);
    size_t vals = (size_t)w * h * 16;
    WGPUBuffer sb = cf_buf(vals, NULL);
    snprintf(src, sizeof src,
             "@group(0) @binding(0) var t: texture_2d<%s>;\n@group(0) @binding(1) var<storage, read_write> o: array<vec4<%s>>;\n"
             "@compute @workgroup_size(1) fn main(@builtin(global_invocation_id) id: vec3u) { o[id.y * %uu + id.x] = textureLoad(t, id.xy, 0); }\n", kind(f), kind(f), w);
    cf_run(src, (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, v), CF_BIND_BUF(1, sb)}, 2, w, h, 1);
    float *got = bt_read_buffer(&g, sb, 0, vals), want[1024];
    if (f->type == 'c') cf_hex("load", got, vals);
    else {
        for (uint32_t i = 0; i < w * h; i++) {
            cf_decode(f, in + i * f->bytes, want + i * 4);
            if (f->type == 'u') for (int k = 0; k < 4; k++) got[i * 4 + k] = (float)((uint32_t *)got)[i * 4 + k];
            if (f->type == 'i') for (int k = 0; k < 4; k++) got[i * 4 + k] = (float)((int32_t *)got)[i * 4 + k];
        }
        cf_near("load", got, want, (size_t)w * h * 4, 5e-4f);
    }
    free(got);

    if (f->type != 'u' && f->type != 'i') {
        snprintf(src, sizeof src,
                 "@group(0) @binding(0) var t: texture_2d<f32>;\n@group(0) @binding(1) var<storage, read_write> o: array<vec4f, 8>;\n@group(0) @binding(2) var s: sampler;\n"
                 "@compute @workgroup_size(8) fn main(@builtin(local_invocation_index) i: u32) {\n"
                 "  o[i] = textureSampleLevel(t, s, vec2f(f32(i) * 0.115 + 0.03, fract(f32(i) * 0.31 + 0.11)), 0.0); }\n");
        WGPUSampler s = cf_sampler(WGPUFilterMode_Linear, WGPUAddressMode_Repeat, 0);
        cf_failed();
        cf_run(src, (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, v), CF_BIND_BUF(1, sb), CF_BIND_SAMPLER(2, s)}, 3, 1, 1, 1);
        if (cf_failed()) cf_out("filter", "not filterable");
        else { got = bt_read_buffer(&g, sb, 0, 128); cf_floats("filter", got, 32); free(got); }
        wgpuSamplerRelease(s);
    }

    if (f->type != 'c' && can_create(f->format, 8, 8, 1, WGPUTextureDimension_2D, 1, WGPUTextureUsage_RenderAttachment)) {
        CfTarget t = cf_target(8, 8, f->format, 1, 0);
        t.clear = f->type == 'u' || f->type == 'i' ? (WGPUColor){3, 5, 7, 2} : (WGPUColor){0.25, 0.5, 0.75, 0.4};
        /* Out-of-range components check the conversion on store. */
        const char *c = f->type == 'u' ? "vec4u(1u, 254u, 70000u, 3u)" : f->type == 'i' ? "vec4i(-1, 100, -70000, 1)" : "vec4f(0.1, -0.6, 1.25, 0.7)";
        snprintf(src, sizeof src,
                 "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(f32(i / 2u) * 4.0 - 1.0, f32(i %% 2u) * 4.0 - 1.0, 0.0, 1.0); }\n"
                 "@fragment fn fs() -> @location(0) vec4<%s> { return %s; }\n", kind(f), c);
        WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = src, .color = {f->format}});
        WGPURenderPassEncoder rp = cf_begin(&t);
        wgpuRenderPassEncoderSetPipeline(rp, p);
        wgpuRenderPassEncoderSetScissorRect(rp, 4, 0, 4, 8);
        wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
        cf_end(&t, rp);
        uint8_t *px = cf_pixels(&t, f->bytes);
        uint8_t two[32];
        memcpy(two, px, f->bytes);
        memcpy(two + f->bytes, px + 4 * f->bytes, f->bytes);
        cf_hex("render", two, 2u * f->bytes);
        free(px);
        if (f->type != 'u' && f->type != 'i') {
            WGPUBlendState bs = {.color = {WGPUBlendOperation_Add, WGPUBlendFactor_SrcAlpha, WGPUBlendFactor_OneMinusSrcAlpha}, .alpha = {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_One}};
            cf_failed();
            WGPURenderPipeline q = cf_pipe((CfPipe){.wgsl = src, .color = {f->format}, .blend = &bs});
            if (cf_failed()) cf_out("blend", "not blendable");
            else {
                rp = cf_begin(&t);
                wgpuRenderPassEncoderSetPipeline(rp, q);
                wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
                cf_end(&t, rp);
                px = cf_pixels(&t, f->bytes);
                cf_hex("blend", px, f->bytes);
                free(px);
            }
            wgpuRenderPipelineRelease(q);
        }
        wgpuRenderPipelineRelease(p);
        cf_target_free(&t);
        if (can_create(f->format, 8, 8, 1, WGPUTextureDimension_2D, 4, WGPUTextureUsage_RenderAttachment)) {
            t = cf_target(8, 8, f->format, 4, 0);
            t.clear = f->type == 'u' || f->type == 'i' ? (WGPUColor){3, 5, 7, 2} : (WGPUColor){0.25, 0.5, 0.75, 0.4};
            cf_failed();
            rp = cf_begin(&t);
            wgpuRenderPassEncoderEnd(rp);
            wgpuRenderPassEncoderRelease(rp);
            WGPUCommandBuffer cb = wgpuCommandEncoderFinish(t.enc, NULL);
            wgpuCommandEncoderRelease(t.enc);
            if (cf_failed()) cf_out("resolve", "not resolvable");
            else {
                wgpuQueueSubmit(g.queue, 1, &cb);
                px = cf_pixels(&t, f->bytes);
                cf_hex("resolve", px, f->bytes);
                free(px);
            }
            wgpuCommandBufferRelease(cb);
            cf_target_free(&t);
        }
    }

    if (f->type != 'c' && can_create(f->format, 8, 8, 1, WGPUTextureDimension_2D, 1, WGPUTextureUsage_StorageBinding)) {
        WGPUTexture st = cf_tex(8, 8, 1, 1, f->format, WGPUTextureUsage_StorageBinding | WGPUTextureUsage_CopySrc);
        WGPUTextureView sv = wgpuTextureCreateView(st, NULL);
        const char *c = f->type == 'u' ? "vec4u(id.x, id.y + 200u, 65535u, 1u)" : f->type == 'i' ? "vec4i(i32(id.x) - 4, -100, 77, 1)" : "vec4f(f32(id.x) / 7.0, f32(id.y) / -7.0, 1.5, 0.5)";
        snprintf(src, sizeof src, "@group(0) @binding(0) var t: texture_storage_2d<%s, write>;\n@compute @workgroup_size(8, 8) fn main(@builtin(global_invocation_id) id: vec3u) { textureStore(t, id.xy, %s); }\n", f->name, c);
        cf_run(src, (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, sv)}, 1, 1, 1, 1);
        if (cf_failed()) cf_out("storage", "no such storage format in WGSL");
        else { out = cf_read(st, WGPUTextureAspect_All, 0, 0, 0, 0, 8, 8, 1, 8u * f->bytes, 8); cf_hex("storage", out, 64u * f->bytes); free(out); }
        wgpuTextureViewRelease(sv);
        wgpuTextureRelease(st);
    }
    wgpuBufferRelease(sb);
    wgpuTextureViewRelease(v);
    wgpuTextureRelease(a);
    wgpuTextureRelease(b);
    free(in);
}

/* ---- Depth and stencil formats ---- */
static const struct { const char *name; WGPUTextureFormat f; bool d, s; uint32_t feature; } DEPTHS[] = {
    {"stencil8", WGPUTextureFormat_Stencil8, false, true, 0}, {"depth16unorm", WGPUTextureFormat_Depth16Unorm, true, false, 0},
    {"depth24plus", WGPUTextureFormat_Depth24Plus, true, false, 0}, {"depth24plus-stencil8", WGPUTextureFormat_Depth24PlusStencil8, true, true, 0},
    {"depth32float", WGPUTextureFormat_Depth32Float, true, false, 0}, {"depth32float-stencil8", WGPUTextureFormat_Depth32FloatStencil8, true, true, WGPUFeatureName_Depth32FloatStencil8}};

static void try_copy(const char *sub, WGPUTexture t, WGPUTextureAspect a, uint32_t size, bool to_buffer) {
    WGPUBuffer b = cf_buf(256 * 8, NULL);
    uint8_t in[256 * 8];
    for (int i = 0; i < 256 * 8; i++) in[i] = (uint8_t)(i * 7);
    if (size == 4) for (int i = 0; i < 512; i++) { float v = (float)(i % 61) / 61.0f; memcpy(in + i * 4, &v, 4); }
    wgpuQueueWriteBuffer(g.queue, b, 0, in, sizeof in);
    WGPUTexelCopyTextureInfo ti = {.texture = t, .aspect = a};
    WGPUTexelCopyBufferInfo bi = {.buffer = b, .layout = {.bytesPerRow = 256, .rowsPerImage = 8}};
    cf_failed();
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    if (to_buffer) wgpuCommandEncoderCopyTextureToBuffer(e, &ti, &bi, &(WGPUExtent3D){8, 8, 1});
    else wgpuCommandEncoderCopyBufferToTexture(e, &bi, &ti, &(WGPUExtent3D){8, 8, 1});
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
    wgpuCommandEncoderRelease(e);
    if (cf_failed()) cf_out(sub, "not allowed");
    else {
        wgpuQueueSubmit(g.queue, 1, &cb);
        if (!to_buffer) { uint8_t *p = cf_read(t, a, 0, 0, 0, 0, 8, 8, 1, 8 * size, 8), w[256]; for (uint32_t y = 0; y < 8; y++) memcpy(w + y * 8 * size, in + y * 256, 8 * size); cf_expect(sub, p, w, 64 * size); free(p); }
        else { uint8_t *p = bt_read_buffer(&g, b, 0, 256 * 8); cf_hex(sub, p, 8 * size); free(p); }
    }
    wgpuCommandBufferRelease(cb);
    wgpuBufferRelease(b);
}

static void depth_format(uint32_t n) {
    cf_name("%s", DEPTHS[n].name);
    if (!cf_has(DEPTHS[n].feature)) { cf_out(NULL, "needs feature 0x%x", DEPTHS[n].feature); return; }
    WGPUTextureFormat f = DEPTHS[n].f;
    caps_line("uses", f, 16, 16);
    const WGPUTextureUsage U = WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc | WGPUTextureUsage_TextureBinding | WGPUTextureUsage_RenderAttachment;
    CfTarget t = cf_target(8, 8, 0, 1, f);
    wgpuTextureViewRelease(t.dview);
    wgpuTextureRelease(t.depth);
    t.depth = cf_tex(8, 8, 1, 1, f, U);
    t.dview = wgpuTextureCreateView(t.depth, NULL);
    /* Clear to 0.75/9, then draw depth 0.3 with stencil 200 over the right half. */
    t.zclear = 0.75f;
    t.sclear = 9;
    WGPUStencilFaceState sf = {.compare = WGPUCompareFunction_Always, .failOp = WGPUStencilOperation_Keep, .depthFailOp = WGPUStencilOperation_Keep, .passOp = DEPTHS[n].s ? WGPUStencilOperation_Replace : WGPUStencilOperation_Keep};
    WGPUDepthStencilState ds = {.format = f, .depthWriteEnabled = DEPTHS[n].d ? WGPUOptionalBool_True : WGPUOptionalBool_False, .depthCompare = WGPUCompareFunction_Always, .stencilFront = sf, .stencilBack = sf, .stencilReadMask = 255, .stencilWriteMask = 255};
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = CF_QUAD_WGSL, .fs = "", .ds = &ds, .vb = &cf_quad_layout, .nvb = 1});
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderSetStencilReference(rp, 200);
    cf_quads(rp, &t, &(CfQuad){4, 0, 8, 8, 0.3f, {0}}, 1);
    cf_end(&t, rp);
    WGPUBuffer sb = cf_buf(64, NULL);
    if (DEPTHS[n].d) {
        WGPUTextureView v = cf_view(t.depth, WGPUTextureViewDimension_2D, WGPUTextureAspect_DepthOnly, 0, 1, 0, 1);
        WGPUSampler s = cf_sampler(WGPUFilterMode_Nearest, 0, 0), c = cf_sampler(WGPUFilterMode_Linear, 0, WGPUCompareFunction_Less);
        cf_run("@group(0) @binding(0) var t: texture_depth_2d;\n@group(0) @binding(1) var<storage, read_write> o: array<f32, 8>;\n@group(0) @binding(2) var s: sampler;\n@group(0) @binding(3) var c: sampler_comparison;\n"
               "@compute @workgroup_size(1) fn main() { o[0] = textureLoad(t, vec2u(0, 0), 0); o[1] = textureLoad(t, vec2u(5, 5), 0); o[2] = textureSampleLevel(t, s, vec2f(0.1), 0); o[3] = textureSampleLevel(t, s, vec2f(0.9), 0);\n"
               "  o[4] = textureSampleCompareLevel(t, c, vec2f(0.1), 0.5); o[5] = textureSampleCompareLevel(t, c, vec2f(0.9), 0.5); o[6] = textureSampleCompareLevel(t, c, vec2f(0.5, 0.5), 0.5); let g4 = textureGather(t, s, vec2f(0.5)); o[7] = g4.x + g4.y * 10 + g4.z * 100 + g4.w * 1000; }\n",
               (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, v), CF_BIND_BUF(1, sb), CF_BIND_SAMPLER(2, s), CF_BIND_SAMPLER(3, c)}, 4, 1, 1, 1);
        float *o = bt_read_buffer(&g, sb, 0, 32);
        cf_near("depth", o, (float[]){0.75f, 0.3f, 0.75f, 0.3f, 1, 0, 0.5f, 0.3f * 110 + 0.75f * 1001}, 8, 2e-4f);
        cf_floats("depth-values", o, 4);
        free(o);
        wgpuTextureViewRelease(v); wgpuSamplerRelease(s); wgpuSamplerRelease(c);
    }
    if (DEPTHS[n].s) {
        WGPUTextureView v = cf_view(t.depth, WGPUTextureViewDimension_2D, WGPUTextureAspect_StencilOnly, 0, 1, 0, 1);
        cf_run("@group(0) @binding(0) var t: texture_2d<u32>;\n@group(0) @binding(1) var<storage, read_write> o: array<vec4u, 2>;\n"
               "@compute @workgroup_size(1) fn main() { o[0] = textureLoad(t, vec2u(0, 0), 0); o[1] = textureLoad(t, vec2u(5, 5), 0); }\n",
               (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, v), CF_BIND_BUF(1, sb)}, 2, 1, 1, 1);
        uint32_t *o = bt_read_buffer(&g, sb, 0, 32);
        cf_out("stencil", "%u %u", o[0], o[4]);
        free(o);
        wgpuTextureViewRelease(v);
    }
    uint32_t size = f == WGPUTextureFormat_Depth16Unorm ? 2 : 4;
    if (DEPTHS[n].d) { try_copy("depth-to-buffer", t.depth, WGPUTextureAspect_DepthOnly, size, true); try_copy("buffer-to-depth", t.depth, WGPUTextureAspect_DepthOnly, size, false); }
    if (DEPTHS[n].s) { try_copy("stencil-to-buffer", t.depth, WGPUTextureAspect_StencilOnly, 1, true); try_copy("buffer-to-stencil", t.depth, WGPUTextureAspect_StencilOnly, 1, false); }
    /* Whole-texture copy keeps both aspects. */
    CfTarget c = cf_target(8, 8, 0, 1, f);
    wgpuTextureViewRelease(c.dview);
    wgpuTextureRelease(c.depth);
    c.depth = cf_tex(8, 8, 1, 1, f, U);
    c.dview = wgpuTextureCreateView(c.depth, NULL);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    wgpuCommandEncoderCopyTextureToTexture(e, &(WGPUTexelCopyTextureInfo){.texture = t.depth, .aspect = WGPUTextureAspect_All}, &(WGPUTexelCopyTextureInfo){.texture = c.depth, .aspect = WGPUTextureAspect_All}, &(WGPUExtent3D){8, 8, 1});
    bt_submit(&g, e);
    if (DEPTHS[n].s) {
        uint8_t *x = cf_read(t.depth, WGPUTextureAspect_StencilOnly, 0, 0, 0, 0, 8, 8, 1, 8, 8), *y = cf_read(c.depth, WGPUTextureAspect_StencilOnly, 0, 0, 0, 0, 8, 8, 1, 8, 8);
        cf_expect("copy-stencil", y, x, 64);
        free(x); free(y);
    }
    if (f == WGPUTextureFormat_Depth16Unorm || f == WGPUTextureFormat_Depth32Float || f == WGPUTextureFormat_Depth32FloatStencil8) {
        uint8_t *x = cf_read(t.depth, WGPUTextureAspect_DepthOnly, 0, 0, 0, 0, 8, 8, 1, 8 * size, 8), *y = cf_read(c.depth, WGPUTextureAspect_DepthOnly, 0, 0, 0, 0, 8, 8, 1, 8 * size, 8);
        cf_expect("copy-depth", y, x, 64 * size);
        free(x); free(y);
    }
    cf_target_free(&c);
    cf_target_free(&t);
    wgpuRenderPipelineRelease(p);
    wgpuBufferRelease(sb);
}

static const CfCheck CHECKS[] = {{"color", color_format, sizeof cf_format_table / sizeof cf_format_table[0]}, {"depth", depth_format, 6}};
CF_GROUP(cf_formats, CHECKS, false);

/* The same uses on a device with no optional features: what WebGPU promises everywhere. */
static void guaranteed(uint32_t i0) {
    (void)i0;
    for (uint32_t i = 0; i < cf_format_count; i++) { cf_name("%s", cf_format_table[i].name); caps_line(NULL, cf_format_table[i].format, 4u * cf_format_table[i].bw, 4u * cf_format_table[i].bh); }
    for (int i = 0; i < 6; i++) { cf_name("%s", DEPTHS[i].name); caps_line(NULL, DEPTHS[i].f, 16, 16); }
}
static const CfCheck PLAIN_CHECKS[] = {{"formats", guaranteed, 0}};
CF_GROUP(cf_guaranteed, PLAIN_CHECKS, true);
