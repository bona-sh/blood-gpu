/* Invalid uses of the API: which call reports each one, and as what kind of error. Every check gets
 * a new device with default limits and no optional features. */
#include "cf.h"

/* Checks are the cases of a switch: CASE("name") starts one. */
#define GROUP(FN, PREFIX, ...) enum { FN##_base = __COUNTER__ + 1 }; static void FN(uint32_t n) { const char *prefix = PREFIX; __VA_ARGS__; switch ((int)n) { default: {
#define CASE(NAME) } break; case __COUNTER__ - BASE: { cf_name("%s/%s", prefix, NAME);
#define END(FN) } break; } cf_result(); } enum { FN##_count = __COUNTER__ - FN##_base }

/* ---- Helpers: each does one call at a named place ---- */
static WGPUBuffer buf(WGPUBufferUsage u, uint64_t size) { return wgpuDeviceCreateBuffer(g.device, &(WGPUBufferDescriptor){.usage = u, .size = size}); }
static WGPUTextureDescriptor TD(void) { return (WGPUTextureDescriptor){.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc, .dimension = WGPUTextureDimension_2D, .size = {16, 16, 4}, .format = WGPUTextureFormat_RGBA8Unorm, .mipLevelCount = 3, .sampleCount = 1}; }
static void make_texture(WGPUTextureDescriptor d) { cf_at("create"); wgpuDeviceCreateTexture(g.device, &d); }
static void make_view(WGPUTextureDescriptor d, WGPUTextureViewDescriptor v) { WGPUTexture t = wgpuDeviceCreateTexture(g.device, &d); cf_at("view"); wgpuTextureCreateView(t, &v); }
static WGPUSamplerDescriptor SD(void) { return (WGPUSamplerDescriptor){.magFilter = WGPUFilterMode_Linear, .minFilter = WGPUFilterMode_Linear, .mipmapFilter = WGPUMipmapFilterMode_Linear, .lodMaxClamp = 32, .maxAnisotropy = 1}; }
static void make_sampler(WGPUSamplerDescriptor d) { cf_at("create"); wgpuDeviceCreateSampler(g.device, &d); }
static WGPUBindGroupLayout bgl(const WGPUBindGroupLayoutEntry *e, size_t n) { return wgpuDeviceCreateBindGroupLayout(g.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = n, .entries = e}); }
static WGPUBindGroupLayout bgl1(WGPUBindGroupLayoutEntry e) { return bgl(&e, 1); }
static WGPUPipelineLayout pll(const WGPUBindGroupLayout *l, size_t n) { return wgpuDeviceCreatePipelineLayout(g.device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = n, .bindGroupLayouts = l}); }
static WGPUShaderModule wgsl(const char *s) { return bt_shader(&g, "n", s); }
static WGPUComputePipeline comp(const char *src, const char *entry, WGPUPipelineLayout l) {
    cf_at("shader");
    WGPUShaderModule m = wgsl(src);
    cf_at("pipeline");
    return wgpuDeviceCreateComputePipeline(g.device, &(WGPUComputePipelineDescriptor){.layout = l, .compute = {.module = m, .entryPoint = bt_sv(entry)}});
}
static WGPUCommandEncoder encoder(void) { return wgpuDeviceCreateCommandEncoder(g.device, NULL); }
static void finish_submit(WGPUCommandEncoder e) {
    cf_at("finish");
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
    if (cf_pending_errors()) return;             /* submitting an invalid command buffer is a check of its own */
    cf_at("submit");
    wgpuQueueSubmit(g.queue, 1, &cb);
}

#define BASE buffers_base
GROUP(buffers, "buffer")
    CASE("no-usage") cf_at("create"); buf(0, 16);
    CASE("unknown-usage") cf_at("create"); buf(1 << 20, 16);
    CASE("map-read-and-storage") cf_at("create"); buf(WGPUBufferUsage_MapRead | WGPUBufferUsage_Storage, 16);
    CASE("map-read-and-copy-src") cf_at("create"); buf(WGPUBufferUsage_MapRead | WGPUBufferUsage_CopySrc, 16);
    CASE("map-write-and-copy-dst") cf_at("create"); buf(WGPUBufferUsage_MapWrite | WGPUBufferUsage_CopyDst, 16);
    CASE("map-read-and-write") cf_at("create"); buf(WGPUBufferUsage_MapRead | WGPUBufferUsage_MapWrite, 16);
    CASE("zero-size") cf_at("create"); buf(WGPUBufferUsage_CopyDst, 0);
    CASE("over-limit") cf_at("create"); buf(WGPUBufferUsage_CopyDst, (256ull << 20) + 4);
    CASE("mapped-at-creation-unaligned") cf_at("create"); wgpuDeviceCreateBuffer(g.device, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_CopyDst, .size = 6, .mappedAtCreation = true});
    CASE("unaligned-size") cf_at("create"); buf(WGPUBufferUsage_CopyDst, 6);
    CASE("write/no-copy-dst") WGPUBuffer b = buf(WGPUBufferUsage_Storage, 16); cf_at("write"); wgpuQueueWriteBuffer(g.queue, b, 0, &n, 4);
    CASE("write/past-end") WGPUBuffer b = buf(WGPUBufferUsage_CopyDst, 16); uint32_t v[8] = {0}; cf_at("write"); wgpuQueueWriteBuffer(g.queue, b, 8, v, 16);
    CASE("write/offset-past-end") WGPUBuffer b = buf(WGPUBufferUsage_CopyDst, 16); cf_at("write"); wgpuQueueWriteBuffer(g.queue, b, 32, &n, 4);
    CASE("write/unaligned-offset") WGPUBuffer b = buf(WGPUBufferUsage_CopyDst, 16); cf_at("write"); wgpuQueueWriteBuffer(g.queue, b, 2, &n, 4);
    CASE("write/unaligned-size") WGPUBuffer b = buf(WGPUBufferUsage_CopyDst, 16); cf_at("write"); wgpuQueueWriteBuffer(g.queue, b, 0, &n, 3);
    CASE("write/zero-size") WGPUBuffer b = buf(WGPUBufferUsage_CopyDst, 16); cf_at("write"); wgpuQueueWriteBuffer(g.queue, b, 0, &n, 0);
    CASE("write/while-mapped") WGPUBuffer b = wgpuDeviceCreateBuffer(g.device, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_CopyDst, .size = 16, .mappedAtCreation = true}); cf_at("write"); wgpuQueueWriteBuffer(g.queue, b, 0, &n, 4);
    CASE("write/invalid-buffer") WGPUBuffer b = buf(0, 16); cf_errors(); cf_at("write"); wgpuQueueWriteBuffer(g.queue, b, 0, &n, 4);
    CASE("submit-while-mapped") WGPUBuffer b = wgpuDeviceCreateBuffer(g.device, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_CopyDst, .size = 16, .mappedAtCreation = true}); WGPUCommandEncoder e = encoder(); wgpuCommandEncoderClearBuffer(e, b, 0, 16); finish_submit(e);
    CASE("destroy-invalid") WGPUBuffer b = buf(0, 16); cf_errors(); cf_at("destroy"); wgpuBufferDestroy(b); cf_at("release"); wgpuBufferRelease(b);
END(buffers);
#undef BASE

static int g_map;
static void on_map(WGPUMapAsyncStatus s, WGPUStringView m, void *u1, void *u2) { (void)m; (void)u1; (void)u2; g_map = (int)s; }
static void map(WGPUBuffer b, WGPUMapMode mode, size_t off, size_t size) {
    g_map = 0;
    cf_at("map");
    wgpuBufferMapAsync(b, mode, off, size, (WGPUBufferMapCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous, .callback = on_map});
    bt_wait(&g);
    static const char *const S[] = {"callback never", "callback success", "callback cancelled", "callback error", "callback aborted", "callback unknown"};
    cf_at("after-map");
    cf_out("status", "%s", S[g_map <= 5 ? g_map : 5]);
}
#define BASE mapping_base
GROUP(mapping, "map")
    CASE("read-without-usage") map(buf(WGPUBufferUsage_CopyDst, 16), WGPUMapMode_Read, 0, 16);
    CASE("write-on-read-buffer") map(buf(WGPUBufferUsage_MapRead, 16), WGPUMapMode_Write, 0, 16);
    CASE("both-modes") map(buf(WGPUBufferUsage_MapRead, 16), WGPUMapMode_Read | WGPUMapMode_Write, 0, 16);
    CASE("no-mode") map(buf(WGPUBufferUsage_MapRead, 16), WGPUMapMode_None, 0, 16);
    CASE("past-end") map(buf(WGPUBufferUsage_MapRead, 16), WGPUMapMode_Read, 8, 16);
    CASE("unaligned-offset") map(buf(WGPUBufferUsage_MapRead, 16), WGPUMapMode_Read, 4, 8);
    CASE("unaligned-size") map(buf(WGPUBufferUsage_MapRead, 16), WGPUMapMode_Read, 0, 6);
    CASE("zero-size") map(buf(WGPUBufferUsage_MapRead, 16), WGPUMapMode_Read, 0, 0);
    CASE("invalid-buffer") WGPUBuffer b = buf(0, 16); cf_errors(); map(b, WGPUMapMode_Read, 0, 16);
    CASE("already-mapped") WGPUBuffer b = wgpuDeviceCreateBuffer(g.device, &(WGPUBufferDescriptor){.usage = WGPUBufferUsage_MapRead, .size = 16, .mappedAtCreation = true}); map(b, WGPUMapMode_Read, 0, 16);
    CASE("range-not-mapped") WGPUBuffer b = buf(WGPUBufferUsage_MapRead, 16); cf_at("range"); void const *p = wgpuBufferGetConstMappedRange(b, 0, 16); cf_out("range", "%s", p ? "a pointer" : "null");
    CASE("range-outside") WGPUBuffer b = buf(WGPUBufferUsage_MapRead, 32); map(b, WGPUMapMode_Read, 8, 8); cf_at("range"); void const *p = wgpuBufferGetConstMappedRange(b, 0, 8); cf_out("range", "%s", p ? "a pointer" : "null");
    CASE("range-unaligned") WGPUBuffer b = buf(WGPUBufferUsage_MapRead, 32); map(b, WGPUMapMode_Read, 0, 32); cf_at("range"); void const *p = wgpuBufferGetConstMappedRange(b, 4, 8); cf_out("range", "%s", p ? "a pointer" : "null");
    CASE("range-overlap") WGPUBuffer b = buf(WGPUBufferUsage_MapRead, 32); map(b, WGPUMapMode_Read, 0, 32); wgpuBufferGetConstMappedRange(b, 0, 16); cf_at("range"); void const *p = wgpuBufferGetConstMappedRange(b, 8, 16); cf_out("range", "%s", p ? "a pointer" : "null");
    CASE("writable-range-of-read-map") WGPUBuffer b = buf(WGPUBufferUsage_MapRead, 32); map(b, WGPUMapMode_Read, 0, 32); cf_at("range"); void *p = wgpuBufferGetMappedRange(b, 0, 16); cf_out("range", "%s", p ? "a pointer" : "null");
    CASE("unmap-unmapped") WGPUBuffer b = buf(WGPUBufferUsage_MapRead, 32); cf_at("unmap"); wgpuBufferUnmap(b);
END(mapping);
#undef BASE

#define BASE textures_base
GROUP(textures, "texture", WGPUTextureDescriptor d)
    CASE("zero-width") d = TD(); d.size.width = 0; make_texture(d);
    CASE("zero-layers") d = TD(); d.size.depthOrArrayLayers = 0; make_texture(d);
    CASE("zero-mips") d = TD(); d.mipLevelCount = 0; make_texture(d);
    CASE("zero-samples") d = TD(); d.sampleCount = 0; make_texture(d);
    CASE("too-many-mips") d = TD(); d.mipLevelCount = 6; make_texture(d);
    CASE("too-wide") d = TD(); d.size.width = 8193; make_texture(d);
    CASE("too-many-layers") d = TD(); d.size.depthOrArrayLayers = 257; make_texture(d);
    CASE("3d-too-deep") d = TD(); d.dimension = WGPUTextureDimension_3D; d.size.depthOrArrayLayers = 2049; make_texture(d);
    CASE("1d-with-height") d = TD(); d.dimension = WGPUTextureDimension_1D; d.mipLevelCount = 1; d.size.depthOrArrayLayers = 1; make_texture(d);
    CASE("1d-with-mips") d = TD(); d.dimension = WGPUTextureDimension_1D; d.size.height = d.size.depthOrArrayLayers = 1; make_texture(d);
    CASE("1d-render") d = TD(); d.dimension = WGPUTextureDimension_1D; d.size.height = d.size.depthOrArrayLayers = d.mipLevelCount = 1; d.usage = WGPUTextureUsage_RenderAttachment; make_texture(d);
    CASE("no-usage") d = TD(); d.usage = 0; make_texture(d);
    CASE("unknown-usage") d = TD(); d.usage = 1 << 20; make_texture(d);
    CASE("undefined-format") d = TD(); d.format = WGPUTextureFormat_Undefined; make_texture(d);
    CASE("unknown-format") d = TD(); d.format = (WGPUTextureFormat)0x500; make_texture(d);
    CASE("bc-without-feature") d = TD(); d.format = WGPUTextureFormat_BC1RGBAUnorm; make_texture(d);
    CASE("d32s8-without-feature") d = TD(); d.format = WGPUTextureFormat_Depth32FloatStencil8; make_texture(d);
    CASE("r16unorm-without-feature") d = TD(); d.format = WGPUTextureFormat_R16Unorm; make_texture(d);
    CASE("depth-3d") d = TD(); d.dimension = WGPUTextureDimension_3D; d.format = WGPUTextureFormat_Depth32Float; make_texture(d);
    CASE("render-not-renderable") d = TD(); d.format = WGPUTextureFormat_RGB9E5Ufloat; d.usage = WGPUTextureUsage_RenderAttachment; make_texture(d);
    CASE("storage-not-storable") d = TD(); d.format = WGPUTextureFormat_R8Unorm; d.usage = WGPUTextureUsage_StorageBinding; make_texture(d);
    CASE("storage-srgb") d = TD(); d.format = WGPUTextureFormat_RGBA8UnormSrgb; d.usage = WGPUTextureUsage_StorageBinding; make_texture(d);
    CASE("msaa-with-mips") d = TD(); d.sampleCount = 4; d.size.depthOrArrayLayers = 1; d.usage = WGPUTextureUsage_RenderAttachment; make_texture(d);
    CASE("msaa-layers") d = TD(); d.sampleCount = 4; d.mipLevelCount = 1; d.usage = WGPUTextureUsage_RenderAttachment; make_texture(d);
    CASE("msaa-not-renderable-usage") d = TD(); d.sampleCount = 4; d.mipLevelCount = d.size.depthOrArrayLayers = 1; d.usage = WGPUTextureUsage_TextureBinding; make_texture(d);
    CASE("msaa-storage") d = TD(); d.sampleCount = 4; d.mipLevelCount = d.size.depthOrArrayLayers = 1; d.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_StorageBinding; make_texture(d);
    CASE("msaa-3d") d = TD(); d.sampleCount = 4; d.mipLevelCount = 1; d.dimension = WGPUTextureDimension_3D; d.usage = WGPUTextureUsage_RenderAttachment; make_texture(d);
    CASE("three-samples") d = TD(); d.sampleCount = 3; d.mipLevelCount = d.size.depthOrArrayLayers = 1; d.usage = WGPUTextureUsage_RenderAttachment; make_texture(d);
    CASE("two-samples") d = TD(); d.sampleCount = 2; d.mipLevelCount = d.size.depthOrArrayLayers = 1; d.usage = WGPUTextureUsage_RenderAttachment; make_texture(d);
    CASE("eight-samples") d = TD(); d.sampleCount = 8; d.mipLevelCount = d.size.depthOrArrayLayers = 1; d.usage = WGPUTextureUsage_RenderAttachment; make_texture(d);
    CASE("view-format-unrelated") WGPUTextureFormat f = WGPUTextureFormat_R32Float; d = TD(); d.viewFormatCount = 1; d.viewFormats = &f; make_texture(d);
    CASE("undefined-dimension") d = TD(); d.dimension = WGPUTextureDimension_Undefined; make_texture(d);
END(textures);
#undef BASE

#define BASE views_base
GROUP(views, "view")
    CASE("mip-past-end") make_view(TD(), (WGPUTextureViewDescriptor){.baseMipLevel = 3, .mipLevelCount = 1, .arrayLayerCount = 1});
    CASE("too-many-mips") make_view(TD(), (WGPUTextureViewDescriptor){.baseMipLevel = 1, .mipLevelCount = 3, .arrayLayerCount = 1});
    CASE("layer-past-end") make_view(TD(), (WGPUTextureViewDescriptor){.mipLevelCount = 1, .baseArrayLayer = 4, .arrayLayerCount = 1});
    CASE("too-many-layers") make_view(TD(), (WGPUTextureViewDescriptor){.mipLevelCount = 1, .baseArrayLayer = 2, .arrayLayerCount = 3, .dimension = WGPUTextureViewDimension_2DArray});
    CASE("zero-mips") make_view(TD(), (WGPUTextureViewDescriptor){.mipLevelCount = 0, .arrayLayerCount = 1});
    CASE("zero-layers") make_view(TD(), (WGPUTextureViewDescriptor){.mipLevelCount = 1, .arrayLayerCount = 0});
    CASE("2d-of-four-layers") make_view(TD(), (WGPUTextureViewDescriptor){.mipLevelCount = 1, .arrayLayerCount = 4, .dimension = WGPUTextureViewDimension_2D});
    CASE("cube-of-four") make_view(TD(), (WGPUTextureViewDescriptor){.mipLevelCount = 1, .arrayLayerCount = 4, .dimension = WGPUTextureViewDimension_Cube});
    CASE("cube-not-square") WGPUTextureDescriptor d = TD(); d.size = (WGPUExtent3D){16, 8, 6}; make_view(d, (WGPUTextureViewDescriptor){.mipLevelCount = 1, .arrayLayerCount = 6, .dimension = WGPUTextureViewDimension_Cube});
    CASE("cube-array-of-seven") WGPUTextureDescriptor d = TD(); d.size.depthOrArrayLayers = 7; make_view(d, (WGPUTextureViewDescriptor){.mipLevelCount = 1, .arrayLayerCount = 7, .dimension = WGPUTextureViewDimension_CubeArray});
    CASE("3d-of-2d") make_view(TD(), (WGPUTextureViewDescriptor){.mipLevelCount = 1, .arrayLayerCount = 1, .dimension = WGPUTextureViewDimension_3D});
    CASE("other-format") make_view(TD(), (WGPUTextureViewDescriptor){.mipLevelCount = 1, .arrayLayerCount = 1, .format = WGPUTextureFormat_RGBA8UnormSrgb});
    CASE("depth-aspect-of-color") make_view(TD(), (WGPUTextureViewDescriptor){.mipLevelCount = 1, .arrayLayerCount = 1, .aspect = WGPUTextureAspect_DepthOnly});
    CASE("stencil-aspect-of-depth") WGPUTextureDescriptor d = TD(); d.format = WGPUTextureFormat_Depth32Float; make_view(d, (WGPUTextureViewDescriptor){.mipLevelCount = 1, .arrayLayerCount = 1, .aspect = WGPUTextureAspect_StencilOnly});
    CASE("usage-not-of-texture") make_view(TD(), (WGPUTextureViewDescriptor){.mipLevelCount = 1, .arrayLayerCount = 1, .usage = WGPUTextureUsage_RenderAttachment});
    CASE("of-invalid-texture") WGPUTextureDescriptor d = TD(); d.usage = 0; WGPUTexture t = wgpuDeviceCreateTexture(g.device, &d); cf_errors(); cf_at("view"); wgpuTextureCreateView(t, NULL);
END(views);
#undef BASE

#define BASE samplers_base
GROUP(samplers, "sampler", WGPUSamplerDescriptor d)
    CASE("negative-lod") d = SD(); d.lodMinClamp = -1; make_sampler(d);
    CASE("lod-reversed") d = SD(); d.lodMinClamp = 5; d.lodMaxClamp = 2; make_sampler(d);
    CASE("anisotropy-zero") d = SD(); d.maxAnisotropy = 0; make_sampler(d);
    CASE("anisotropy-nearest") d = SD(); d.maxAnisotropy = 4; d.minFilter = WGPUFilterMode_Nearest; make_sampler(d);
    CASE("anisotropy-3") d = SD(); d.maxAnisotropy = 3; make_sampler(d);
    CASE("anisotropy-64") d = SD(); d.maxAnisotropy = 64; make_sampler(d);
    CASE("border-without-feature") d = SD(); d.addressModeU = (WGPUAddressMode)WGPUNativeAddressMode_ClampToBorder; make_sampler(d);
    CASE("nan-lod") d = SD(); d.lodMinClamp = NAN; make_sampler(d);
END(samplers);
#undef BASE

#define BUFFER(B, V, T) {.binding = B, .visibility = V, .buffer = {.type = WGPUBufferBindingType_##T}}
#define CS WGPUShaderStage_Compute
#define VS WGPUShaderStage_Vertex
#define FS WGPUShaderStage_Fragment
#define BASE layouts_base
GROUP(layouts, "layout")
    CASE("duplicate-binding") cf_at("create"); bgl((WGPUBindGroupLayoutEntry[]){BUFFER(1, CS, Uniform), BUFFER(1, CS, Storage)}, 2);
    CASE("binding-number-over-limit") cf_at("create"); bgl1((WGPUBindGroupLayoutEntry)BUFFER(1000, CS, Uniform));
    CASE("storage-in-vertex") cf_at("create"); bgl1((WGPUBindGroupLayoutEntry)BUFFER(0, VS, Storage));
    CASE("storage-texture-in-vertex") cf_at("create"); bgl1((WGPUBindGroupLayoutEntry){.binding = 0, .visibility = VS, .storageTexture = {.access = WGPUStorageTextureAccess_WriteOnly, .format = WGPUTextureFormat_RGBA8Unorm, .viewDimension = WGPUTextureViewDimension_2D}});
    CASE("storage-texture-read-write") cf_at("create"); bgl1((WGPUBindGroupLayoutEntry){.binding = 0, .visibility = CS, .storageTexture = {.access = WGPUStorageTextureAccess_ReadWrite, .format = WGPUTextureFormat_RGBA8Unorm, .viewDimension = WGPUTextureViewDimension_2D}});
    CASE("storage-texture-format") cf_at("create"); bgl1((WGPUBindGroupLayoutEntry){.binding = 0, .visibility = CS, .storageTexture = {.access = WGPUStorageTextureAccess_WriteOnly, .format = WGPUTextureFormat_RGBA8UnormSrgb, .viewDimension = WGPUTextureViewDimension_2D}});
    CASE("storage-texture-cube") cf_at("create"); bgl1((WGPUBindGroupLayoutEntry){.binding = 0, .visibility = CS, .storageTexture = {.access = WGPUStorageTextureAccess_WriteOnly, .format = WGPUTextureFormat_RGBA8Unorm, .viewDimension = WGPUTextureViewDimension_Cube}});
    CASE("multisampled-filterable") cf_at("create"); bgl1((WGPUBindGroupLayoutEntry){.binding = 0, .visibility = FS, .texture = {.sampleType = WGPUTextureSampleType_Float, .viewDimension = WGPUTextureViewDimension_2D, .multisampled = true}});
    CASE("multisampled-3d") cf_at("create"); bgl1((WGPUBindGroupLayoutEntry){.binding = 0, .visibility = FS, .texture = {.sampleType = WGPUTextureSampleType_UnfilterableFloat, .viewDimension = WGPUTextureViewDimension_3D, .multisampled = true}});
    CASE("no-type") cf_at("create"); bgl1((WGPUBindGroupLayoutEntry){.binding = 0, .visibility = CS});
    CASE("two-types") cf_at("create"); bgl1((WGPUBindGroupLayoutEntry){.binding = 0, .visibility = CS, .buffer = {.type = WGPUBufferBindingType_Uniform}, .sampler = {.type = WGPUSamplerBindingType_Filtering}});
    CASE("no-visibility") cf_at("create"); bgl1((WGPUBindGroupLayoutEntry)BUFFER(0, 0, Uniform));
    CASE("unknown-visibility") cf_at("create"); bgl1((WGPUBindGroupLayoutEntry)BUFFER(0, 0x100, Uniform));
    CASE("too-many-uniforms") WGPUBindGroupLayoutEntry e[13]; for (uint32_t i = 0; i < 13; i++) e[i] = (WGPUBindGroupLayoutEntry)BUFFER(i, CS, Uniform); cf_at("create"); bgl(e, 13);
    CASE("too-many-storage-buffers") WGPUBindGroupLayoutEntry e[9]; for (uint32_t i = 0; i < 9; i++) e[i] = (WGPUBindGroupLayoutEntry)BUFFER(i, CS, Storage); cf_at("create"); bgl(e, 9);
    CASE("too-many-dynamic-uniforms") WGPUBindGroupLayoutEntry e[9]; for (uint32_t i = 0; i < 9; i++) { e[i] = (WGPUBindGroupLayoutEntry)BUFFER(i, CS, Uniform); e[i].buffer.hasDynamicOffset = true; } cf_at("create"); bgl(e, 9);
    CASE("too-many-dynamic-storage") WGPUBindGroupLayoutEntry e[5]; for (uint32_t i = 0; i < 5; i++) { e[i] = (WGPUBindGroupLayoutEntry)BUFFER(i, CS, Storage); e[i].buffer.hasDynamicOffset = true; } cf_at("create"); bgl(e, 5);
    CASE("array-without-feature") WGPUBindGroupLayoutEntryExtras x = {.chain = {.sType = (WGPUSType)WGPUSType_BindGroupLayoutEntryExtras}, .count = 2}; cf_at("create"); bgl1((WGPUBindGroupLayoutEntry){.nextInChain = &x.chain, .binding = 0, .visibility = CS, .texture = {.sampleType = WGPUTextureSampleType_Float, .viewDimension = WGPUTextureViewDimension_2D}});
    CASE("five-groups") WGPUBindGroupLayout l = bgl(NULL, 0); cf_at("pipeline-layout"); pll((WGPUBindGroupLayout[]){l, l, l, l, l}, 5);
    CASE("total-uniforms-over-limit") WGPUBindGroupLayoutEntry e[7]; for (uint32_t i = 0; i < 7; i++) e[i] = (WGPUBindGroupLayoutEntry)BUFFER(i, CS, Uniform); WGPUBindGroupLayout l = bgl(e, 7); cf_at("pipeline-layout"); pll((WGPUBindGroupLayout[]){l, l}, 2);
    CASE("total-dynamic-over-limit") WGPUBindGroupLayoutEntry e[3]; for (uint32_t i = 0; i < 3; i++) { e[i] = (WGPUBindGroupLayoutEntry)BUFFER(i, CS, Storage); e[i].buffer.hasDynamicOffset = true; } WGPUBindGroupLayout l = bgl(e, 3); cf_at("pipeline-layout"); pll((WGPUBindGroupLayout[]){l, l}, 2);
    CASE("of-invalid-group-layout") WGPUBindGroupLayout l = bgl((WGPUBindGroupLayoutEntry[]){BUFFER(1, CS, Uniform), BUFFER(1, CS, Storage)}, 2); cf_errors(); cf_at("pipeline-layout"); pll(&l, 1);
    CASE("immediates-without-feature") cf_at("pipeline-layout"); wgpuDeviceCreatePipelineLayout(g.device, &(WGPUPipelineLayoutDescriptor){.immediateSize = 16});
    CASE("null-group-layout") cf_at("pipeline-layout"); pll((WGPUBindGroupLayout[]){NULL}, 1);
END(layouts);
#undef BASE

static void group1(WGPUBindGroupLayoutEntry l, WGPUBindGroupEntry e) { WGPUBindGroupLayout bl = bgl1(l); cf_at("group"); cf_group(bl, &e, 1); }
static WGPUTextureView tview(WGPUTextureDescriptor d, WGPUTextureViewDimension v) { return cf_view(wgpuDeviceCreateTexture(g.device, &d), v, 0, 0, 1, 0, v == WGPUTextureViewDimension_2DArray ? 4 : 1); }
#define UNI (WGPUBindGroupLayoutEntry)BUFFER(0, CS, Uniform)
#define STO (WGPUBindGroupLayoutEntry)BUFFER(0, CS, Storage)
#define TEXTURE(S, D) (WGPUBindGroupLayoutEntry){.binding = 0, .visibility = CS, .texture = {.sampleType = WGPUTextureSampleType_##S, .viewDimension = WGPUTextureViewDimension_##D}}
#define BASE groups_base
GROUP(groups, "group")
    CASE("missing-entry") WGPUBindGroupLayout l = bgl1(UNI); cf_at("group"); cf_group(l, NULL, 0);
    CASE("extra-entry") WGPUBindGroupLayout l = bgl1(UNI); WGPUBuffer b = cf_buf(256, NULL); cf_at("group"); cf_group(l, (WGPUBindGroupEntry[]){CF_BIND_BUF(0, b), CF_BIND_BUF(1, b)}, 2);
    CASE("wrong-number") group1(UNI, (WGPUBindGroupEntry)CF_BIND_BUF(3, cf_buf(256, NULL)));
    CASE("duplicate-entry") WGPUBindGroupLayout l = bgl((WGPUBindGroupLayoutEntry[]){BUFFER(0, CS, Uniform), BUFFER(1, CS, Uniform)}, 2); WGPUBuffer b = cf_buf(256, NULL); cf_at("group"); cf_group(l, (WGPUBindGroupEntry[]){CF_BIND_BUF(0, b), CF_BIND_BUF(0, b)}, 2);
    CASE("sampler-for-buffer") group1(UNI, (WGPUBindGroupEntry)CF_BIND_SAMPLER(0, cf_sampler(WGPUFilterMode_Linear, 0, 0)));
    CASE("texture-for-buffer") group1(UNI, (WGPUBindGroupEntry)CF_BIND_VIEW(0, tview(TD(), WGPUTextureViewDimension_2D)));
    CASE("buffer-for-texture") group1(TEXTURE(Float, 2D), (WGPUBindGroupEntry)CF_BIND_BUF(0, cf_buf(256, NULL)));
    CASE("nothing-given") group1(UNI, (WGPUBindGroupEntry){.binding = 0});
    CASE("uniform-usage-missing") group1(UNI, (WGPUBindGroupEntry)CF_BIND_BUF(0, buf(WGPUBufferUsage_Storage, 256)));
    CASE("storage-usage-missing") group1(STO, (WGPUBindGroupEntry)CF_BIND_BUF(0, buf(WGPUBufferUsage_Uniform, 256)));
    CASE("unaligned-offset") group1(UNI, (WGPUBindGroupEntry){.binding = 0, .buffer = cf_buf(1024, NULL), .offset = 128, .size = 16});
    CASE("past-end") group1(UNI, (WGPUBindGroupEntry){.binding = 0, .buffer = cf_buf(512, NULL), .offset = 256, .size = 512});
    CASE("offset-past-end") group1(UNI, (WGPUBindGroupEntry){.binding = 0, .buffer = cf_buf(512, NULL), .offset = 1024, .size = WGPU_WHOLE_SIZE});
    CASE("zero-size") group1(UNI, (WGPUBindGroupEntry){.binding = 0, .buffer = cf_buf(512, NULL), .size = 0});
    CASE("uniform-too-large") group1(UNI, (WGPUBindGroupEntry)CF_BIND_BUF(0, cf_buf(65536 + 256, NULL)));
    CASE("storage-size-not-multiple-of-4") group1(STO, (WGPUBindGroupEntry){.binding = 0, .buffer = cf_buf(512, NULL), .size = 18});
    CASE("below-min-binding-size") WGPUBindGroupLayoutEntry e = UNI; e.buffer.minBindingSize = 64; group1(e, (WGPUBindGroupEntry){.binding = 0, .buffer = cf_buf(512, NULL), .size = 32});
    CASE("dimension-mismatch") group1(TEXTURE(Float, 2D), (WGPUBindGroupEntry)CF_BIND_VIEW(0, tview(TD(), WGPUTextureViewDimension_2DArray)));
    CASE("sample-type-mismatch") group1(TEXTURE(Uint, 2D), (WGPUBindGroupEntry)CF_BIND_VIEW(0, tview(TD(), WGPUTextureViewDimension_2D)));
    CASE("float32-as-filterable") WGPUTextureDescriptor d = TD(); d.format = WGPUTextureFormat_R32Float; group1(TEXTURE(Float, 2D), (WGPUBindGroupEntry)CF_BIND_VIEW(0, tview(d, WGPUTextureViewDimension_2D)));
    CASE("texture-usage-missing") WGPUTextureDescriptor d = TD(); d.usage = WGPUTextureUsage_CopyDst; group1(TEXTURE(Float, 2D), (WGPUBindGroupEntry)CF_BIND_VIEW(0, tview(d, WGPUTextureViewDimension_2D)));
    CASE("multisampled-mismatch") WGPUTextureDescriptor d = TD(); d.sampleCount = 4; d.mipLevelCount = d.size.depthOrArrayLayers = 1; d.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding; group1(TEXTURE(UnfilterableFloat, 2D), (WGPUBindGroupEntry)CF_BIND_VIEW(0, tview(d, WGPUTextureViewDimension_2D)));
    CASE("depth-stencil-both-aspects") WGPUTextureDescriptor d = TD(); d.format = WGPUTextureFormat_Depth24PlusStencil8; group1(TEXTURE(Depth, 2D), (WGPUBindGroupEntry)CF_BIND_VIEW(0, tview(d, WGPUTextureViewDimension_2D)));
    CASE("storage-format-mismatch") WGPUTextureDescriptor d = TD(); d.usage = WGPUTextureUsage_StorageBinding; d.format = WGPUTextureFormat_R32Float; group1((WGPUBindGroupLayoutEntry){.binding = 0, .visibility = CS, .storageTexture = {.access = WGPUStorageTextureAccess_WriteOnly, .format = WGPUTextureFormat_RGBA8Unorm, .viewDimension = WGPUTextureViewDimension_2D}}, (WGPUBindGroupEntry)CF_BIND_VIEW(0, tview(d, WGPUTextureViewDimension_2D)));
    CASE("storage-several-mips") WGPUTextureDescriptor d = TD(); d.usage = WGPUTextureUsage_StorageBinding; WGPUTextureView v = cf_view(wgpuDeviceCreateTexture(g.device, &d), WGPUTextureViewDimension_2D, 0, 0, 2, 0, 1); group1((WGPUBindGroupLayoutEntry){.binding = 0, .visibility = CS, .storageTexture = {.access = WGPUStorageTextureAccess_WriteOnly, .format = WGPUTextureFormat_RGBA8Unorm, .viewDimension = WGPUTextureViewDimension_2D}}, (WGPUBindGroupEntry)CF_BIND_VIEW(0, v));
    CASE("filtering-for-non-filtering") group1((WGPUBindGroupLayoutEntry){.binding = 0, .visibility = CS, .sampler = {.type = WGPUSamplerBindingType_NonFiltering}}, (WGPUBindGroupEntry)CF_BIND_SAMPLER(0, cf_sampler(WGPUFilterMode_Linear, 0, 0)));
    CASE("comparison-for-filtering") group1((WGPUBindGroupLayoutEntry){.binding = 0, .visibility = CS, .sampler = {.type = WGPUSamplerBindingType_Filtering}}, (WGPUBindGroupEntry)CF_BIND_SAMPLER(0, cf_sampler(WGPUFilterMode_Linear, 0, WGPUCompareFunction_Less)));
    CASE("plain-for-comparison") group1((WGPUBindGroupLayoutEntry){.binding = 0, .visibility = CS, .sampler = {.type = WGPUSamplerBindingType_Comparison}}, (WGPUBindGroupEntry)CF_BIND_SAMPLER(0, cf_sampler(WGPUFilterMode_Linear, 0, 0)));
    CASE("invalid-buffer") WGPUBuffer b = buf(0, 256); cf_errors(); group1(UNI, (WGPUBindGroupEntry)CF_BIND_BUF(0, b));
END(groups);
#undef BASE

/* ---- WGSL that must not compile ---- */
#define MAIN "@compute @workgroup_size(1) fn main() "
static const struct { const char *name, *src; } WGSL[] = {
    {"empty", ""}, {"missing-brace", MAIN "{ let a = 1;"}, {"stray-token", "$ fn a() {}"}, {"missing-semicolon", MAIN "{ let a = 1 let b = 2; }"}, {"unclosed-comment", "/* fn a() {}"}, {"not-utf8", "fn a() {} // \xff\xfe"},
    {"reserved-word", MAIN "{ let class = 1; }"}, {"underscore-names", MAIN "{ let __a = 1; }"}, {"unknown-name", MAIN "{ let a = b; }"}, {"unknown-function", MAIN "{ nothing(); }"}, {"unknown-type", "var<private> a: thing;"}, {"unknown-attribute", "@nothing fn a() {}"},
    {"unknown-enable", "enable made_up;\n" MAIN "{}"}, {"unknown-requires", "requires made_up;\n" MAIN "{}"}, {"f16-not-enabled", MAIN "{ let a = 1.0h; }"}, {"enable-without-feature", "enable f16;\n" MAIN "{ let a = 1.0h; }"}, {"enable-after-code", "fn a() {}\nenable f16;"},
    {"redefinition", "fn a() {}\nfn a() {}"}, {"redefinition-local", MAIN "{ let a = 1; let a = 2; }"}, {"parameter-shadowed-in-body", "fn f(a: i32) { let a = 1; }"}, {"recursion", "fn a() { b(); }\nfn b() { a(); }"}, {"self-recursive-type", "struct S { a: S }"}, {"use-before-local-definition", MAIN "{ let a = b; let b = 1; }"},
    {"type-mismatch", MAIN "{ let a: i32 = 1.5; }"}, {"int-plus-float", MAIN "{ let a = 1i + 1.0f; }"}, {"bool-plus-int", MAIN "{ let a = true + 1; }"}, {"u32-minus-i32", MAIN "{ let a = 1u - 1i; }"}, {"negate-u32", MAIN "{ let a = -(1u); }"}, {"not-of-int", MAIN "{ let a = !1; }"}, {"shift-by-i32", MAIN "{ let a = 1u << 1i; }"}, {"vector-size-mismatch", MAIN "{ let a = vec3f() + vec2f(); }"}, {"matrix-mismatch", MAIN "{ let a = mat2x3f() * mat2x3f(); }"},
    {"condition-not-bool", MAIN "{ if (1) {} }"}, {"while-not-bool", MAIN "{ while 1 { break; } }"}, {"switch-on-float", MAIN "{ switch (1.0f) { default: {} } }"}, {"switch-no-default", MAIN "{ switch (1) { case 1: {} } }"}, {"switch-duplicate-case", MAIN "{ switch (1) { case 1: {} case 1: {} default: {} } }"}, {"switch-two-defaults", MAIN "{ switch (1) { default: {} default: {} } }"},
    {"break-outside-loop", MAIN "{ break; }"}, {"continue-outside-loop", MAIN "{ continue; }"}, {"missing-return", "fn a() -> i32 { }"}, {"return-wrong-type", "fn a() -> i32 { return 1.5; }"}, {"return-value-from-void", "fn a() { return 1; }"}, {"return-in-continuing", MAIN "{ loop { break; continuing { return; } } }"}, {"unreachable-code", "fn a() -> i32 { return 1; return 2; }"},
    {"assign-to-let", MAIN "{ let a = 1; a = 2; }"}, {"assign-to-const", MAIN "{ const a = 1; a = 2; }"}, {"assign-to-parameter", "fn f(a: i32) { a = 2; }"}, {"assign-to-swizzle", MAIN "{ var a = vec3f(); a.xy = vec2f(); }"}, {"assign-wrong-type", MAIN "{ var a = 1; a = 1.5; }"}, {"increment-float", MAIN "{ var a = 1.0; a++; }"}, {"assign-to-uniform", "@group(0) @binding(0) var<uniform> u: vec4f;\n" MAIN "{ u.x = 1.0; }"}, {"assign-to-read-storage", "@group(0) @binding(0) var<storage, read> u: vec4f;\n" MAIN "{ u.x = 1.0; }"},
    {"too-few-arguments", "fn f(a: i32, b: i32) {}\n" MAIN "{ f(1); }"}, {"too-many-arguments", "fn f(a: i32) {}\n" MAIN "{ f(1, 2); }"}, {"argument-type", "fn f(a: i32) {}\n" MAIN "{ f(1.5f); }"}, {"builtin-argument", MAIN "{ let a = sin(1u); }"}, {"unused-result", MAIN "{ sin(1.0); }"}, {"void-as-value", "fn f() {}\n" MAIN "{ let a = f(); }"},
    {"constructor-count", MAIN "{ let a = vec3f(1.0, 2.0); }"}, {"constructor-too-many", MAIN "{ let a = vec2f(1.0, 2.0, 3.0); }"}, {"array-count", MAIN "{ let a = array<i32, 3>(1, 2); }"}, {"bad-swizzle", MAIN "{ let a = vec2f().z; }"}, {"mixed-swizzle", MAIN "{ let a = vec4f().xg; }"}, {"no-such-member", "struct S { a: i32 }\n" MAIN "{ let a = S().b; }"}, {"index-with-float", MAIN "{ let a = vec4f()[1.0]; }"}, {"index-out-of-range", MAIN "{ let a = vec4f()[4]; }"}, {"array-index-out-of-range", MAIN "{ var a: array<i32, 3>; let b = a[3]; }"}, {"negative-index", MAIN "{ var a: array<i32, 3>; let b = a[-1]; }"},
    {"divide-by-zero", MAIN "{ let a = 1 / 0; }"}, {"const-overflow", MAIN "{ let a = 2147483647i + 1i; }"}, {"literal-too-large", MAIN "{ let a = 4294967296u; }"}, {"float-too-large", MAIN "{ let a = 1e40f; }"}, {"const-sqrt-negative", MAIN "{ const a = sqrt(-1.0); }"}, {"const-not-const", MAIN "{ var a = 1; const b = a; }"}, {"shift-too-far", MAIN "{ let a = 1u << 32u; }"}, {"const-assert", "const_assert 1 > 2;"}, {"const-assert-local", MAIN "{ const_assert false; }"},
    {"array-zero", "var<private> a: array<i32, 0>;"}, {"array-negative", "var<private> a: array<i32, -1>;"}, {"runtime-array-private", "var<private> a: array<i32>;"}, {"runtime-array-not-last", "struct S { a: array<i32>, b: i32 }\n@group(0) @binding(0) var<storage> s: S;\n" MAIN "{ let a = s.b; }"}, {"runtime-array-in-uniform", "@group(0) @binding(0) var<uniform> s: array<vec4f>;\n" MAIN "{ let a = s[0]; }"},
    {"empty-struct", "struct S {}"}, {"duplicate-member", "struct S { a: i32, a: i32 }"}, {"bool-in-storage", "@group(0) @binding(0) var<storage> s: bool;\n" MAIN "{ let a = s; }"}, {"uniform-array-stride", "@group(0) @binding(0) var<uniform> s: array<f32, 4>;\n" MAIN "{ let a = s[0]; }"}, {"uniform-struct-alignment", "struct A { a: f32 }\nstruct S { x: f32, b: A }\n@group(0) @binding(0) var<uniform> s: S;\n" MAIN "{ let a = s.b.a; }"}, {"align-not-power", "struct S { @align(3) a: i32 }"}, {"size-too-small", "struct S { @size(2) a: i32 }"}, {"align-too-small", "struct S { @align(2) a: i32 }"},
    {"no-binding", "@group(0) var<uniform> a: vec4f;\n" MAIN "{ let b = a; }"}, {"no-group-or-binding", "var<uniform> a: vec4f;\n" MAIN "{ let b = a; }"}, {"binding-on-private", "@group(0) @binding(0) var<private> a: vec4f;\n" MAIN "{ let b = a; }"}, {"same-binding-twice", "@group(0) @binding(0) var<uniform> a: vec4f;\n@group(0) @binding(0) var<uniform> b: vec4f;\n" MAIN "{ let c = a + b; }"}, {"negative-binding", "@group(0) @binding(-1) var<uniform> a: vec4f;"}, {"storage-var-initializer", "@group(0) @binding(0) var<storage> a: i32 = 1;"}, {"workgroup-initializer", "var<workgroup> a: i32 = 1;"}, {"unknown-address-space", "var<nothing> a: i32;"}, {"write-only-storage", "@group(0) @binding(0) var<storage, write> a: i32;"},
    {"atomic-plain-read", "var<workgroup> a: atomic<u32>;\n" MAIN "{ let b = a; }"}, {"atomic-of-float", "var<workgroup> a: atomic<f32>;"}, {"atomic-in-private", "var<private> a: atomic<u32>;\n" MAIN "{ atomicAdd(&a, 1u); }"}, {"atomic-read-only", "@group(0) @binding(0) var<storage, read> a: atomic<u32>;\n" MAIN "{ let b = atomicLoad(&a); }"}, {"pointer-to-let", MAIN "{ let a = 1; let p = &a; }"}, {"deref-non-pointer", MAIN "{ let a = 1; let b = *a; }"}, {"pointer-to-swizzle", MAIN "{ var a = vec2f(); let p = &a.xy; }"},
    {"workgroup-size-missing", "@compute fn main() {}"}, {"workgroup-size-zero", "@compute @workgroup_size(0) fn main() {}"}, {"workgroup-size-negative", "@compute @workgroup_size(-1) fn main() {}"}, {"workgroup-size-float", "@compute @workgroup_size(1.5) fn main() {}"}, {"compute-returns", "@compute @workgroup_size(1) fn main() -> @location(0) f32 { return 1.0; }"}, {"compute-location-input", "@compute @workgroup_size(1) fn main(@location(0) a: f32) {}"}, {"two-stages", "@compute @vertex @workgroup_size(1) fn main() {}"},
    {"vertex-no-position", "@vertex fn v() -> @location(0) vec4f { return vec4f(); }"}, {"vertex-returns-nothing", "@vertex fn v() {}"}, {"io-without-attribute", "@fragment fn f(a: f32) -> @location(0) vec4f { return vec4f(a); }"}, {"io-bool", "@fragment fn f(@location(0) a: bool) -> @location(0) vec4f { return vec4f(); }"}, {"io-matrix", "@fragment fn f(@location(0) a: mat2x2f) -> @location(0) vec4f { return vec4f(); }"}, {"integer-without-flat", "@fragment fn f(@location(0) a: u32) -> @location(0) vec4f { return vec4f(); }"}, {"same-location-twice", "@fragment fn f(@location(0) a: f32, @location(0) b: f32) -> @location(0) vec4f { return vec4f(); }"}, {"builtin-wrong-type", "@vertex fn v(@builtin(vertex_index) i: i32) -> @builtin(position) vec4f { return vec4f(); }"}, {"builtin-wrong-stage", "@fragment fn f(@builtin(vertex_index) i: u32) -> @location(0) vec4f { return vec4f(); }"}, {"builtin-unknown", "@fragment fn f(@builtin(nothing) i: u32) {}"}, {"builtin-twice", "@vertex fn v(@builtin(vertex_index) i: u32, @builtin(vertex_index) j: u32) -> @builtin(position) vec4f { return vec4f(); }"}, {"interpolate-unknown", "@fragment fn f(@location(0) @interpolate(wobbly) a: f32) {}"},
    {"derivative-in-compute", MAIN "{ let a = dpdx(1.0); }"}, {"discard-in-compute", MAIN "{ discard; }"}, {"barrier-in-fragment", "@fragment fn f() { workgroupBarrier(); }"}, {"workgroup-in-fragment", "var<workgroup> w: i32;\n@fragment fn f() { w = 1; }"}, {"sample-in-compute", "@group(0) @binding(0) var t: texture_2d<f32>;\n@group(0) @binding(1) var s: sampler;\n" MAIN "{ let a = textureSample(t, s, vec2f()); }"}, {"sample-in-branch", "@group(0) @binding(0) var t: texture_2d<f32>;\n@group(0) @binding(1) var s: sampler;\n@fragment fn f(@location(0) a: f32) -> @location(0) vec4f { if (a > 0.5) { return textureSample(t, s, vec2f(a)); } return vec4f(); }"}, {"barrier-in-branch", "@compute @workgroup_size(4) fn main(@builtin(local_invocation_index) i: u32) { if (i == 0u) { workgroupBarrier(); } }"},
    {"texture-wrong-coordinates", "@group(0) @binding(0) var t: texture_2d<f32>;\n" MAIN "{ let a = textureLoad(t, vec3u(), 0); }"}, {"load-without-level", "@group(0) @binding(0) var t: texture_2d<f32>;\n" MAIN "{ let a = textureLoad(t, vec2u()); }"}, {"sample-integer-texture", "@group(0) @binding(0) var t: texture_2d<u32>;\n@group(0) @binding(1) var s: sampler;\n@fragment fn f() -> @location(0) vec4f { return vec4f(textureSample(t, s, vec2f())); }"}, {"compare-with-plain-sampler", "@group(0) @binding(0) var t: texture_depth_2d;\n@group(0) @binding(1) var s: sampler;\n@fragment fn f() -> @location(0) vec4f { return vec4f(textureSampleCompare(t, s, vec2f(), 0.5)); }"}, {"store-to-sampled", "@group(0) @binding(0) var t: texture_2d<f32>;\n" MAIN "{ textureStore(t, vec2u(), vec4f()); }"}, {"load-write-only", "@group(0) @binding(0) var t: texture_storage_2d<rgba8unorm, write>;\n" MAIN "{ let a = textureLoad(t, vec2u()); }"}, {"storage-bad-format", "@group(0) @binding(0) var t: texture_storage_2d<rgba9unorm, write>;"}, {"store-wrong-value", "@group(0) @binding(0) var t: texture_storage_2d<rgba8unorm, write>;\n" MAIN "{ textureStore(t, vec2u(), vec4u()); }"}, {"texture-bool", "@group(0) @binding(0) var t: texture_2d<bool>;"}, {"sample-offset-not-const", "@group(0) @binding(0) var t: texture_2d<f32>;\n@group(0) @binding(1) var s: sampler;\n@fragment fn f(@location(0) @interpolate(flat) o: vec2i) -> @location(0) vec4f { return textureSample(t, s, vec2f(), o); }"},
    {"override-id-twice", "@id(1) override a: i32 = 1;\n@id(1) override b: i32 = 2;\n" MAIN "{}"}, {"override-vector", "override a: vec2f = vec2f();"}, {"id-on-const", "@id(1) const a = 1;"}, {"let-at-module-scope", "let a = 1;"}, {"var-without-type", "var<private> a;"}, {"nested-function", "fn a() { fn b() {} }"}, {"function-as-value", "fn a() {}\n" MAIN "{ let b = a; }"}, {"type-as-value", MAIN "{ let a = i32; }"}, {"entry-point-called", "@compute @workgroup_size(1) fn a() {}\nfn b() { a(); }"}, {"phony-of-void", "fn a() {}\n" MAIN "{ _ = a(); }"},
    {"loop-without-exit", "fn a() { loop {} }"}, {"break-if-outside-continuing", MAIN "{ loop { break if true; } }"}, {"compare-vectors-in-if", MAIN "{ if (vec2f() == vec2f()) {} }"}, {"compare-structs", "struct S { a: i32 }\n" MAIN "{ let a = S() == S(); }"}, {"compare-chained", MAIN "{ let a = 1 < 2 < 3; }"}, {"mixed-logical", MAIN "{ let a = true && false || true; }"}, {"mixed-bitwise", MAIN "{ let a = 1 | 2 & 3; }"}, {"diagnostic-unknown-severity", "diagnostic(loud, derivative_uniformity);\n" MAIN "{}"}, {"immediate-without-feature", "var<immediate> a: u32;\n" MAIN "{ let b = a; }"}, {"nul-in-source", NULL}};
static void bad_wgsl(uint32_t n) {
    cf_name("wgsl/%s", WGSL[n].name);
    cf_at("create");
    WGPUShaderSourceWGSL s = {.chain = {.sType = WGPUSType_ShaderSourceWGSL}, .code = WGSL[n].src ? bt_sv(WGSL[n].src) : (WGPUStringView){"fn a() {}\0fn b() {", 18}};
    wgpuDeviceCreateShaderModule(g.device, &(WGPUShaderModuleDescriptor){.nextInChain = &s.chain});
    cf_result();
}

static void compute1(const char *src, WGPUPipelineLayout l) { comp(src, "main", l); }
#define BASE compute_base
GROUP(compute, "compute-pipeline")
    CASE("no-such-entry") comp(MAIN "{}", "other", NULL);
    CASE("entry-of-other-stage") comp("@vertex fn main() -> @builtin(position) vec4f { return vec4f(); }", "main", NULL);
    CASE("invalid-module") WGPUShaderModule m = wgsl("nonsense"); cf_errors(); cf_at("pipeline"); wgpuDeviceCreateComputePipeline(g.device, &(WGPUComputePipelineDescriptor){.compute = {.module = m, .entryPoint = bt_sv("main")}});
    CASE("workgroup-too-large") compute1("@compute @workgroup_size(257) fn main() {}", NULL);
    CASE("too-many-invocations") compute1("@compute @workgroup_size(32, 32) fn main() {}", NULL);
    CASE("workgroup-memory-over-limit") compute1("var<workgroup> w: array<u32, 5000>;\n" MAIN "{ w[0] = 1u; }", NULL);
    CASE("layout-missing-group") compute1("@group(1) @binding(0) var<uniform> u: vec4f;\n" MAIN "{ let a = u; }", pll((WGPUBindGroupLayout[]){bgl(NULL, 0)}, 1));
    CASE("layout-missing-binding") compute1("@group(0) @binding(0) var<uniform> u: vec4f;\n" MAIN "{ let a = u; }", pll((WGPUBindGroupLayout[]){bgl(NULL, 0)}, 1));
    CASE("layout-wrong-type") compute1("@group(0) @binding(0) var<uniform> u: vec4f;\n" MAIN "{ let a = u; }", pll((WGPUBindGroupLayout[]){bgl1(STO)}, 1));
    CASE("layout-wrong-visibility") compute1("@group(0) @binding(0) var<uniform> u: vec4f;\n" MAIN "{ let a = u; }", pll((WGPUBindGroupLayout[]){bgl1((WGPUBindGroupLayoutEntry)BUFFER(0, FS, Uniform))}, 1));
    CASE("layout-read-only-for-writable") compute1("@group(0) @binding(0) var<storage, read_write> u: vec4f;\n" MAIN "{ u.x = 1.0; }", pll((WGPUBindGroupLayout[]){bgl1((WGPUBindGroupLayoutEntry)BUFFER(0, CS, ReadOnlyStorage))}, 1));
    CASE("layout-binding-size-too-small") WGPUBindGroupLayoutEntry e = UNI; e.buffer.minBindingSize = 16; compute1("@group(0) @binding(0) var<uniform> u: mat4x4f;\n" MAIN "{ let a = u; }", pll((WGPUBindGroupLayout[]){bgl1(e)}, 1));
    CASE("layout-texture-type") compute1("@group(0) @binding(0) var t: texture_2d<u32>;\n" MAIN "{ let a = textureLoad(t, vec2u(), 0); }", pll((WGPUBindGroupLayout[]){bgl1(TEXTURE(Float, 2D))}, 1));
    CASE("layout-texture-dimension") compute1("@group(0) @binding(0) var t: texture_3d<f32>;\n" MAIN "{ let a = textureLoad(t, vec3u(), 0); }", pll((WGPUBindGroupLayout[]){bgl1(TEXTURE(Float, 2D))}, 1));
    CASE("group-over-limit") compute1("@group(4) @binding(0) var<uniform> u: vec4f;\n" MAIN "{ let a = u; }", NULL);
    CASE("too-many-bindings") compute1("@group(0) @binding(0) var<storage> a: u32;\n@group(0) @binding(1) var<storage> b: u32;\n@group(0) @binding(2) var<storage> c: u32;\n@group(0) @binding(3) var<storage> d: u32;\n@group(0) @binding(4) var<storage> e: u32;\n@group(0) @binding(5) var<storage> f: u32;\n@group(0) @binding(6) var<storage> g: u32;\n@group(0) @binding(7) var<storage> h: u32;\n@group(0) @binding(8) var<storage> i: u32;\n" MAIN "{ let x = a + b + c + d + e + f + g + h + i; }", NULL);
    CASE("read-write-storage-texture") compute1("@group(0) @binding(0) var t: texture_storage_2d<rgba8unorm, read_write>;\n" MAIN "{ textureStore(t, vec2u(), textureLoad(t, vec2u())); }", NULL);
    CASE("constant-missing") compute1("override a: u32;\n@group(0) @binding(0) var<storage, read_write> o: u32;\n" MAIN "{ o = a; }", NULL);
    CASE("constant-unknown") WGPUShaderModule m = wgsl(MAIN "{}"); WGPUConstantEntry c = {.key = bt_sv("zzz"), .value = 1}; cf_at("pipeline"); wgpuDeviceCreateComputePipeline(g.device, &(WGPUComputePipelineDescriptor){.compute = {.module = m, .entryPoint = bt_sv("main"), .constantCount = 1, .constants = &c}});
    CASE("constant-by-name-with-id") WGPUShaderModule m = wgsl("@id(3) override a: u32 = 1;\n@group(0) @binding(0) var<storage, read_write> o: u32;\n" MAIN "{ o = a; }"); WGPUConstantEntry c = {.key = bt_sv("a"), .value = 1}; cf_at("pipeline"); wgpuDeviceCreateComputePipeline(g.device, &(WGPUComputePipelineDescriptor){.compute = {.module = m, .entryPoint = bt_sv("main"), .constantCount = 1, .constants = &c}});
    CASE("constant-out-of-range") WGPUShaderModule m = wgsl("override a: u32 = 1;\n@group(0) @binding(0) var<storage, read_write> o: u32;\n" MAIN "{ o = a; }"); WGPUConstantEntry c = {.key = bt_sv("a"), .value = -1}; cf_at("pipeline"); wgpuDeviceCreateComputePipeline(g.device, &(WGPUComputePipelineDescriptor){.compute = {.module = m, .entryPoint = bt_sv("main"), .constantCount = 1, .constants = &c}});
    CASE("constant-nan") WGPUShaderModule m = wgsl("override a: f32 = 1;\n@group(0) @binding(0) var<storage, read_write> o: f32;\n" MAIN "{ o = a; }"); WGPUConstantEntry c = {.key = bt_sv("a"), .value = NAN}; cf_at("pipeline"); wgpuDeviceCreateComputePipeline(g.device, &(WGPUComputePipelineDescriptor){.compute = {.module = m, .entryPoint = bt_sv("main"), .constantCount = 1, .constants = &c}});
    CASE("override-workgroup-size-zero") WGPUShaderModule m = wgsl("override a: u32 = 1;\n@compute @workgroup_size(a) fn main() {}"); WGPUConstantEntry c = {.key = bt_sv("a"), .value = 0}; cf_at("pipeline"); wgpuDeviceCreateComputePipeline(g.device, &(WGPUComputePipelineDescriptor){.compute = {.module = m, .entryPoint = bt_sv("main"), .constantCount = 1, .constants = &c}});
    CASE("get-layout-out-of-range") WGPUComputePipeline p = comp(MAIN "{}", "main", NULL); cf_at("get-layout"); wgpuComputePipelineGetBindGroupLayout(p, 7);
    CASE("get-layout-of-invalid") WGPUComputePipeline p = comp(MAIN "{}", "other", NULL); cf_errors(); cf_at("get-layout"); wgpuComputePipelineGetBindGroupLayout(p, 0);
    CASE("auto-layout-in-pipeline-layout") WGPUComputePipeline p = comp("@group(0) @binding(0) var<uniform> u: vec4f;\n" MAIN "{ let a = u; }", "main", NULL); WGPUBindGroupLayout l = wgpuComputePipelineGetBindGroupLayout(p, 0); cf_at("pipeline-layout"); pll(&l, 1);
END(compute);
#undef BASE

/* ---- Render pipelines: a valid one that each case spoils ---- */
static struct {
    WGPUVertexAttribute at[20]; WGPUVertexBufferLayout vb[10]; WGPUBlendState blend; WGPUColorTargetState target[9]; WGPUFragmentState fs; WGPUDepthStencilState ds; WGPURenderPipelineDescriptor d; const char *src;
} R;
static void rp(void) {
    memset(&R, 0, sizeof R);
    R.src = "@vertex fn vs(@location(0) a: vec4f) -> @builtin(position) vec4f { return a; }\n@fragment fn fs() -> @location(0) vec4f { return vec4f(); }\n";
    R.at[0] = (WGPUVertexAttribute){.format = WGPUVertexFormat_Float32x4};
    R.vb[0] = (WGPUVertexBufferLayout){.stepMode = WGPUVertexStepMode_Vertex, .arrayStride = 16, .attributeCount = 1, .attributes = R.at};
    R.blend = (WGPUBlendState){.color = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_One, .dstFactor = WGPUBlendFactor_Zero}, .alpha = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_One, .dstFactor = WGPUBlendFactor_Zero}};
    for (int i = 0; i < 9; i++) R.target[i] = (WGPUColorTargetState){.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    R.fs = (WGPUFragmentState){.entryPoint = bt_sv("fs"), .targetCount = 1, .targets = R.target};
    R.ds = (WGPUDepthStencilState){.format = WGPUTextureFormat_Depth32Float, .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Less};
    R.d = (WGPURenderPipelineDescriptor){.vertex = {.entryPoint = bt_sv("vs"), .bufferCount = 1, .buffers = R.vb}, .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .multisample = {.count = 1, .mask = ~0u}, .fragment = &R.fs};
}
static WGPURenderPipeline rp_make(void) {
    cf_at("shader");
    WGPUShaderModule m = wgsl(R.src);
    R.d.vertex.module = R.fs.module = m;
    cf_at("pipeline");
    return wgpuDeviceCreateRenderPipeline(g.device, &R.d);
}
#define FS_OF(BODY) "@vertex fn vs(@location(0) a: vec4f) -> @builtin(position) vec4f { return a; }\n" BODY
#define BASE render_base
GROUP(render, "render-pipeline")
    CASE("valid") rp(); rp_make();
    CASE("vertex-attribute-missing") rp(); R.vb[0].attributeCount = 0; rp_make();
    CASE("vertex-format-mismatch") rp(); R.at[0].format = WGPUVertexFormat_Uint32x4; rp_make();
    CASE("vertex-attribute-past-stride") rp(); R.at[0].offset = 4; rp_make();
    CASE("vertex-attribute-unaligned") rp(); R.at[0].offset = 2; R.vb[0].arrayStride = 32; rp_make();
    CASE("vertex-stride-unaligned") rp(); R.vb[0].arrayStride = 18; rp_make();
    CASE("vertex-stride-over-limit") rp(); R.vb[0].arrayStride = 2052; rp_make();
    CASE("vertex-location-twice") rp(); R.at[1] = R.at[0]; R.vb[0].attributeCount = 2; rp_make();
    CASE("vertex-location-over-limit") rp(); R.at[1] = (WGPUVertexAttribute){.format = WGPUVertexFormat_Float32, .shaderLocation = 16}; R.vb[0].attributeCount = 2; rp_make();
    CASE("vertex-too-many-buffers") rp(); for (int i = 1; i < 9; i++) { R.vb[i] = R.vb[0]; R.at[i] = (WGPUVertexAttribute){.format = WGPUVertexFormat_Float32, .shaderLocation = (uint32_t)i}; R.vb[i].attributes = &R.at[i]; } R.d.vertex.bufferCount = 9; rp_make();
    CASE("vertex-too-many-attributes") rp(); for (int i = 0; i < 17; i++) R.at[i] = (WGPUVertexAttribute){.format = WGPUVertexFormat_Float32, .shaderLocation = (uint32_t)i}; R.vb[0].attributeCount = 17; rp_make();
    CASE("vertex-entry-missing") rp(); R.d.vertex.entryPoint = bt_sv("zz"); rp_make();
    CASE("fragment-entry-missing") rp(); R.fs.entryPoint = bt_sv("zz"); rp_make();
    CASE("fragment-entry-is-vertex") rp(); R.fs.entryPoint = bt_sv("vs"); rp_make();
    CASE("varying-missing") rp(); R.src = FS_OF("@fragment fn fs(@location(0) a: f32) -> @location(0) vec4f { return vec4f(a); }\n"); rp_make();
    CASE("varying-type") rp(); R.src = "struct V { @builtin(position) p: vec4f, @location(0) c: vec2f }\n@vertex fn vs(@location(0) a: vec4f) -> V { return V(a, a.xy); }\n@fragment fn fs(@location(0) a: f32) -> @location(0) vec4f { return vec4f(a); }\n"; rp_make();
    CASE("varying-interpolation") rp(); R.src = "struct V { @builtin(position) p: vec4f, @location(0) @interpolate(flat) c: f32 }\n@vertex fn vs(@location(0) a: vec4f) -> V { return V(a, a.x); }\n@fragment fn fs(@location(0) a: f32) -> @location(0) vec4f { return vec4f(a); }\n"; rp_make();
    CASE("varying-location-over-limit") rp(); R.src = "struct V { @builtin(position) p: vec4f, @location(16) c: f32 }\n@vertex fn vs(@location(0) a: vec4f) -> V { return V(a, a.x); }\n@fragment fn fs(@location(16) a: f32) -> @location(0) vec4f { return vec4f(a); }\n"; rp_make();
    CASE("output-missing") rp(); R.src = FS_OF("@fragment fn fs() {}\n"); rp_make();
    CASE("output-missing-no-write") rp(); R.src = FS_OF("@fragment fn fs() {}\n"); R.target[0].writeMask = 0; rp_make();
    CASE("output-type") rp(); R.src = FS_OF("@fragment fn fs() -> @location(0) vec4u { return vec4u(); }\n"); rp_make();
    CASE("output-too-few-components") rp(); R.src = FS_OF("@fragment fn fs() -> @location(0) vec2f { return vec2f(); }\n"); rp_make();
    CASE("output-without-target") rp(); R.src = FS_OF("@fragment fn fs() -> @location(1) vec4f { return vec4f(); }\n"); R.target[0].writeMask = 0; rp_make();
    CASE("too-many-targets") rp(); R.fs.targetCount = 9; rp_make();
    CASE("targets-bytes-over-limit") rp(); for (int i = 0; i < 3; i++) R.target[i].format = WGPUTextureFormat_RGBA32Float; R.src = FS_OF("struct F { @location(0) a: vec4f, @location(1) b: vec4f, @location(2) c: vec4f }\n@fragment fn fs() -> F { return F(); }\n"); R.fs.targetCount = 3; rp_make();
    CASE("no-targets-no-depth") rp(); R.fs.targetCount = 0; R.src = FS_OF("@fragment fn fs() {}\n"); rp_make();
    CASE("target-not-renderable") rp(); R.target[0].format = WGPUTextureFormat_RGB9E5Ufloat; rp_make();
    CASE("target-depth-format") rp(); R.target[0].format = WGPUTextureFormat_Depth32Float; rp_make();
    CASE("blend-on-integer") rp(); R.target[0].format = WGPUTextureFormat_RGBA8Uint; R.target[0].blend = &R.blend; R.src = FS_OF("@fragment fn fs() -> @location(0) vec4u { return vec4u(); }\n"); rp_make();
    CASE("blend-on-float32") rp(); R.target[0].format = WGPUTextureFormat_RGBA32Float; R.target[0].blend = &R.blend; rp_make();
    CASE("blend-min-with-factor") rp(); R.blend.color.operation = WGPUBlendOperation_Min; R.blend.color.srcFactor = WGPUBlendFactor_SrcAlpha; R.target[0].blend = &R.blend; rp_make();
    CASE("blend-src1-without-feature") rp(); R.blend.color.dstFactor = WGPUBlendFactor_Src1; R.target[0].blend = &R.blend; rp_make();
    CASE("blend-alpha-missing-in-output") rp(); R.blend.color.srcFactor = WGPUBlendFactor_SrcAlpha; R.target[0].blend = &R.blend; R.target[0].format = WGPUTextureFormat_RG8Unorm; R.src = FS_OF("@fragment fn fs() -> @location(0) vec2f { return vec2f(); }\n"); rp_make();
    CASE("write-mask-unknown") rp(); R.target[0].writeMask = 0x30; rp_make();
    CASE("depth-format-is-color") rp(); R.ds.format = WGPUTextureFormat_RGBA8Unorm; R.d.depthStencil = &R.ds; rp_make();
    CASE("depth-write-undefined") rp(); R.ds.depthWriteEnabled = WGPUOptionalBool_Undefined; R.d.depthStencil = &R.ds; rp_make();
    CASE("depth-compare-undefined") rp(); R.ds.depthCompare = WGPUCompareFunction_Undefined; R.d.depthStencil = &R.ds; rp_make();
    CASE("depth-on-stencil-only") rp(); R.ds.format = WGPUTextureFormat_Stencil8; R.d.depthStencil = &R.ds; rp_make();
    CASE("stencil-on-depth-only") rp(); R.ds.stencilFront = R.ds.stencilBack = (WGPUStencilFaceState){.compare = WGPUCompareFunction_Equal, .failOp = WGPUStencilOperation_Zero, .depthFailOp = WGPUStencilOperation_Keep, .passOp = WGPUStencilOperation_Keep}; R.d.depthStencil = &R.ds; rp_make();
    CASE("depth-bias-on-lines") rp(); R.ds.depthBias = 3; R.d.depthStencil = &R.ds; R.d.primitive.topology = WGPUPrimitiveTopology_LineList; rp_make();
    CASE("frag-depth-without-depth") rp(); R.src = FS_OF("struct F { @location(0) a: vec4f, @builtin(frag_depth) d: f32 }\n@fragment fn fs() -> F { return F(); }\n"); rp_make();
    CASE("strip-format-on-list") rp(); R.d.primitive.stripIndexFormat = WGPUIndexFormat_Uint16; rp_make();
    CASE("unclipped-depth-without-feature") rp(); R.d.primitive.unclippedDepth = true; rp_make();
    CASE("polygon-line-without-feature") WGPUPrimitiveStateExtras x = {.chain = {.sType = (WGPUSType)WGPUSType_PrimitiveStateExtras}, .polygonMode = WGPUPolygonMode_Line}; rp(); R.d.primitive.nextInChain = &x.chain; rp_make();
    CASE("samples-zero") rp(); R.d.multisample.count = 0; rp_make();
    CASE("samples-three") rp(); R.d.multisample.count = 3; rp_make();
    CASE("samples-two") rp(); R.d.multisample.count = 2; rp_make();
    CASE("samples-on-integer-target") rp(); R.d.multisample.count = 4; R.target[0].format = WGPUTextureFormat_RGBA32Uint; R.src = FS_OF("@fragment fn fs() -> @location(0) vec4u { return vec4u(); }\n"); rp_make();
    CASE("alpha-to-coverage-one-sample") rp(); R.d.multisample.alphaToCoverageEnabled = true; rp_make();
    CASE("alpha-to-coverage-with-sample-mask") rp(); R.d.multisample.count = 4; R.d.multisample.alphaToCoverageEnabled = true; R.src = FS_OF("struct F { @location(0) a: vec4f, @builtin(sample_mask) m: u32 }\n@fragment fn fs() -> F { return F(); }\n"); rp_make();
    CASE("alpha-to-coverage-no-alpha") rp(); R.d.multisample.count = 4; R.d.multisample.alphaToCoverageEnabled = true; R.target[0].format = WGPUTextureFormat_RG8Unorm; rp_make();
    CASE("layout-mismatch") rp(); R.src = "@group(0) @binding(0) var<uniform> u: vec4f;\n@vertex fn vs(@location(0) a: vec4f) -> @builtin(position) vec4f { return a + u; }\n@fragment fn fs() -> @location(0) vec4f { return vec4f(); }\n"; R.d.layout = pll((WGPUBindGroupLayout[]){bgl1(UNI)}, 1); rp_make();
    CASE("stages-disagree-on-binding") rp(); R.src = "@group(0) @binding(0) var<uniform> u: vec4f;\n@group(0) @binding(0) var t: texture_2d<f32>;\n@vertex fn vs(@location(0) a: vec4f) -> @builtin(position) vec4f { return a + u; }\n@fragment fn fs() -> @location(0) vec4f { return textureLoad(t, vec2u(), 0); }\n"; rp_make();
    CASE("filtering-sampler-with-unfilterable") rp(); R.src = FS_OF("@group(0) @binding(0) var t: texture_2d<f32>;\n@group(0) @binding(1) var s: sampler;\n@fragment fn fs() -> @location(0) vec4f { return textureSample(t, s, vec2f()); }\n"); WGPUBindGroupLayoutEntry e[2] = {{.binding = 0, .visibility = FS, .texture = {.sampleType = WGPUTextureSampleType_UnfilterableFloat, .viewDimension = WGPUTextureViewDimension_2D}}, {.binding = 1, .visibility = FS, .sampler = {.type = WGPUSamplerBindingType_Filtering}}}; R.d.layout = pll((WGPUBindGroupLayout[]){bgl(e, 2)}, 1); rp_make();
END(render);
#undef BASE

/* ---- Copies ---- */
static WGPUTexture tex4(WGPUTextureFormat f, uint32_t samples) { return wgpuDeviceCreateTexture(g.device, &(WGPUTextureDescriptor){.usage = WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst | WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding, .dimension = WGPUTextureDimension_2D, .size = {16, 16, 1}, .format = f, .mipLevelCount = 1, .sampleCount = samples}); }
static void b2b(WGPUBuffer a, uint64_t ao, WGPUBuffer b, uint64_t bo, uint64_t n) { WGPUCommandEncoder e = encoder(); cf_at("copy"); wgpuCommandEncoderCopyBufferToBuffer(e, a, ao, b, bo, n); finish_submit(e); }
static void b2t(WGPUBuffer b, WGPUTexelCopyBufferLayout l, WGPUTexelCopyTextureInfo t, WGPUExtent3D x) { WGPUCommandEncoder e = encoder(); cf_at("copy"); wgpuCommandEncoderCopyBufferToTexture(e, &(WGPUTexelCopyBufferInfo){.buffer = b, .layout = l}, &t, &x); finish_submit(e); }
static void t2b(WGPUTexelCopyTextureInfo t, WGPUBuffer b, WGPUTexelCopyBufferLayout l, WGPUExtent3D x) { WGPUCommandEncoder e = encoder(); cf_at("copy"); wgpuCommandEncoderCopyTextureToBuffer(e, &t, &(WGPUTexelCopyBufferInfo){.buffer = b, .layout = l}, &x); finish_submit(e); }
static void t2t(WGPUTexelCopyTextureInfo a, WGPUTexelCopyTextureInfo b, WGPUExtent3D x) { WGPUCommandEncoder e = encoder(); cf_at("copy"); wgpuCommandEncoderCopyTextureToTexture(e, &a, &b, &x); finish_submit(e); }
#define RGBA WGPUTextureFormat_RGBA8Unorm
#define TI(T, ...) (WGPUTexelCopyTextureInfo){.texture = T, .aspect = WGPUTextureAspect_All, ##__VA_ARGS__}
#define LAY(...) (WGPUTexelCopyBufferLayout){__VA_ARGS__}
#define EXT(...) (WGPUExtent3D){__VA_ARGS__}
#define BASE copies_base
GROUP(copies, "copy")
    CASE("buffer/no-src-usage") b2b(buf(WGPUBufferUsage_CopyDst, 16), 0, cf_buf(16, NULL), 0, 16);
    CASE("buffer/no-dst-usage") b2b(cf_buf(16, NULL), 0, buf(WGPUBufferUsage_CopySrc, 16), 0, 16);
    CASE("buffer/unaligned-size") b2b(cf_buf(16, NULL), 0, cf_buf(16, NULL), 0, 6);
    CASE("buffer/unaligned-offset") b2b(cf_buf(16, NULL), 2, cf_buf(16, NULL), 0, 4);
    CASE("buffer/past-src-end") b2b(cf_buf(16, NULL), 8, cf_buf(64, NULL), 0, 16);
    CASE("buffer/past-dst-end") b2b(cf_buf(64, NULL), 0, cf_buf(16, NULL), 8, 16);
    CASE("buffer/onto-itself") WGPUBuffer b = cf_buf(64, NULL); b2b(b, 0, b, 32, 16);
    CASE("buffer/zero-size") b2b(cf_buf(16, NULL), 0, cf_buf(16, NULL), 0, 0);
    CASE("buffer/overflow") b2b(cf_buf(16, NULL), UINT64_MAX - 3, cf_buf(16, NULL), 0, 8);
    CASE("clear/past-end") WGPUCommandEncoder e = encoder(); cf_at("clear"); wgpuCommandEncoderClearBuffer(e, cf_buf(16, NULL), 8, 16); finish_submit(e);
    CASE("clear/unaligned") WGPUCommandEncoder e = encoder(); cf_at("clear"); wgpuCommandEncoderClearBuffer(e, cf_buf(16, NULL), 0, 6); finish_submit(e);
    CASE("clear/no-usage") WGPUCommandEncoder e = encoder(); cf_at("clear"); wgpuCommandEncoderClearBuffer(e, buf(WGPUBufferUsage_CopySrc, 16), 0, 16); finish_submit(e);
    CASE("clear/zero-size") WGPUCommandEncoder e = encoder(); cf_at("clear"); wgpuCommandEncoderClearBuffer(e, cf_buf(16, NULL), 0, 0); finish_submit(e);
    CASE("clear-texture-without-feature") WGPUCommandEncoder e = encoder(); cf_at("clear"); wgpuCommandEncoderClearTexture(e, tex4(RGBA, 1), &(WGPUImageSubresourceRange){.aspect = WGPUTextureAspect_All, .mipLevelCount = 1, .arrayLayerCount = 1}); finish_submit(e);
    CASE("to-texture/row-not-256") b2t(cf_buf(4096, NULL), LAY(.bytesPerRow = 64, .rowsPerImage = 16), TI(tex4(RGBA, 1)), EXT(16, 4, 1));
    CASE("to-texture/row-too-short") b2t(cf_buf(4096, NULL), LAY(.bytesPerRow = 256, .rowsPerImage = 4), TI(tex4(WGPUTextureFormat_RGBA32Float, 1)), EXT(17, 4, 1));
    CASE("to-texture/row-undefined") b2t(cf_buf(4096, NULL), LAY(.bytesPerRow = WGPU_COPY_STRIDE_UNDEFINED, .rowsPerImage = 16), TI(tex4(RGBA, 1)), EXT(16, 4, 1));
    CASE("to-texture/rows-per-image-short") b2t(cf_buf(4096, NULL), LAY(.bytesPerRow = 256, .rowsPerImage = 3), TI(tex4(RGBA, 1)), EXT(16, 4, 1));
    CASE("to-texture/buffer-too-small") b2t(cf_buf(1024, NULL), LAY(.bytesPerRow = 256, .rowsPerImage = 16), TI(tex4(RGBA, 1)), EXT(16, 8, 1));
    CASE("to-texture/offset-unaligned") b2t(cf_buf(4096, NULL), LAY(.offset = 2, .bytesPerRow = 256, .rowsPerImage = 16), TI(tex4(RGBA, 1)), EXT(16, 4, 1));
    CASE("to-texture/past-edge") b2t(cf_buf(8192, NULL), LAY(.bytesPerRow = 256, .rowsPerImage = 16), TI(tex4(RGBA, 1), .origin = {8, 0, 0}), EXT(16, 4, 1));
    CASE("to-texture/mip-past-end") b2t(cf_buf(8192, NULL), LAY(.bytesPerRow = 256, .rowsPerImage = 16), TI(tex4(RGBA, 1), .mipLevel = 1), EXT(4, 4, 1));
    CASE("to-texture/layer-past-end") b2t(cf_buf(8192, NULL), LAY(.bytesPerRow = 256, .rowsPerImage = 16), TI(tex4(RGBA, 1), .origin = {0, 0, 1}), EXT(4, 4, 1));
    CASE("to-texture/no-buffer-usage") b2t(buf(WGPUBufferUsage_CopyDst, 4096), LAY(.bytesPerRow = 256, .rowsPerImage = 16), TI(tex4(RGBA, 1)), EXT(4, 4, 1));
    CASE("to-texture/no-texture-usage") WGPUTextureDescriptor d = TD(); d.usage = WGPUTextureUsage_CopySrc; b2t(cf_buf(4096, NULL), LAY(.bytesPerRow = 256, .rowsPerImage = 16), TI(wgpuDeviceCreateTexture(g.device, &d)), EXT(4, 4, 1));
    CASE("to-texture/multisampled") WGPUTextureDescriptor d = {.usage = WGPUTextureUsage_CopyDst | WGPUTextureUsage_RenderAttachment, .dimension = WGPUTextureDimension_2D, .size = {16, 16, 1}, .format = RGBA, .mipLevelCount = 1, .sampleCount = 4}; cf_at("create"); WGPUTexture t = wgpuDeviceCreateTexture(g.device, &d); b2t(cf_buf(4096, NULL), LAY(.bytesPerRow = 256, .rowsPerImage = 16), TI(t), EXT(16, 16, 1));
    CASE("to-texture/depth32") b2t(cf_buf(4096, NULL), LAY(.bytesPerRow = 256, .rowsPerImage = 16), TI(tex4(WGPUTextureFormat_Depth32Float, 1)), EXT(16, 16, 1));
    CASE("to-texture/depth-partial") b2t(cf_buf(4096, NULL), LAY(.bytesPerRow = 256, .rowsPerImage = 16), TI(tex4(WGPUTextureFormat_Depth16Unorm, 1)), EXT(8, 16, 1));
    CASE("to-texture/both-aspects") b2t(cf_buf(4096, NULL), LAY(.bytesPerRow = 256, .rowsPerImage = 16), TI(tex4(WGPUTextureFormat_Depth24PlusStencil8, 1)), EXT(16, 16, 1));
    CASE("to-texture/zero-width") b2t(cf_buf(4096, NULL), LAY(.bytesPerRow = 256, .rowsPerImage = 16), TI(tex4(RGBA, 1)), EXT(0, 4, 1));
    CASE("to-buffer/row-not-256") t2b(TI(tex4(RGBA, 1)), cf_buf(4096, NULL), LAY(.bytesPerRow = 64, .rowsPerImage = 16), EXT(16, 4, 1));
    CASE("to-buffer/buffer-too-small") t2b(TI(tex4(RGBA, 1)), cf_buf(512, NULL), LAY(.bytesPerRow = 256, .rowsPerImage = 16), EXT(16, 4, 1));
    CASE("to-buffer/no-texture-usage") WGPUTextureDescriptor d = TD(); d.usage = WGPUTextureUsage_CopyDst; t2b(TI(wgpuDeviceCreateTexture(g.device, &d)), cf_buf(4096, NULL), LAY(.bytesPerRow = 256, .rowsPerImage = 16), EXT(4, 4, 1));
    CASE("to-buffer/depth24plus") t2b(TI(tex4(WGPUTextureFormat_Depth24Plus, 1)), cf_buf(4096, NULL), LAY(.bytesPerRow = 256, .rowsPerImage = 16), EXT(16, 16, 1));
    CASE("textures/format-mismatch") t2t(TI(tex4(RGBA, 1)), TI(tex4(WGPUTextureFormat_R32Uint, 1)), EXT(16, 16, 1));
    CASE("textures/srgb-pair") t2t(TI(tex4(RGBA, 1)), TI(tex4(WGPUTextureFormat_RGBA8UnormSrgb, 1)), EXT(16, 16, 1));
    CASE("textures/past-edge") t2t(TI(tex4(RGBA, 1), .origin = {8, 0, 0}), TI(tex4(RGBA, 1)), EXT(16, 16, 1));
    CASE("textures/same-subresource") WGPUTexture t = tex4(RGBA, 1); t2t(TI(t), TI(t, .origin = {8, 8, 0}), EXT(4, 4, 1));
    CASE("textures/sample-count-mismatch") t2t(TI(tex4(RGBA, 4)), TI(tex4(RGBA, 1)), EXT(16, 16, 1));
    CASE("textures/depth-partial") t2t(TI(tex4(WGPUTextureFormat_Depth32Float, 1)), TI(tex4(WGPUTextureFormat_Depth32Float, 1)), EXT(8, 8, 1));
    CASE("write-texture/too-little-data") uint8_t v[64]; cf_at("write"); wgpuQueueWriteTexture(g.queue, &TI(tex4(RGBA, 1)), v, 64, &LAY(.bytesPerRow = 64, .rowsPerImage = 16), &EXT(16, 4, 1));
    CASE("write-texture/past-edge") uint8_t v[256] = {0}; cf_at("write"); wgpuQueueWriteTexture(g.queue, &TI(tex4(RGBA, 1), .origin = {14, 0, 0}), v, 256, &LAY(.bytesPerRow = 64, .rowsPerImage = 16), &EXT(4, 4, 1));
    CASE("write-texture/row-too-short") uint8_t v[256] = {0}; cf_at("write"); wgpuQueueWriteTexture(g.queue, &TI(tex4(RGBA, 1)), v, 256, &LAY(.bytesPerRow = 32, .rowsPerImage = 16), &EXT(16, 4, 1));
    CASE("write-texture/no-usage") uint8_t v[256] = {0}; WGPUTextureDescriptor d = TD(); d.usage = WGPUTextureUsage_CopySrc; WGPUTexture t = wgpuDeviceCreateTexture(g.device, &d); cf_at("write"); wgpuQueueWriteTexture(g.queue, &TI(t), v, 256, &LAY(.bytesPerRow = 64, .rowsPerImage = 16), &EXT(4, 4, 1));
    CASE("write-texture/half-block") uint8_t v[256] = {0}; cf_at("write"); wgpuQueueWriteTexture(g.queue, &TI(tex4(WGPUTextureFormat_Depth32Float, 1)), v, 256, &LAY(.bytesPerRow = 64, .rowsPerImage = 16), &EXT(16, 4, 1));
END(copies);
#undef BASE

/* ---- Compute passes ---- */
static WGPUComputePipeline with_uniform(void) { return comp("@group(0) @binding(0) var<uniform> u: vec4f;\n@group(0) @binding(1) var<storage, read_write> o: vec4f;\n" MAIN "{ o = u; }", "main", NULL); }
static WGPUComputePassEncoder cpass(WGPUCommandEncoder e) { return wgpuCommandEncoderBeginComputePass(e, NULL); }
static void cend(WGPUCommandEncoder e, WGPUComputePassEncoder p) { cf_at("end"); wgpuComputePassEncoderEnd(p); wgpuComputePassEncoderRelease(p); finish_submit(e); }
#define BASE cpasses_base
GROUP(cpasses, "compute-pass")
    CASE("dispatch-without-pipeline") WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); cf_at("dispatch"); wgpuComputePassEncoderDispatchWorkgroups(p, 1, 1, 1); cend(e, p);
    CASE("missing-bind-group") WGPUComputePipeline c = with_uniform(); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); wgpuComputePassEncoderSetPipeline(p, c); cf_at("dispatch"); wgpuComputePassEncoderDispatchWorkgroups(p, 1, 1, 1); cend(e, p);
    CASE("missing-bind-group-no-dispatch") WGPUComputePipeline c = with_uniform(); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); wgpuComputePassEncoderSetPipeline(p, c); cend(e, p);
    CASE("incompatible-bind-group") WGPUComputePipeline c = with_uniform(); WGPUBindGroup b = cf_group(bgl1(UNI), &(WGPUBindGroupEntry)CF_BIND_BUF(0, cf_buf(256, NULL)), 1); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); wgpuComputePassEncoderSetPipeline(p, c); cf_at("set-group"); wgpuComputePassEncoderSetBindGroup(p, 0, b, 0, NULL); cf_at("dispatch"); wgpuComputePassEncoderDispatchWorkgroups(p, 1, 1, 1); cend(e, p);
    CASE("group-of-other-pipeline") WGPUComputePipeline c = with_uniform(), c2 = with_uniform(); WGPUBuffer u = cf_buf(256, NULL); WGPUBindGroup b = cf_group(wgpuComputePipelineGetBindGroupLayout(c2, 0), (WGPUBindGroupEntry[]){CF_BIND_BUF(0, u), CF_BIND_BUF(1, cf_buf(256, NULL))}, 2); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); wgpuComputePassEncoderSetPipeline(p, c); wgpuComputePassEncoderSetBindGroup(p, 0, b, 0, NULL); cf_at("dispatch"); wgpuComputePassEncoderDispatchWorkgroups(p, 1, 1, 1); cend(e, p);
    CASE("binding-smaller-than-shader") WGPUComputePipeline c = comp("@group(0) @binding(0) var<storage, read_write> u: mat4x4f;\n" MAIN "{ u[0].x = 1.0; }", "main", pll((WGPUBindGroupLayout[]){bgl1(STO)}, 1)); WGPUBindGroup b = cf_group(bgl1(STO), &(WGPUBindGroupEntry)CF_BIND_BUF(0, cf_buf(16, NULL)), 1); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); wgpuComputePassEncoderSetPipeline(p, c); wgpuComputePassEncoderSetBindGroup(p, 0, b, 0, NULL); cf_at("dispatch"); wgpuComputePassEncoderDispatchWorkgroups(p, 1, 1, 1); cend(e, p);
    CASE("group-index-over-limit") WGPUBindGroup b = cf_group(bgl(NULL, 0), NULL, 0); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); cf_at("set-group"); wgpuComputePassEncoderSetBindGroup(p, 4, b, 0, NULL); cend(e, p);
    CASE("dynamic-offset-missing") WGPUBindGroupLayoutEntry l = UNI; l.buffer.hasDynamicOffset = true; WGPUBindGroup b = cf_group(bgl1(l), &(WGPUBindGroupEntry){.binding = 0, .buffer = cf_buf(1024, NULL), .size = 16}, 1); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); cf_at("set-group"); wgpuComputePassEncoderSetBindGroup(p, 0, b, 0, NULL); cend(e, p);
    CASE("dynamic-offset-unaligned") WGPUBindGroupLayoutEntry l = UNI; l.buffer.hasDynamicOffset = true; WGPUBindGroup b = cf_group(bgl1(l), &(WGPUBindGroupEntry){.binding = 0, .buffer = cf_buf(1024, NULL), .size = 16}, 1); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); cf_at("set-group"); wgpuComputePassEncoderSetBindGroup(p, 0, b, 1, (uint32_t[]){100}); cend(e, p);
    CASE("dynamic-offset-past-end") WGPUBindGroupLayoutEntry l = UNI; l.buffer.hasDynamicOffset = true; WGPUBindGroup b = cf_group(bgl1(l), &(WGPUBindGroupEntry){.binding = 0, .buffer = cf_buf(1024, NULL), .size = 16}, 1); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); cf_at("set-group"); wgpuComputePassEncoderSetBindGroup(p, 0, b, 1, (uint32_t[]){1024}); cend(e, p);
    CASE("dynamic-offset-not-wanted") WGPUBindGroup b = cf_group(bgl1(UNI), &(WGPUBindGroupEntry)CF_BIND_BUF(0, cf_buf(256, NULL)), 1); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); cf_at("set-group"); wgpuComputePassEncoderSetBindGroup(p, 0, b, 1, (uint32_t[]){0}); cend(e, p);
    CASE("too-many-workgroups") WGPUComputePipeline c = comp(MAIN "{}", "main", NULL); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); wgpuComputePassEncoderSetPipeline(p, c); cf_at("dispatch"); wgpuComputePassEncoderDispatchWorkgroups(p, 65536, 1, 1); cend(e, p);
    CASE("indirect-no-usage") WGPUComputePipeline c = comp(MAIN "{}", "main", NULL); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); wgpuComputePassEncoderSetPipeline(p, c); cf_at("dispatch"); wgpuComputePassEncoderDispatchWorkgroupsIndirect(p, buf(WGPUBufferUsage_Storage, 16), 0); cend(e, p);
    CASE("indirect-past-end") WGPUComputePipeline c = comp(MAIN "{}", "main", NULL); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); wgpuComputePassEncoderSetPipeline(p, c); cf_at("dispatch"); wgpuComputePassEncoderDispatchWorkgroupsIndirect(p, cf_buf(16, NULL), 8); cend(e, p);
    CASE("indirect-unaligned") WGPUComputePipeline c = comp(MAIN "{}", "main", NULL); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); wgpuComputePassEncoderSetPipeline(p, c); cf_at("dispatch"); wgpuComputePassEncoderDispatchWorkgroupsIndirect(p, cf_buf(32, NULL), 2); cend(e, p);
    CASE("same-buffer-uniform-and-writable") WGPUComputePipeline c = with_uniform(); WGPUBuffer u = cf_buf(256, NULL); WGPUBindGroup b = cf_group(wgpuComputePipelineGetBindGroupLayout(c, 0), (WGPUBindGroupEntry[]){CF_BIND_BUF(0, u), CF_BIND_BUF(1, u)}, 2); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); wgpuComputePassEncoderSetPipeline(p, c); wgpuComputePassEncoderSetBindGroup(p, 0, b, 0, NULL); cf_at("dispatch"); wgpuComputePassEncoderDispatchWorkgroups(p, 1, 1, 1); cend(e, p);
    CASE("invalid-pipeline") WGPUComputePipeline c = comp(MAIN "{}", "other", NULL); cf_errors(); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); cf_at("set-pipeline"); wgpuComputePassEncoderSetPipeline(p, c); cend(e, p);
    CASE("end-twice") WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); wgpuComputePassEncoderEnd(p); cend(e, p);
    CASE("use-after-end") WGPUComputePipeline c = comp(MAIN "{}", "main", NULL); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); wgpuComputePassEncoderEnd(p); cf_at("set-pipeline"); wgpuComputePassEncoderSetPipeline(p, c); finish_submit(e);
    CASE("two-open-passes") WGPUCommandEncoder e = encoder(); cpass(e); cf_at("begin"); cpass(e); finish_submit(e);
    CASE("copy-while-pass-open") WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); cf_at("copy"); wgpuCommandEncoderClearBuffer(e, cf_buf(16, NULL), 0, 16); cend(e, p);
    CASE("finish-while-pass-open") WGPUCommandEncoder e = encoder(); cpass(e); finish_submit(e);
    CASE("finish-twice") WGPUCommandEncoder e = encoder(); wgpuCommandEncoderFinish(e, NULL); finish_submit(e);
    CASE("use-after-finish") WGPUCommandEncoder e = encoder(); wgpuCommandEncoderFinish(e, NULL); cf_at("copy"); wgpuCommandEncoderClearBuffer(e, cf_buf(16, NULL), 0, 16);
    CASE("submit-twice") WGPUCommandBuffer cb = wgpuCommandEncoderFinish(encoder(), NULL); wgpuQueueSubmit(g.queue, 1, &cb); cf_at("submit"); wgpuQueueSubmit(g.queue, 1, &cb);
    CASE("submit-invalid") WGPUCommandEncoder e = encoder(); wgpuCommandEncoderClearBuffer(e, cf_buf(16, NULL), 0, 32); WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL); cf_errors(); cf_at("submit"); wgpuQueueSubmit(g.queue, 1, &cb);
    CASE("pop-without-push") WGPUCommandEncoder e = encoder(); cf_at("pop"); wgpuCommandEncoderPopDebugGroup(e); finish_submit(e);
    CASE("push-without-pop") WGPUCommandEncoder e = encoder(); wgpuCommandEncoderPushDebugGroup(e, bt_sv("a")); finish_submit(e);
    CASE("pass-pop-without-push") WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); cf_at("pop"); wgpuComputePassEncoderPopDebugGroup(p); cend(e, p);
    CASE("pass-push-without-pop") WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); wgpuComputePassEncoderPushDebugGroup(p, bt_sv("a")); cend(e, p);
    CASE("immediates-without-feature") WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); wgpuComputePassEncoderSetPipeline(p, comp(MAIN "{}", "main", NULL)); cf_at("immediates"); wgpuComputePassEncoderSetImmediates(p, 0, &n, 4); cend(e, p);
END(cpasses);
#undef BASE

/* ---- Render passes: valid attachments that each case spoils ---- */
static struct { WGPURenderPassColorAttachment c[9]; WGPURenderPassDepthStencilAttachment ds; WGPURenderPassDescriptor d; WGPUCommandEncoder e; } P;
static WGPUTextureView att(uint32_t w, uint32_t h, WGPUTextureFormat f, uint32_t samples) { return wgpuTextureCreateView(wgpuDeviceCreateTexture(g.device, &(WGPUTextureDescriptor){.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding, .dimension = WGPUTextureDimension_2D, .size = {w, h, 1}, .format = f, .mipLevelCount = 1, .sampleCount = samples}), NULL); }
static void rps(void) {
    memset(&P, 0, sizeof P);
    P.c[0] = (WGPURenderPassColorAttachment){.view = att(16, 16, RGBA, 1), .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store};
    P.d = (WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = P.c};
    P.e = encoder();
}
static void with_depth(WGPUTextureFormat f) { P.ds = (WGPURenderPassDepthStencilAttachment){.view = att(16, 16, f, 1), .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Store, .depthClearValue = 1}; P.d.depthStencilAttachment = &P.ds; }
static WGPURenderPassEncoder rbegin(void) { cf_at("begin"); return wgpuCommandEncoderBeginRenderPass(P.e, &P.d); }
static void rend(WGPURenderPassEncoder p) { cf_at("end"); wgpuRenderPassEncoderEnd(p); wgpuRenderPassEncoderRelease(p); finish_submit(P.e); }
static void rpass(void) { rend(rbegin()); }
#define BASE attachments_base
GROUP(attachments, "attachment")
    CASE("valid") rps(); rpass();
    CASE("none") rps(); P.d.colorAttachmentCount = 0; rpass();
    CASE("null-view") rps(); P.c[0].view = NULL; rpass();
    CASE("size-mismatch") rps(); P.c[1] = P.c[0]; P.c[1].view = att(8, 16, RGBA, 1); P.d.colorAttachmentCount = 2; rpass();
    CASE("sample-mismatch") rps(); P.c[1] = P.c[0]; P.c[1].view = att(16, 16, RGBA, 4); P.d.colorAttachmentCount = 2; rpass();
    CASE("depth-size-mismatch") rps(); with_depth(WGPUTextureFormat_Depth32Float); P.ds.view = att(8, 8, WGPUTextureFormat_Depth32Float, 1); rpass();
    CASE("too-many") rps(); for (int i = 1; i < 9; i++) { P.c[i] = P.c[0]; P.c[i].view = att(16, 16, RGBA, 1); } P.d.colorAttachmentCount = 9; rpass();
    CASE("same-twice") rps(); P.c[1] = P.c[0]; P.d.colorAttachmentCount = 2; rpass();
    CASE("depth-format-as-color") rps(); P.c[0].view = att(16, 16, WGPUTextureFormat_Depth32Float, 1); rpass();
    CASE("color-format-as-depth") rps(); with_depth(WGPUTextureFormat_Depth32Float); P.ds.view = att(16, 16, RGBA, 1); rpass();
    CASE("no-render-usage") rps(); P.c[0].view = wgpuTextureCreateView(cf_tex(16, 16, 1, 1, RGBA, WGPUTextureUsage_TextureBinding), NULL); rpass();
    CASE("two-mips") rps(); P.c[0].view = wgpuTextureCreateView(cf_tex(16, 16, 1, 2, RGBA, WGPUTextureUsage_RenderAttachment), NULL); rpass();
    CASE("two-layers") rps(); P.c[0].view = wgpuTextureCreateView(cf_tex(16, 16, 2, 1, RGBA, WGPUTextureUsage_RenderAttachment), NULL); rpass();
    CASE("resolve-from-one-sample") rps(); P.c[0].resolveTarget = att(16, 16, RGBA, 1); rpass();
    CASE("resolve-to-multisampled") rps(); P.c[0].view = att(16, 16, RGBA, 4); P.c[0].resolveTarget = att(16, 16, RGBA, 4); rpass();
    CASE("resolve-size-mismatch") rps(); P.c[0].view = att(16, 16, RGBA, 4); P.c[0].resolveTarget = att(8, 8, RGBA, 1); rpass();
    CASE("resolve-format-mismatch") rps(); P.c[0].view = att(16, 16, RGBA, 4); P.c[0].resolveTarget = att(16, 16, WGPUTextureFormat_BGRA8Unorm, 1); rpass();
    CASE("load-op-undefined") rps(); P.c[0].loadOp = WGPULoadOp_Undefined; rpass();
    CASE("store-op-undefined") rps(); P.c[0].storeOp = WGPUStoreOp_Undefined; rpass();
    CASE("depth-clear-out-of-range") rps(); with_depth(WGPUTextureFormat_Depth32Float); P.ds.depthClearValue = 1.5f; rpass();
    CASE("depth-clear-nan") rps(); with_depth(WGPUTextureFormat_Depth32Float); P.ds.depthClearValue = NAN; rpass();
    CASE("depth-ops-missing") rps(); with_depth(WGPUTextureFormat_Depth32Float); P.ds.depthLoadOp = WGPULoadOp_Undefined; P.ds.depthStoreOp = WGPUStoreOp_Undefined; rpass();
    CASE("depth-read-only-with-ops") rps(); with_depth(WGPUTextureFormat_Depth32Float); P.ds.depthReadOnly = true; rpass();
    CASE("stencil-ops-without-stencil") rps(); with_depth(WGPUTextureFormat_Depth32Float); P.ds.stencilLoadOp = WGPULoadOp_Clear; P.ds.stencilStoreOp = WGPUStoreOp_Store; rpass();
    CASE("stencil-ops-missing") rps(); with_depth(WGPUTextureFormat_Depth24PlusStencil8); rpass();
    CASE("depth-slice-on-2d") rps(); P.c[0].depthSlice = 0; rpass();
    CASE("depth-slice-missing-on-3d") rps(); WGPUTexture t = wgpuDeviceCreateTexture(g.device, &(WGPUTextureDescriptor){.usage = WGPUTextureUsage_RenderAttachment, .dimension = WGPUTextureDimension_3D, .size = {16, 16, 4}, .format = RGBA, .mipLevelCount = 1, .sampleCount = 1}); P.c[0].view = wgpuTextureCreateView(t, NULL); rpass();
    CASE("depth-slice-past-end") rps(); WGPUTexture t = wgpuDeviceCreateTexture(g.device, &(WGPUTextureDescriptor){.usage = WGPUTextureUsage_RenderAttachment, .dimension = WGPUTextureDimension_3D, .size = {16, 16, 4}, .format = RGBA, .mipLevelCount = 1, .sampleCount = 1}); P.c[0].view = wgpuTextureCreateView(t, NULL); P.c[0].depthSlice = 4; rpass();
    CASE("clear-value-nan") rps(); P.c[0].clearValue.r = NAN; rpass();
    CASE("timestamps-without-feature") WGPUQuerySet q = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 2}); WGPUPassTimestampWrites w = {.querySet = q, .beginningOfPassWriteIndex = 0, .endOfPassWriteIndex = 1}; rps(); P.d.timestampWrites = &w; rpass();
END(attachments);
#undef BASE

/* A pass with the pipeline from rp() set, and vertex buffer 0 of `bytes` bytes when not 0. */
static WGPURenderPassEncoder ready(uint64_t bytes) {
    WGPURenderPipeline r = rp_make();
    WGPURenderPassEncoder p = rbegin();
    cf_at("set-pipeline");
    wgpuRenderPassEncoderSetPipeline(p, r);
    if (bytes) wgpuRenderPassEncoderSetVertexBuffer(p, 0, cf_buf(bytes, NULL), 0, WGPU_WHOLE_SIZE);
    return p;
}
#define BASE rpasses_base
GROUP(rpasses, "render-pass")
    CASE("draw-without-pipeline") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("draw"); wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0); rend(p);
    CASE("missing-vertex-buffer") rp(); rps(); WGPURenderPassEncoder p = ready(0); cf_at("draw"); wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0); rend(p);
    CASE("missing-vertex-buffer-draw-nothing") rp(); rps(); WGPURenderPassEncoder p = ready(0); cf_at("draw"); wgpuRenderPassEncoderDraw(p, 0, 0, 0, 0); rend(p);
    CASE("vertex-past-end") rp(); rps(); WGPURenderPassEncoder p = ready(48); cf_at("draw"); wgpuRenderPassEncoderDraw(p, 4, 1, 0, 0); rend(p);
    CASE("first-vertex-past-end") rp(); rps(); WGPURenderPassEncoder p = ready(48); cf_at("draw"); wgpuRenderPassEncoderDraw(p, 3, 1, 1, 0); rend(p);
    CASE("instance-past-end") rp(); R.vb[0].stepMode = WGPUVertexStepMode_Instance; rps(); WGPURenderPassEncoder p = ready(48); cf_at("draw"); wgpuRenderPassEncoderDraw(p, 3, 3, 0, 1); rend(p);
    CASE("indexed-without-index-buffer") rp(); rps(); WGPURenderPassEncoder p = ready(48); cf_at("draw"); wgpuRenderPassEncoderDrawIndexed(p, 3, 1, 0, 0, 0); rend(p);
    CASE("index-past-end") rp(); rps(); WGPURenderPassEncoder p = ready(48); wgpuRenderPassEncoderSetIndexBuffer(p, cf_buf(8, NULL), WGPUIndexFormat_Uint16, 0, WGPU_WHOLE_SIZE); cf_at("draw"); wgpuRenderPassEncoderDrawIndexed(p, 6, 1, 0, 0, 0); rend(p);
    CASE("index-value-past-end") rp(); rps(); WGPURenderPassEncoder p = ready(48); wgpuRenderPassEncoderSetIndexBuffer(p, cf_buf(12, (uint32_t[]){0, 1, 900}), WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE); cf_at("draw"); wgpuRenderPassEncoderDrawIndexed(p, 3, 1, 0, 0, 0); rend(p);
    CASE("index-buffer-no-usage") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("set-index"); wgpuRenderPassEncoderSetIndexBuffer(p, buf(WGPUBufferUsage_Vertex, 16), WGPUIndexFormat_Uint16, 0, WGPU_WHOLE_SIZE); rend(p);
    CASE("index-buffer-unaligned") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("set-index"); wgpuRenderPassEncoderSetIndexBuffer(p, cf_buf(16, NULL), WGPUIndexFormat_Uint32, 2, 8); rend(p);
    CASE("index-buffer-past-end") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("set-index"); wgpuRenderPassEncoderSetIndexBuffer(p, cf_buf(16, NULL), WGPUIndexFormat_Uint32, 8, 16); rend(p);
    CASE("index-format-undefined") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("set-index"); wgpuRenderPassEncoderSetIndexBuffer(p, cf_buf(16, NULL), WGPUIndexFormat_Undefined, 0, 16); rend(p);
    CASE("strip-index-format-mismatch") rp(); R.d.primitive.topology = WGPUPrimitiveTopology_TriangleStrip; R.d.primitive.stripIndexFormat = WGPUIndexFormat_Uint16; rps(); WGPURenderPassEncoder p = ready(48); wgpuRenderPassEncoderSetIndexBuffer(p, cf_buf(16, NULL), WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE); cf_at("draw"); wgpuRenderPassEncoderDrawIndexed(p, 3, 1, 0, 0, 0); rend(p);
    CASE("strip-index-format-undefined") rp(); R.d.primitive.topology = WGPUPrimitiveTopology_TriangleStrip; rps(); WGPURenderPassEncoder p = ready(48); wgpuRenderPassEncoderSetIndexBuffer(p, cf_buf(16, NULL), WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE); cf_at("draw"); wgpuRenderPassEncoderDrawIndexed(p, 3, 1, 0, 0, 0); rend(p);
    CASE("vertex-buffer-no-usage") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("set-vertex"); wgpuRenderPassEncoderSetVertexBuffer(p, 0, buf(WGPUBufferUsage_Index, 16), 0, WGPU_WHOLE_SIZE); rend(p);
    CASE("vertex-buffer-slot-over-limit") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("set-vertex"); wgpuRenderPassEncoderSetVertexBuffer(p, 8, cf_buf(16, NULL), 0, WGPU_WHOLE_SIZE); rend(p);
    CASE("vertex-buffer-unaligned") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("set-vertex"); wgpuRenderPassEncoderSetVertexBuffer(p, 0, cf_buf(16, NULL), 2, WGPU_WHOLE_SIZE); rend(p);
    CASE("vertex-buffer-past-end") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("set-vertex"); wgpuRenderPassEncoderSetVertexBuffer(p, 0, cf_buf(16, NULL), 8, 16); rend(p);
    CASE("vertex-buffer-offset-past-end") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("set-vertex"); wgpuRenderPassEncoderSetVertexBuffer(p, 0, cf_buf(16, NULL), 32, WGPU_WHOLE_SIZE); rend(p);
    CASE("pipeline-format-mismatch") rp(); R.target[0].format = WGPUTextureFormat_BGRA8Unorm; rps(); rend(ready(48));
    CASE("pipeline-samples-mismatch") rp(); R.d.multisample.count = 4; rps(); rend(ready(48));
    CASE("pipeline-depth-mismatch") rp(); R.d.depthStencil = &R.ds; rps(); rend(ready(48));
    CASE("pipeline-without-depth-in-depth-pass") rp(); rps(); with_depth(WGPUTextureFormat_Depth32Float); rend(ready(48));
    CASE("pipeline-target-count-mismatch") rp(); R.fs.targetCount = 2; R.target[1].writeMask = 0; rps(); rend(ready(48));
    CASE("pipeline-writes-read-only-depth") rp(); R.d.depthStencil = &R.ds; rps(); with_depth(WGPUTextureFormat_Depth32Float); P.ds.depthReadOnly = true; P.ds.depthLoadOp = WGPULoadOp_Undefined; P.ds.depthStoreOp = WGPUStoreOp_Undefined; rend(ready(48));
    CASE("viewport-outside") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("viewport"); wgpuRenderPassEncoderSetViewport(p, 0, 0, 5000, 5000, 0, 1); rend(p);
    CASE("viewport-far-outside") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("viewport"); wgpuRenderPassEncoderSetViewport(p, -20000, 0, 16, 16, 0, 1); rend(p);
    CASE("viewport-negative-size") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("viewport"); wgpuRenderPassEncoderSetViewport(p, 0, 0, -1, 16, 0, 1); rend(p);
    CASE("viewport-zero-size") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("viewport"); wgpuRenderPassEncoderSetViewport(p, 0, 0, 0, 0, 0, 1); rend(p);
    CASE("viewport-depth-reversed") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("viewport"); wgpuRenderPassEncoderSetViewport(p, 0, 0, 16, 16, 1, 0); rend(p);
    CASE("viewport-depth-range") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("viewport"); wgpuRenderPassEncoderSetViewport(p, 0, 0, 16, 16, 0, 2); rend(p);
    CASE("viewport-nan") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("viewport"); wgpuRenderPassEncoderSetViewport(p, NAN, 0, 16, 16, 0, 1); rend(p);
    CASE("scissor-outside") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("scissor"); wgpuRenderPassEncoderSetScissorRect(p, 8, 0, 16, 16); rend(p);
    CASE("scissor-empty") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("scissor"); wgpuRenderPassEncoderSetScissorRect(p, 0, 0, 0, 0); rend(p);
    CASE("scissor-overflow") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("scissor"); wgpuRenderPassEncoderSetScissorRect(p, 0xfffffff0u, 0, 0x20, 1); rend(p);
    CASE("blend-constant-missing") rp(); R.blend.color.srcFactor = WGPUBlendFactor_Constant; R.target[0].blend = &R.blend; rps(); WGPURenderPassEncoder p = ready(48); cf_at("draw"); wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0); rend(p);
    CASE("missing-bind-group") rp(); R.src = "@group(0) @binding(0) var<uniform> u: vec4f;\n@vertex fn vs(@location(0) a: vec4f) -> @builtin(position) vec4f { return a + u; }\n@fragment fn fs() -> @location(0) vec4f { return vec4f(); }\n"; rps(); WGPURenderPassEncoder p = ready(48); cf_at("draw"); wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0); rend(p);
    CASE("texture-is-attachment") rp(); R.src = FS_OF("@group(0) @binding(0) var t: texture_2d<f32>;\n@fragment fn fs() -> @location(0) vec4f { return textureLoad(t, vec2u(), 0); }\n"); rps(); WGPURenderPipeline r = rp_make(); WGPUBindGroup b = cf_group(wgpuRenderPipelineGetBindGroupLayout(r, 0), &(WGPUBindGroupEntry)CF_BIND_VIEW(0, P.c[0].view), 1); WGPURenderPassEncoder p = rbegin(); wgpuRenderPassEncoderSetPipeline(p, r); cf_at("set-group"); wgpuRenderPassEncoderSetBindGroup(p, 0, b, 0, NULL); wgpuRenderPassEncoderSetVertexBuffer(p, 0, cf_buf(48, NULL), 0, 48); cf_at("draw"); wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0); rend(p);
    CASE("indirect-no-usage") rp(); rps(); WGPURenderPassEncoder p = ready(48); cf_at("draw"); wgpuRenderPassEncoderDrawIndirect(p, buf(WGPUBufferUsage_Vertex, 32), 0); rend(p);
    CASE("indirect-past-end") rp(); rps(); WGPURenderPassEncoder p = ready(48); cf_at("draw"); wgpuRenderPassEncoderDrawIndirect(p, cf_buf(32, NULL), 20); rend(p);
    CASE("indirect-unaligned") rp(); rps(); WGPURenderPassEncoder p = ready(48); cf_at("draw"); wgpuRenderPassEncoderDrawIndirect(p, cf_buf(32, NULL), 2); rend(p);
    CASE("multi-draw-past-end") rp(); rps(); WGPURenderPassEncoder p = ready(48); cf_at("draw"); wgpuRenderPassEncoderMultiDrawIndirect(p, cf_buf(32, NULL), 0, 3); rend(p);
    CASE("multi-draw-count-without-feature") rp(); rps(); WGPURenderPassEncoder p = ready(48); cf_at("draw"); wgpuRenderPassEncoderMultiDrawIndirectCount(p, cf_buf(32, NULL), 0, cf_buf(4, NULL), 0, 1); rend(p);
    CASE("occlusion-without-set") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("query"); wgpuRenderPassEncoderBeginOcclusionQuery(p, 0); wgpuRenderPassEncoderEndOcclusionQuery(p); rend(p);
    CASE("occlusion-index-past-end") rps(); P.d.occlusionQuerySet = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 2}); WGPURenderPassEncoder p = rbegin(); cf_at("query"); wgpuRenderPassEncoderBeginOcclusionQuery(p, 2); wgpuRenderPassEncoderEndOcclusionQuery(p); rend(p);
    CASE("occlusion-nested") rps(); P.d.occlusionQuerySet = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 2}); WGPURenderPassEncoder p = rbegin(); cf_at("query"); wgpuRenderPassEncoderBeginOcclusionQuery(p, 0); wgpuRenderPassEncoderBeginOcclusionQuery(p, 1); rend(p);
    CASE("occlusion-not-ended") rps(); P.d.occlusionQuerySet = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 2}); WGPURenderPassEncoder p = rbegin(); wgpuRenderPassEncoderBeginOcclusionQuery(p, 0); rend(p);
    CASE("occlusion-end-without-begin") rps(); P.d.occlusionQuerySet = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 2}); WGPURenderPassEncoder p = rbegin(); cf_at("query"); wgpuRenderPassEncoderEndOcclusionQuery(p); rend(p);
    CASE("occlusion-same-index-twice") rps(); P.d.occlusionQuerySet = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 2}); WGPURenderPassEncoder p = rbegin(); cf_at("query"); for (int i = 0; i < 2; i++) { wgpuRenderPassEncoderBeginOcclusionQuery(p, 0); wgpuRenderPassEncoderEndOcclusionQuery(p); } rend(p);
    CASE("pop-without-push") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("pop"); wgpuRenderPassEncoderPopDebugGroup(p); rend(p);
    CASE("end-twice") rps(); WGPURenderPassEncoder p = rbegin(); wgpuRenderPassEncoderEnd(p); rend(p);
    CASE("draw-after-end") rp(); rps(); WGPURenderPassEncoder p = ready(48); wgpuRenderPassEncoderEnd(p); cf_at("draw"); wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0);
END(rpasses);
#undef BASE

static WGPURenderBundleEncoder bundle(WGPUTextureFormat f, WGPUTextureFormat ds, uint32_t samples) { cf_at("create"); return wgpuDeviceCreateRenderBundleEncoder(g.device, &(WGPURenderBundleEncoderDescriptor){.colorFormatCount = 1, .colorFormats = &f, .depthStencilFormat = ds, .sampleCount = samples}); }
static WGPURenderBundle bfinish(WGPURenderBundleEncoder b) { cf_at("bundle-finish"); return wgpuRenderBundleEncoderFinish(b, NULL); }
static void execute(WGPURenderBundle b) { WGPURenderPassEncoder p = rbegin(); cf_at("execute"); wgpuRenderPassEncoderExecuteBundles(p, 1, &b); rend(p); }
#define BASE bundles_base
GROUP(bundles, "bundle")
    CASE("empty") rps(); execute(bfinish(bundle(RGBA, 0, 1)));
    CASE("format-mismatch") rps(); execute(bfinish(bundle(WGPUTextureFormat_BGRA8Unorm, 0, 1)));
    CASE("samples-mismatch") rps(); execute(bfinish(bundle(RGBA, 0, 4)));
    CASE("depth-mismatch") rps(); execute(bfinish(bundle(RGBA, WGPUTextureFormat_Depth32Float, 1)));
    CASE("not-renderable-format") bfinish(bundle(WGPUTextureFormat_RGB9E5Ufloat, 0, 1));
    CASE("bad-sample-count") bfinish(bundle(RGBA, 0, 3));
    CASE("no-attachments") cf_at("create"); bfinish(wgpuDeviceCreateRenderBundleEncoder(g.device, &(WGPURenderBundleEncoderDescriptor){.sampleCount = 1}));
    CASE("draw-without-pipeline") WGPURenderBundleEncoder b = bundle(RGBA, 0, 1); cf_at("draw"); wgpuRenderBundleEncoderDraw(b, 3, 1, 0, 0); bfinish(b);
    CASE("missing-vertex-buffer") rp(); WGPURenderPipeline r = rp_make(); WGPURenderBundleEncoder b = bundle(RGBA, 0, 1); wgpuRenderBundleEncoderSetPipeline(b, r); cf_at("draw"); wgpuRenderBundleEncoderDraw(b, 3, 1, 0, 0); bfinish(b);
    CASE("pipeline-mismatch") rp(); R.target[0].format = WGPUTextureFormat_BGRA8Unorm; WGPURenderPipeline r = rp_make(); WGPURenderBundleEncoder b = bundle(RGBA, 0, 1); cf_at("set-pipeline"); wgpuRenderBundleEncoderSetPipeline(b, r); bfinish(b);
    CASE("vertex-past-end") rp(); WGPURenderPipeline r = rp_make(); WGPURenderBundleEncoder b = bundle(RGBA, 0, 1); wgpuRenderBundleEncoderSetPipeline(b, r); wgpuRenderBundleEncoderSetVertexBuffer(b, 0, cf_buf(16, NULL), 0, 16); cf_at("draw"); wgpuRenderBundleEncoderDraw(b, 3, 1, 0, 0); bfinish(b);
    CASE("state-not-kept-after") rp(); rps(); WGPURenderPassEncoder p = ready(48); WGPURenderBundle b = bfinish(bundle(RGBA, 0, 1)); cf_at("execute"); wgpuRenderPassEncoderExecuteBundles(p, 1, &b); cf_at("draw"); wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0); rend(p);
END(bundles);
#undef BASE

#define BASE queries_base
GROUP(queries, "query")
    CASE("zero-count") cf_at("create"); wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 0});
    CASE("count-over-4096") cf_at("create"); wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 4097});
    CASE("timestamp-without-feature") cf_at("create"); wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Timestamp, .count = 2});
    CASE("unknown-type") cf_at("create"); wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = (WGPUQueryType)9, .count = 2});
    CASE("resolve-past-end") WGPUQuerySet q = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 2}); WGPUCommandEncoder e = encoder(); cf_at("resolve"); wgpuCommandEncoderResolveQuerySet(e, q, 1, 2, cf_buf(256, NULL), 0); finish_submit(e);
    CASE("resolve-offset-unaligned") WGPUQuerySet q = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 2}); WGPUCommandEncoder e = encoder(); cf_at("resolve"); wgpuCommandEncoderResolveQuerySet(e, q, 0, 2, cf_buf(256, NULL), 8); finish_submit(e);
    CASE("resolve-buffer-too-small") WGPUQuerySet q = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 2}); WGPUCommandEncoder e = encoder(); cf_at("resolve"); wgpuCommandEncoderResolveQuerySet(e, q, 0, 2, cf_buf(8, NULL), 0); finish_submit(e);
    CASE("resolve-no-usage") WGPUQuerySet q = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 2}); WGPUCommandEncoder e = encoder(); cf_at("resolve"); wgpuCommandEncoderResolveQuerySet(e, q, 0, 2, buf(WGPUBufferUsage_CopyDst, 256), 0); finish_submit(e);
    CASE("write-timestamp-without-feature") WGPUQuerySet q = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 2}); WGPUCommandEncoder e = encoder(); cf_at("write"); wgpuCommandEncoderWriteTimestamp(e, q, 0); finish_submit(e);
    CASE("statistics-without-feature") cf_at("create"); wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = (WGPUQueryType)WGPUNativeQueryType_PipelineStatistics, .count = 2, .nextInChain = &(WGPUQuerySetDescriptorExtras){.chain = {.sType = (WGPUSType)WGPUSType_QuerySetDescriptorExtras}, .pipelineStatistics = (WGPUPipelineStatisticName[]){WGPUPipelineStatisticName_VertexShaderInvocations}, .pipelineStatisticCount = 1}.chain});
    CASE("statistics-on-occlusion-set") WGPUQuerySet q = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 2}); rps(); WGPURenderPassEncoder p = rbegin(); cf_at("query"); wgpuRenderPassEncoderBeginPipelineStatisticsQuery(p, q, 0); wgpuRenderPassEncoderEndPipelineStatisticsQuery(p); rend(p);
    CASE("statistics-end-without-begin") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("query"); wgpuRenderPassEncoderEndPipelineStatisticsQuery(p); rend(p);
    CASE("compute-statistics-on-occlusion-set") WGPUQuerySet q = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 2}); WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); cf_at("query"); wgpuComputePassEncoderBeginPipelineStatisticsQuery(p, q, 0); wgpuComputePassEncoderEndPipelineStatisticsQuery(p); cend(e, p);
    CASE("compute-statistics-end-without-begin") WGPUCommandEncoder e = encoder(); WGPUComputePassEncoder p = cpass(e); cf_at("query"); wgpuComputePassEncoderEndPipelineStatisticsQuery(p); cend(e, p);
END(queries);
#undef BASE

static void ask(WGPULimits l, uint32_t feature) { WGPUFeatureName f = (WGPUFeatureName)feature; cf_at("request"); WGPUDevice d = cf_request((WGPUDeviceDescriptor){.requiredLimits = &l, .requiredFeatureCount = feature ? 1 : 0, .requiredFeatures = &f}); if (d) wgpuDeviceRelease(d); }
#define BASE devices_base
GROUP(devices, "device", WGPULimits l)
    CASE("limit-over-adapter") l = (WGPULimits)WGPU_LIMITS_INIT; l.maxTextureDimension2D = 1000000; ask(l, 0);
    CASE("alignment-not-power") l = (WGPULimits)WGPU_LIMITS_INIT; l.minUniformBufferOffsetAlignment = 100; ask(l, 0);
    CASE("alignment-too-small") l = (WGPULimits)WGPU_LIMITS_INIT; l.minUniformBufferOffsetAlignment = 4; ask(l, 0);
    CASE("missing-feature") l = (WGPULimits)WGPU_LIMITS_INIT; ask(l, WGPUNativeFeature_ShaderF64);
    CASE("unknown-feature") l = (WGPULimits)WGPU_LIMITS_INIT; ask(l, 0x7000);
    CASE("experimental-feature") l = (WGPULimits)WGPU_LIMITS_INIT; ask(l, WGPUNativeFeature_RayQuery);
    CASE("zero-limits") l = (WGPULimits){0}; ask(l, 0);
    CASE("pop-empty-scope") cf_at("pop"); wgpuDevicePopErrorScope(g.device, (WGPUPopErrorScopeCallbackInfo){0});
    CASE("push-internal") cf_at("push"); wgpuDevicePushErrorScope(g.device, WGPUErrorFilter_Internal);
    CASE("push-unknown") cf_at("push"); wgpuDevicePushErrorScope(g.device, (WGPUErrorFilter)77);
END(devices);
#undef BASE

/* Null where an object is needed. */
#define BASE nulls_base
GROUP(nulls, "null")
    CASE("release-buffer") cf_at("release"); wgpuBufferRelease(NULL);
    CASE("write-buffer") cf_at("write"); wgpuQueueWriteBuffer(g.queue, NULL, 0, &n, 4);
    CASE("set-pipeline") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("set-pipeline"); wgpuRenderPassEncoderSetPipeline(p, NULL); rend(p);
    CASE("unset-bind-group") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("set-group"); wgpuRenderPassEncoderSetBindGroup(p, 0, NULL, 0, NULL); rend(p);
    CASE("unset-vertex-buffer") rps(); WGPURenderPassEncoder p = rbegin(); cf_at("set-vertex"); wgpuRenderPassEncoderSetVertexBuffer(p, 0, NULL, 0, 0); rend(p);
    CASE("view-of-null") cf_at("view"); wgpuTextureCreateView(NULL, NULL);
    CASE("module") cf_at("pipeline"); wgpuDeviceCreateComputePipeline(g.device, &(WGPUComputePipelineDescriptor){.compute = {.entryPoint = bt_sv("main")}});
    CASE("shader-without-source") cf_at("create"); wgpuDeviceCreateShaderModule(g.device, &(WGPUShaderModuleDescriptor){0});
    CASE("sampler-descriptor") cf_at("create"); wgpuDeviceCreateSampler(g.device, NULL);
    CASE("encoder-descriptor") cf_at("create"); finish_submit(encoder());
    CASE("submit-null") cf_at("submit"); wgpuQueueSubmit(g.queue, 1, (WGPUCommandBuffer[]){NULL});
END(nulls);
#undef BASE

#define L(NAME, FN) {NAME, FN, FN##_count}
static const CfCheck CHECKS[] = {L("buffer", buffers), L("map", mapping), L("texture", textures), L("view", views), L("sampler", samplers), L("layout", layouts), L("group", groups), {"wgsl", bad_wgsl, sizeof WGSL / sizeof WGSL[0]}, L("compute-pipeline", compute), L("render-pipeline", render),
                                 L("copy", copies), L("compute-pass", cpasses), L("attachment", attachments), L("render-pass", rpasses), L("bundle", bundles), L("query", queries), L("device", devices), L("null", nulls)};
CF_GROUP(cf_negative, CHECKS, true);
