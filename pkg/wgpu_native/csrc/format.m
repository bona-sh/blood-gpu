/* Texture format table: Metal equivalents, block sizes and capabilities. */
#include "bgn_internal.h"

#define FL WGPUTextureSampleType_Float
#define UF WGPUTextureSampleType_UnfilterableFloat
#define UI WGPUTextureSampleType_Uint
#define SI WGPUTextureSampleType_Sint
#define DE WGPUTextureSampleType_Depth
#define RB (FMT_RENDER | FMT_BLEND | FMT_FILTER | FMT_MSAA | FMT_RESOLVE)
#define RM (FMT_RENDER | FMT_MSAA)
#define SRW (FMT_ST_R | FMT_ST_W)
#define S3 (SRW | FMT_ST_RW)
#define BF (FMT_BLEND | FMT_FILTER)
#define N16 WGPUNativeFeature_TextureFormat16bitNorm

/* Metal reads every format as a storage texture; WGSL has names for only some of them.
 * F: name, metal, bytes, sample type, cost, align, components, guaranteed, adapter extras, feature */
#define F(n, m, by, s, c, al, co, g, x, fe) \
    [WGPUTextureFormat_##n] = {#n, MTLPixelFormat##m, 1, 1, by, ASPECT_COLOR, s, c, al, co, g, x, fe}
#define D(n, m, by, as, s, g, x, fe) \
    [WGPUTextureFormat_##n] = {#n, MTLPixelFormat##m, 1, 1, by, as, s, 0, 0, 1, g, x, fe}
#define C(n, m, w, h, by, co, fe) \
    [WGPUTextureFormat_##n] = {#n, MTLPixelFormat##m, w, h, by, ASPECT_COLOR, FL, 0, 0, co, FMT_FILTER | FMT_BLEND, FMT_ST_R, fe}
#define ASTC(w, h) \
    C(ASTC##w##x##h##Unorm, ASTC_##w##x##h##_LDR, w, h, 16, 4, WGPUFeatureName_TextureCompressionASTC), \
    C(ASTC##w##x##h##UnormSrgb, ASTC_##w##x##h##_sRGB, w, h, 16, 4, WGPUFeatureName_TextureCompressionASTC)
#define BC WGPUFeatureName_TextureCompressionBC
#define ETC WGPUFeatureName_TextureCompressionETC2

static const BgnFormat formats[] = {
    F(R8Unorm, R8Unorm, 1, FL, 1, 1, 1, RB, S3, 0),
    F(R8Snorm, R8Snorm, 1, FL, 1, 1, 1, BF, RB | SRW, 0),
    F(R8Uint, R8Uint, 1, UI, 1, 1, 1, RM, S3, 0),
    F(R8Sint, R8Sint, 1, SI, 1, 1, 1, RM, S3, 0),
    F(R16Unorm, R16Unorm, 2, FL, 2, 2, 1, FMT_MSAA | SRW | BF, RB, N16),
    F(R16Snorm, R16Snorm, 2, FL, 2, 2, 1, FMT_MSAA | SRW | BF, RB, N16),
    F(R16Uint, R16Uint, 2, UI, 2, 2, 1, RM, S3, 0),
    F(R16Sint, R16Sint, 2, SI, 2, 2, 1, RM, S3, 0),
    F(R16Float, R16Float, 2, FL, 2, 2, 1, RB, S3, 0),
    F(RG8Unorm, RG8Unorm, 2, FL, 2, 1, 2, RB, SRW, 0),
    F(RG8Snorm, RG8Snorm, 2, FL, 2, 1, 2, BF, RB | SRW, 0),
    F(RG8Uint, RG8Uint, 2, UI, 2, 1, 2, RM, SRW, 0),
    F(RG8Sint, RG8Sint, 2, SI, 2, 1, 2, RM, SRW, 0),
    F(R32Float, R32Float, 4, UF, 4, 4, 1, RM | S3, RB, 0),
    F(R32Uint, R32Uint, 4, UI, 4, 4, 1, FMT_RENDER | S3, FMT_MSAA, 0),
    F(R32Sint, R32Sint, 4, SI, 4, 4, 1, FMT_RENDER | S3, FMT_MSAA, 0),
    F(RG16Unorm, RG16Unorm, 4, FL, 4, 2, 2, FMT_MSAA | SRW | BF, RB, N16),
    F(RG16Snorm, RG16Snorm, 4, FL, 4, 2, 2, FMT_MSAA | SRW | BF, RB, N16),
    F(RG16Uint, RG16Uint, 4, UI, 4, 2, 2, RM, SRW, 0),
    F(RG16Sint, RG16Sint, 4, SI, 4, 2, 2, RM, SRW, 0),
    F(RG16Float, RG16Float, 4, FL, 4, 2, 2, RB, SRW, 0),
    F(RGBA8Unorm, RGBA8Unorm, 4, FL, 8, 1, 4, RB | SRW, S3, 0),
    F(RGBA8UnormSrgb, RGBA8Unorm_sRGB, 4, FL, 8, 1, 4, RB, SRW, 0),
    F(RGBA8Snorm, RGBA8Snorm, 4, FL, 8, 1, 4, BF | SRW, RB, 0),
    F(RGBA8Uint, RGBA8Uint, 4, UI, 4, 1, 4, RM | SRW, S3, 0),
    F(RGBA8Sint, RGBA8Sint, 4, SI, 4, 1, 4, RM | SRW, S3, 0),
    F(BGRA8Unorm, BGRA8Unorm, 4, FL, 8, 1, 4, RB, SRW, 0),
    F(BGRA8UnormSrgb, BGRA8Unorm_sRGB, 4, FL, 8, 1, 4, RB, SRW, 0),
    F(RGB10A2Uint, RGB10A2Uint, 4, UI, 8, 4, 4, RM, SRW, 0),
    F(RGB10A2Unorm, RGB10A2Unorm, 4, FL, 8, 4, 4, RB, SRW, 0),
    F(RG11B10Ufloat, RG11B10Float, 4, FL, 8, 4, 3, FMT_MSAA | BF, RB | SRW, 0),
    F(RGB9E5Ufloat, RGB9E5Float, 4, FL, 0, 0, 3, BF, RB | SRW, 0),
    F(RG32Float, RG32Float, 8, UF, 8, 4, 2, FMT_RENDER | SRW, RB, 0),
    F(RG32Uint, RG32Uint, 8, UI, 8, 4, 2, FMT_RENDER | SRW, FMT_MSAA, 0),
    F(RG32Sint, RG32Sint, 8, SI, 8, 4, 2, FMT_RENDER | SRW, FMT_MSAA, 0),
    F(RGBA16Unorm, RGBA16Unorm, 8, FL, 8, 2, 4, FMT_MSAA | SRW | BF, RB, N16),
    F(RGBA16Snorm, RGBA16Snorm, 8, FL, 8, 2, 4, FMT_MSAA | SRW | BF, RB, N16),
    F(RGBA16Uint, RGBA16Uint, 8, UI, 8, 2, 4, RM | SRW, S3, 0),
    F(RGBA16Sint, RGBA16Sint, 8, SI, 8, 2, 4, RM | SRW, S3, 0),
    F(RGBA16Float, RGBA16Float, 8, FL, 8, 2, 4, RB | SRW, S3, 0),
    F(RGBA32Float, RGBA32Float, 16, UF, 16, 4, 4, FMT_RENDER | SRW, RB | S3, 0),
    F(RGBA32Uint, RGBA32Uint, 16, UI, 16, 4, 4, FMT_RENDER | SRW, FMT_MSAA | S3, 0),
    F(RGBA32Sint, RGBA32Sint, 16, SI, 16, 4, 4, FMT_RENDER | SRW, FMT_MSAA | S3, 0),
    D(Stencil8, Stencil8, 1, ASPECT_STENCIL, UI, RM, FMT_RESOLVE | FMT_ST_R, 0),
    D(Depth16Unorm, Depth16Unorm, 2, ASPECT_DEPTH, DE, RM, FMT_RESOLVE | FMT_ST_R, 0),
    D(Depth24Plus, Depth32Float, 0, ASPECT_DEPTH, DE, RM, FMT_RESOLVE | FMT_ST_R, 0),
    D(Depth24PlusStencil8, Depth32Float_Stencil8, 0, ASPECT_DEPTH | ASPECT_STENCIL, DE, RM, FMT_RESOLVE | FMT_ST_R, 0),
    D(Depth32Float, Depth32Float, 4, ASPECT_DEPTH, DE, RM, FMT_RESOLVE | FMT_ST_R, 0),
    D(Depth32FloatStencil8, Depth32Float_Stencil8, 0, ASPECT_DEPTH | ASPECT_STENCIL, DE, RM, FMT_RESOLVE | FMT_ST_R, WGPUFeatureName_Depth32FloatStencil8),
    C(BC1RGBAUnorm, BC1_RGBA, 4, 4, 8, 4, BC),
    C(BC1RGBAUnormSrgb, BC1_RGBA_sRGB, 4, 4, 8, 4, BC),
    C(BC2RGBAUnorm, BC2_RGBA, 4, 4, 16, 4, BC),
    C(BC2RGBAUnormSrgb, BC2_RGBA_sRGB, 4, 4, 16, 4, BC),
    C(BC3RGBAUnorm, BC3_RGBA, 4, 4, 16, 4, BC),
    C(BC3RGBAUnormSrgb, BC3_RGBA_sRGB, 4, 4, 16, 4, BC),
    C(BC4RUnorm, BC4_RUnorm, 4, 4, 8, 1, BC),
    C(BC4RSnorm, BC4_RSnorm, 4, 4, 8, 1, BC),
    C(BC5RGUnorm, BC5_RGUnorm, 4, 4, 16, 2, BC),
    C(BC5RGSnorm, BC5_RGSnorm, 4, 4, 16, 2, BC),
    C(BC6HRGBUfloat, BC6H_RGBUfloat, 4, 4, 16, 3, BC),
    C(BC6HRGBFloat, BC6H_RGBFloat, 4, 4, 16, 3, BC),
    C(BC7RGBAUnorm, BC7_RGBAUnorm, 4, 4, 16, 4, BC),
    C(BC7RGBAUnormSrgb, BC7_RGBAUnorm_sRGB, 4, 4, 16, 4, BC),
    C(ETC2RGB8Unorm, ETC2_RGB8, 4, 4, 8, 3, ETC),
    C(ETC2RGB8UnormSrgb, ETC2_RGB8_sRGB, 4, 4, 8, 3, ETC),
    C(ETC2RGB8A1Unorm, ETC2_RGB8A1, 4, 4, 8, 4, ETC),
    C(ETC2RGB8A1UnormSrgb, ETC2_RGB8A1_sRGB, 4, 4, 8, 4, ETC),
    C(ETC2RGBA8Unorm, EAC_RGBA8, 4, 4, 16, 4, ETC),
    C(ETC2RGBA8UnormSrgb, EAC_RGBA8_sRGB, 4, 4, 16, 4, ETC),
    C(EACR11Unorm, EAC_R11Unorm, 4, 4, 8, 1, ETC),
    C(EACR11Snorm, EAC_R11Snorm, 4, 4, 8, 1, ETC),
    C(EACRG11Unorm, EAC_RG11Unorm, 4, 4, 16, 2, ETC),
    C(EACRG11Snorm, EAC_RG11Snorm, 4, 4, 16, 2, ETC),
    ASTC(4, 4), ASTC(5, 4), ASTC(5, 5), ASTC(6, 5), ASTC(6, 6), ASTC(8, 5), ASTC(8, 6), ASTC(8, 8),
    ASTC(10, 5), ASTC(10, 6), ASTC(10, 8), ASTC(10, 10), ASTC(12, 10), ASTC(12, 12),
};

const BgnFormat *bgn_format(WGPUTextureFormat f) {
    return (size_t)f < COUNT_OF(formats) && formats[f].name ? &formats[f] : NULL;
}

const char *bgn_format_name(WGPUTextureFormat f) {
    const BgnFormat *t = bgn_format(f);
    return t ? t->name : f == WGPUTextureFormat_Undefined ? "Undefined" : "unknown";
}

uint32_t bgn_format_flags(WGPUDevice d, WGPUTextureFormat f) {
    const BgnFormat *t = bgn_format(f);
    if (!t) return 0;
    uint32_t r = t->flags;
    if (bgn_feature(d, WGPUNativeFeature_TextureAdapterSpecificFormatFeatures)) return r | t->extra;
    switch (f) {
    case WGPUTextureFormat_R32Float: case WGPUTextureFormat_RG32Float: case WGPUTextureFormat_RGBA32Float:
        if (bgn_feature(d, WGPUFeatureName_Float32Filterable)) r |= FMT_FILTER;
        if (bgn_feature(d, WGPUFeatureName_Float32Blendable)) r |= FMT_BLEND;
        break;
    case WGPUTextureFormat_RG11B10Ufloat:
        if (bgn_feature(d, WGPUFeatureName_RG11B10UfloatRenderable)) r |= FMT_RENDER | FMT_RESOLVE;
        break;
    case WGPUTextureFormat_BGRA8Unorm:
        if (bgn_feature(d, WGPUFeatureName_BGRA8UnormStorage)) r |= FMT_ST_W;
        break;
    default: break;
    }
    return r;
}

/* WebGPU knows 1 and 4; others are an adapter-specific format feature. */
bool bgn_samples_ok(WGPUDevice d, uint32_t count) {
    return count == 1 || count == 4 || (bgn_feature(d, WGPUNativeFeature_TextureAdapterSpecificFormatFeatures) && [d->mtl supportsTextureSampleCount:count]);
}

WGPUTextureFormat bgn_format_srgb_flip(WGPUTextureFormat f) {
    const BgnFormat *t = bgn_format(f);
    if (!t) return f;
    size_t n = strlen(t->name);
    bool srgb = n > 4 && !strcmp(t->name + n - 4, "Srgb");
    if (srgb) return f - 1; /* every sRGB variant directly follows its linear one */
    const BgnFormat *u = bgn_format(f + 1);
    return u && strlen(u->name) == n + 4 && !strncmp(u->name, t->name, n) && !strcmp(u->name + n, "Srgb") ? f + 1 : f;
}

uint32_t bgn_format_copy_bytes(WGPUTextureFormat f, uint32_t aspect) {
    const BgnFormat *t = bgn_format(f);
    if (f == WGPUTextureFormat_Depth24PlusStencil8) return aspect == ASPECT_STENCIL ? 1 : 0;
    if (f == WGPUTextureFormat_Depth32FloatStencil8)
        return aspect == ASPECT_STENCIL ? 1 : aspect == ASPECT_DEPTH ? 4 : 0;
    return t->bytes;
}

uint32_t bgn_aspect_mask(const BgnFormat *f, WGPUTextureAspect a) {
    switch (a) {
    case WGPUTextureAspect_StencilOnly: return f->aspects & ASPECT_STENCIL;
    case WGPUTextureAspect_DepthOnly: return f->aspects & ASPECT_DEPTH;
    default: return f->aspects;
    }
}
