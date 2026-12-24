/* Samplers and texture views: address modes, filters, levels of detail, anisotropy, comparison,
 * gathers, view dimensions, swizzles. */
#include "cf.h"

static const char *const ADDR[] = {"undefined", "clamp-to-edge", "repeat", "mirror-repeat", "clamp-to-border"};
static const char *const CMP[] = {"undefined", "never", "less", "equal", "less-equal", "greater", "not-equal", "greater-equal", "always"};
static const WGPUTextureUsage U = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc;

/* Sixteen samples along x of a 4-texel ramp, coordinates -1..3. */
static void ramp(const char *sub, WGPUSamplerDescriptor d, WGPUChainedStruct *next) {
    WGPUTexture t = cf_tex(4, 1, 1, 1, WGPUTextureFormat_R8Unorm, U);
    cf_write(t, 0, 0, 0, 0, 0, (uint8_t[]){51, 102, 153, 255}, 4, 1, 4, 1, 1);
    WGPUTextureView v = wgpuTextureCreateView(t, NULL);
    d.nextInChain = next;
    if (!d.maxAnisotropy) d.maxAnisotropy = 1;
    WGPUSampler s = wgpuDeviceCreateSampler(g.device, &d);
    WGPUBuffer b = cf_buf(64, NULL);
    cf_run("@group(0) @binding(0) var t: texture_2d<f32>;\n@group(0) @binding(1) var<storage, read_write> o: array<f32, 16>;\n@group(0) @binding(2) var s: sampler;\n"
           "@compute @workgroup_size(16) fn main(@builtin(local_invocation_index) i: u32) { o[i] = textureSampleLevel(t, s, vec2f((f32(i) + 0.4) / 4.0 - 1.0, 0.5), 0.0).r; }\n",
           (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, v), CF_BIND_BUF(1, b), CF_BIND_SAMPLER(2, s)}, 3, 1, 1, 1);
    float *o = bt_read_buffer(&g, b, 0, 64);
    char x[200];
    int n = 0;
    for (int i = 0; i < 16; i++) n += snprintf(x + n, sizeof x - (size_t)n, "%s%.4g", i ? " " : "", (double)o[i] * 255);
    cf_out(sub, "%s", x);
    free(o);
    wgpuBufferRelease(b); wgpuSamplerRelease(s); wgpuTextureViewRelease(v); wgpuTextureRelease(t);
}
static void address(uint32_t n) {
    cf_name("address/%s", ADDR[n]);
    if (n == 4 && !cf_has(WGPUNativeFeature_AddressModeClampToBorder)) { cf_out(NULL, "no border mode"); return; }
    WGPUSamplerDescriptor d = {.addressModeU = (WGPUAddressMode)n, .magFilter = WGPUFilterMode_Nearest, .minFilter = WGPUFilterMode_Nearest};
    if (n < 4) {
        ramp("nearest", d, NULL);
        d.magFilter = d.minFilter = WGPUFilterMode_Linear;
        ramp("linear", d, NULL);
    } else for (uint32_t c = 0; c < 5; c++) {
        WGPUSamplerDescriptorExtras x = {.chain = {.sType = (WGPUSType)WGPUSType_SamplerDescriptorExtras}, .samplerBorderColor = (WGPUSamplerBorderColor)c};
        cf_name("address/%s/%s", ADDR[n], (const char *[]){"undefined", "transparent-black", "opaque-black", "opaque-white", "zero"}[c]);
        ramp(NULL, d, &x.chain);
    }
}
/* A 16x16 texture whose mip levels are flat 10, 20, 30, 40, 50 (with a checker on level 0). */
static WGPUTexture mips(void) {
    WGPUTexture t = cf_tex(16, 16, 1, 5, WGPUTextureFormat_R8Unorm, U);
    for (uint32_t m = 0; m < 5; m++) {
        uint8_t px[256];
        uint32_t w = 16u >> m;
        for (uint32_t i = 0; i < w * w; i++) px[i] = (uint8_t)(m ? (m + 1) * 10 : (i + i / w) % 2 ? 0 : 20);
        cf_write(t, m, 0, 0, 0, 0, px, w, w, w, w, 1);
    }
    return t;
}
static void lod(uint32_t n) {
    static const struct { const char *name; float lo, hi; WGPUMipmapFilterMode m; } C[] = {
        {"nearest", 0, 32, WGPUMipmapFilterMode_Nearest}, {"linear", 0, 32, WGPUMipmapFilterMode_Linear}, {"clamped", 1.25f, 2.5f, WGPUMipmapFilterMode_Linear}, {"clamped-nearest", 1.25f, 2.5f, WGPUMipmapFilterMode_Nearest}, {"zero", 0, 0, WGPUMipmapFilterMode_Linear}};
    cf_name("lod/%s", C[n].name);
    WGPUTexture t = mips();
    WGPUTextureView v = wgpuTextureCreateView(t, NULL), sub = cf_view(t, WGPUTextureViewDimension_2D, 0, 1, 2, 0, 1);
    WGPUSamplerDescriptor d = {.magFilter = WGPUFilterMode_Linear, .minFilter = WGPUFilterMode_Linear, .mipmapFilter = C[n].m, .lodMinClamp = C[n].lo, .lodMaxClamp = C[n].hi, .maxAnisotropy = 1};
    WGPUSampler s = wgpuDeviceCreateSampler(g.device, &d);
    WGPUBuffer b = cf_buf(26 * 4, NULL);
    cf_run("@group(0) @binding(0) var t: texture_2d<f32>;\n@group(0) @binding(1) var<storage, read_write> o: array<f32, 26>;\n@group(0) @binding(2) var s: sampler;\n@group(0) @binding(3) var u: texture_2d<f32>;\n"
           "@compute @workgroup_size(1) fn main() {\n"
           "  for (var i = 0u; i < 12u; i++) { o[i] = textureSampleLevel(t, s, vec2f(0.5), f32(i) * 0.4 - 0.3).r * 255.0; }\n"
           "  for (var i = 0u; i < 6u; i++) { let d = exp2(f32(i) * 0.7 - 0.4) / 16.0; o[12u + i] = textureSampleGrad(t, s, vec2f(0.5), vec2f(d, 0.0), vec2f(0.0, d * 0.5)).r * 255.0; }\n"
           "  for (var i = 0u; i < 5u; i++) { o[18u + i] = textureSampleLevel(u, s, vec2f(0.5), f32(i) * 0.5).r * 255.0; }\n"
           "  o[23] = f32(textureNumLevels(u)); o[24] = f32(textureDimensions(u).x); o[25] = f32(textureDimensions(u, 1).y); }\n",
           (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, v), CF_BIND_BUF(1, b), CF_BIND_SAMPLER(2, s), CF_BIND_VIEW(3, sub)}, 4, 1, 1, 1);
    float *o = bt_read_buffer(&g, b, 0, 26 * 4);
    cf_floats("level", o, 12);
    cf_floats("gradient", o + 12, 6);
    cf_floats("view-of-mips", o + 18, 8);
    free(o);
    wgpuBufferRelease(b); wgpuSamplerRelease(s); wgpuTextureViewRelease(v); wgpuTextureViewRelease(sub); wgpuTextureRelease(t);
}
/* Implicit derivatives, bias and magnification against minification filters, in a fragment shader. */
static void implicit(uint32_t n) {
    cf_name("implicit/%s", (const char *[]){"mag-nearest-min-linear", "mag-linear-min-nearest", "bias"}[n]);
    WGPUTexture t = mips();
    WGPUTextureView v = wgpuTextureCreateView(t, NULL);
    WGPUSamplerDescriptor d = {.addressModeU = WGPUAddressMode_Repeat, .addressModeV = WGPUAddressMode_Repeat, .magFilter = n == 1 ? WGPUFilterMode_Linear : WGPUFilterMode_Nearest, .minFilter = n == 1 ? WGPUFilterMode_Nearest : WGPUFilterMode_Linear,
                               .mipmapFilter = WGPUMipmapFilterMode_Linear, .lodMaxClamp = 32, .maxAnisotropy = 1};
    WGPUSampler s = wgpuDeviceCreateSampler(g.device, &d);
    char src[900];
    snprintf(src, sizeof src, "@group(0) @binding(0) var t: texture_2d<f32>;\n@group(0) @binding(1) var s: sampler;\n"
             "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(f32(i / 2u) * 4.0 - 1.0, f32(i %% 2u) * 4.0 - 1.0, 0.0, 1.0); }\n"
             "@fragment fn fs(@builtin(position) p: vec4f) -> @location(0) vec4f { let k = exp2(floor(p.x / 4.0) - 2.0) / 16.0; let uv = (floor(p.xy / vec2f(4.0, 8.0)) * 0.13 + (p.xy %% vec2f(4.0, 8.0))) * k + 0.01;\n"
             "  return vec4f(%s * 255.0, 0.0, 0.0, 1.0); }\n", n == 2 ? "textureSampleBias(t, s, uv, 1.5).r" : "textureSample(t, s, uv).r");
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = src, .color = {WGPUTextureFormat_RGBA32Float}});
    WGPUBindGroupLayout l = wgpuRenderPipelineGetBindGroupLayout(p, 0);
    WGPUBindGroup bg = cf_group(l, (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, v), CF_BIND_SAMPLER(1, s)}, 2);
    CfTarget tg = cf_target(28, 8, WGPUTextureFormat_RGBA32Float, 1, 0);
    WGPURenderPassEncoder rp = cf_begin(&tg);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderSetBindGroup(rp, 0, bg, 0, NULL);
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
    cf_end(&tg, rp);
    float *px = (float *)cf_pixels(&tg, 16), o[28];
    for (int i = 0; i < 28; i++) o[i] = px[(2 * 28 + i) * 4];
    cf_floats(NULL, o, 28);
    free(px);
    cf_target_free(&tg);
    wgpuBindGroupRelease(bg); wgpuBindGroupLayoutRelease(l); wgpuRenderPipelineRelease(p); wgpuSamplerRelease(s); wgpuTextureViewRelease(v); wgpuTextureRelease(t);
}
/* Eight times as many texels along y as along x: anisotropy decides how much detail survives. */
static void anisotropy(uint32_t n) {
    const uint16_t A[] = {1, 2, 4, 8, 16, 64};
    cf_name("anisotropy/%u", A[n]);
    WGPUTexture t = cf_tex(64, 64, 1, 7, WGPUTextureFormat_R8Unorm, U);
    uint8_t px[4096];
    for (uint32_t m = 0; m < 7; m++) { uint32_t w = 64u >> m; for (uint32_t i = 0; i < w * w; i++) px[i] = (uint8_t)(m ? 40 * m : (i % 64) * 4); cf_write(t, m, 0, 0, 0, 0, px, w, w, w, w, 1); }
    WGPUTextureView v = wgpuTextureCreateView(t, NULL);
    WGPUSamplerDescriptor d = {.magFilter = WGPUFilterMode_Linear, .minFilter = WGPUFilterMode_Linear, .mipmapFilter = WGPUMipmapFilterMode_Linear, .lodMaxClamp = 32, .maxAnisotropy = A[n]};
    WGPUSampler s = wgpuDeviceCreateSampler(g.device, &d);
    WGPUBuffer b = cf_buf(32, NULL);
    cf_run("@group(0) @binding(0) var t: texture_2d<f32>;\n@group(0) @binding(1) var<storage, read_write> o: array<f32, 8>;\n@group(0) @binding(2) var s: sampler;\n"
           "@compute @workgroup_size(8) fn main(@builtin(local_invocation_index) i: u32) { let r = exp2(f32(i) * 0.75); o[i] = textureSampleGrad(t, s, vec2f(0.3, 0.5), vec2f(1.0 / 64.0, 0.0), vec2f(0.0, r / 64.0)).r * 255.0; }\n",
           (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, v), CF_BIND_BUF(1, b), CF_BIND_SAMPLER(2, s)}, 3, 1, 1, 1);
    float *o = bt_read_buffer(&g, b, 0, 32);
    cf_floats(NULL, o, 8);
    free(o);
    wgpuBufferRelease(b); wgpuSamplerRelease(s); wgpuTextureViewRelease(v); wgpuTextureRelease(t);
}
static void compare(uint32_t n) {
    cf_name("compare/%s", CMP[n + 1]);
    WGPUTextureDescriptor td = {.usage = U | WGPUTextureUsage_RenderAttachment, .dimension = WGPUTextureDimension_2D, .size = {2, 1, 1}, .format = WGPUTextureFormat_Depth16Unorm, .mipLevelCount = 1, .sampleCount = 1};
    WGPUTexture t = wgpuDeviceCreateTexture(g.device, &td);
    cf_write(t, 0, 0, 0, 0, WGPUTextureAspect_DepthOnly, (uint16_t[]){0x4000, 0xc000}, 4, 1, 2, 1, 1);
    WGPUTextureView v = wgpuTextureCreateView(t, NULL);
    WGPUSampler s = cf_sampler(WGPUFilterMode_Nearest, 0, (WGPUCompareFunction)(n + 1));
    WGPUBuffer b = cf_buf(32, NULL);
    cf_run("@group(0) @binding(0) var t: texture_depth_2d;\n@group(0) @binding(1) var<storage, read_write> o: array<f32, 8>;\n@group(0) @binding(2) var s: sampler_comparison;\n"
           "@compute @workgroup_size(1) fn main() { for (var i = 0u; i < 6u; i++) { let z = array<f32, 3>(0.1, 16384.0 / 65535.0, 0.9)[i % 3u]; o[i] = textureSampleCompareLevel(t, s, vec2f(0.25 + 0.5 * f32(i / 3u), 0.5), z); }\n"
           "  let q = textureGatherCompare(t, s, vec2f(0.5), 0.5); o[6] = q.x + 2.0 * q.y; o[7] = q.z + 2.0 * q.w; }\n",
           (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, v), CF_BIND_BUF(1, b), CF_BIND_SAMPLER(2, s)}, 3, 1, 1, 1);
    float *o = bt_read_buffer(&g, b, 0, 32);
    cf_floats(NULL, o, 8);
    free(o);
    wgpuBufferRelease(b); wgpuSamplerRelease(s); wgpuTextureViewRelease(v); wgpuTextureRelease(t);
}

/* Each view dimension over textures whose texels say where they are. */
static void view_dimension(uint32_t n) {
    static const struct { const char *name, *ty, *coord, *load; WGPUTextureViewDimension d; uint32_t base, layers; } C[] = {
        {"1d", "texture_1d<f32>", "0.6", "1", WGPUTextureViewDimension_1D, 0, 1}, {"2d", "texture_2d<f32>", "vec2f(0.6, 0.3)", "vec2(1, 0)", WGPUTextureViewDimension_2D, 0, 1},
        {"2d-layer-5", "texture_2d<f32>", "vec2f(0.6, 0.3)", "vec2(1, 0)", WGPUTextureViewDimension_2D, 5, 1}, {"2d-array", "texture_2d_array<f32>", "vec2f(0.6, 0.3), 2", "vec2(1, 0), 2", WGPUTextureViewDimension_2DArray, 3, 4},
        {"2d-array-out-of-range", "texture_2d_array<f32>", "vec2f(0.6, 0.3), 99", "vec2(1, 0), 99", WGPUTextureViewDimension_2DArray, 3, 4},
        {"3d", "texture_3d<f32>", "vec3f(0.6, 0.3, 0.8)", "vec3(1, 0, 3)", WGPUTextureViewDimension_3D, 0, 1},
        {"cube+x", "texture_cube<f32>", "vec3f(1, 0.2, 0.3)", "", WGPUTextureViewDimension_Cube, 6, 6}, {"cube-x", "texture_cube<f32>", "vec3f(-1, 0.2, 0.3)", "", WGPUTextureViewDimension_Cube, 6, 6},
        {"cube+y", "texture_cube<f32>", "vec3f(0.2, 1, 0.3)", "", WGPUTextureViewDimension_Cube, 6, 6}, {"cube-y", "texture_cube<f32>", "vec3f(0.2, -1, 0.3)", "", WGPUTextureViewDimension_Cube, 6, 6},
        {"cube+z", "texture_cube<f32>", "vec3f(0.2, 0.3, 1)", "", WGPUTextureViewDimension_Cube, 6, 6}, {"cube-z", "texture_cube<f32>", "vec3f(0.2, 0.3, -1)", "", WGPUTextureViewDimension_Cube, 6, 6},
        {"cube-array", "texture_cube_array<f32>", "vec3f(0.2, 0.3, -1), 1", "", WGPUTextureViewDimension_CubeArray, 0, 12}};
    if (n >= sizeof C / sizeof C[0]) return;
    cf_name("view/%s", C[n].name);
    WGPUTextureDimension td = C[n].d == WGPUTextureViewDimension_1D ? WGPUTextureDimension_1D : C[n].d == WGPUTextureViewDimension_3D ? WGPUTextureDimension_3D : WGPUTextureDimension_2D;
    uint32_t h = td == WGPUTextureDimension_1D ? 1 : 4, dz = td == WGPUTextureDimension_1D ? 1 : td == WGPUTextureDimension_3D ? 4 : 12;
    WGPUTextureDescriptor desc = {.usage = U, .dimension = td, .size = {4, h, dz}, .format = WGPUTextureFormat_RGBA8Unorm, .mipLevelCount = 1, .sampleCount = 1};
    WGPUTexture t = wgpuDeviceCreateTexture(g.device, &desc);
    uint8_t px[4 * 4 * 12 * 4];
    for (uint32_t i = 0; i < 4 * h * dz; i++) { uint8_t q[4] = {(uint8_t)(i % 4), (uint8_t)(i / 4 % h), (uint8_t)(i / (4 * h)), 255}; memcpy(px + i * 4, q, 4); }
    cf_write(t, 0, 0, 0, 0, 0, px, 16, h, 4, h, dz);
    WGPUTextureView v = cf_view(t, C[n].d, 0, 0, 1, C[n].base, C[n].layers);
    WGPUSampler s = cf_sampler(WGPUFilterMode_Nearest, 0, 0);
    WGPUBuffer b = cf_buf(32, NULL);
    char src[700], load[80];
    snprintf(load, sizeof load, *C[n].load ? "textureLoad(t, %s, 0)" : "vec4f(0)%s", C[n].load);
    snprintf(src, sizeof src, "@group(0) @binding(0) var t: %s;\n@group(0) @binding(1) var<storage, read_write> o: array<vec4f, 2>;\n@group(0) @binding(2) var s: sampler;\n"
             "@compute @workgroup_size(1) fn main() { o[0] = %s(t, s, %s%s) * 255; o[1] = %s * 255; }\n", C[n].ty, "textureSampleLevel", C[n].coord, ", 0", load);
    cf_run(src, (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, v), CF_BIND_BUF(1, b), CF_BIND_SAMPLER(2, s)}, 3, 1, 1, 1);
    float *o = bt_read_buffer(&g, b, 0, 32);
    cf_floats(NULL, o, 8);
    free(o);
    wgpuBufferRelease(b); wgpuSamplerRelease(s); wgpuTextureViewRelease(v); wgpuTextureRelease(t);
}
static void gather(uint32_t i0) {
    (void)i0;
    WGPUTexture t = cf_tex(4, 4, 1, 1, WGPUTextureFormat_RGBA8Uint, U);
    uint8_t px[64];
    for (int i = 0; i < 64; i++) px[i] = (uint8_t)i;
    cf_write(t, 0, 0, 0, 0, 0, px, 16, 4, 4, 4, 1);
    WGPUTextureView v = wgpuTextureCreateView(t, NULL);
    WGPUSampler s = cf_sampler(WGPUFilterMode_Nearest, 0, 0);
    WGPUBuffer b = cf_buf(64, NULL);
    cf_run("@group(0) @binding(0) var t: texture_2d<u32>;\n@group(0) @binding(1) var<storage, read_write> o: array<vec4u, 4>;\n@group(0) @binding(2) var s: sampler;\n"
           "@compute @workgroup_size(1) fn main() { o[0] = textureGather(0, t, s, vec2f(0.5)); o[1] = textureGather(3, t, s, vec2f(0.5)); o[2] = textureGather(1, t, s, vec2f(0.0)); o[3] = textureGather(2, t, s, vec2f(0.5), vec2i(1, -1)); }\n",
           (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, v), CF_BIND_BUF(1, b), CF_BIND_SAMPLER(2, s)}, 3, 1, 1, 1);
    uint32_t *o = bt_read_buffer(&g, b, 0, 64), w[16] = {36, 40, 24, 20, 39, 43, 27, 23, 1, 1, 1, 1, 26, 30, 14, 10};
    cf_expect(NULL, o, w, 64);
    free(o);
    wgpuBufferRelease(b); wgpuSamplerRelease(s); wgpuTextureViewRelease(v); wgpuTextureRelease(t);
}
/* Reading through an srgb view of a linear texture, and the other way round. */
static void view_format(uint32_t n) {
    const WGPUTextureFormat F[2] = {WGPUTextureFormat_RGBA8Unorm, WGPUTextureFormat_RGBA8UnormSrgb};
    cf_name("view-format/%s", n ? "linear-of-srgb" : "srgb-of-linear");
    WGPUTextureDescriptor d = {.usage = U | WGPUTextureUsage_RenderAttachment, .dimension = WGPUTextureDimension_2D, .size = {1, 1, 1}, .format = F[n], .mipLevelCount = 1, .sampleCount = 1, .viewFormatCount = 1, .viewFormats = &F[1 - n]};
    WGPUTexture t = wgpuDeviceCreateTexture(g.device, &d);
    WGPUTextureView v = wgpuTextureCreateView(t, &(WGPUTextureViewDescriptor){.format = F[1 - n], .mipLevelCount = 1, .arrayLayerCount = 1});
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPURenderPassColorAttachment ca = {.view = v, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0.2, 0.5, 0.8, 0.5}};
    WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &ca});
    wgpuRenderPassEncoderEnd(rp);
    wgpuRenderPassEncoderRelease(rp);
    bt_submit(&g, e);
    uint8_t *px = bt_read_texture(&g, t, 1, 1, 4);
    cf_hex("rendered", px, 4);
    free(px);
    WGPUBuffer b = cf_buf(16, NULL);
    cf_run("@group(0) @binding(0) var t: texture_2d<f32>;\n@group(0) @binding(1) var<storage, read_write> o: vec4f;\n@compute @workgroup_size(1) fn main() { o = textureLoad(t, vec2u(0), 0); }\n", (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, v), CF_BIND_BUF(1, b)}, 2, 1, 1, 1);
    float *o = bt_read_buffer(&g, b, 0, 16);
    cf_floats("loaded", o, 4);
    free(o);
    wgpuBufferRelease(b); wgpuTextureViewRelease(v); wgpuTextureRelease(t);
}

static const CfCheck CHECKS[] = {{"address", address, 5}, {"lod", lod, 5}, {"implicit", implicit, 3}, {"anisotropy", anisotropy, 6}, {"compare", compare, 8}, {"view", view_dimension, 13}, {"gather", gather, 0}, {"view-format", view_format, 2}};
CF_GROUP(cf_sampling, CHECKS, false);
