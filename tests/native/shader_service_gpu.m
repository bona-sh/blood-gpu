/* Runs translated shaders on the GPU: out-of-bounds accesses, overrides and zeroed workgroup memory.
 *   clang -fobjc-arc -framework Metal -framework Foundation tests/native/shader_service_gpu.m -o gpu_test
 *   ./gpu_test LIBRARY
 * Buffers sit between guard bytes, so a write that escapes its binding is seen.
 *
 * The same shaders and expected values run on upstream wgpu-native, which shows they are right:
 *   clang -DWITH_WGPU -fobjc-arc -Ipkg/wgpu_native/include -framework Metal -framework Foundation \
 *       tests/native/shader_service_gpu.m tests/native/common/bt.c libwgpu_native.dylib -o wgpu_test
 *   ./wgpu_test */
#import <Metal/Metal.h>
#include "common/bgn.h"
#ifdef WITH_WGPU
#include "common/bt.h"
#endif

enum { GUARD = 4096, GUARD_BYTE = 0x5a };

static id<MTLDevice> device;
static id<MTLCommandQueue> queue;
static int failures, checks;

#define CHECK(cond, ...) do { \
    checks++; \
    if (!(cond)) { failures++; printf("FAIL %s:%d ", current, __LINE__); printf(__VA_ARGS__); printf("\n"); } \
} while (0)
static const char *current = "";

/* A storage or uniform buffer at @group(0) @binding(binding). `data` is updated after the run. */
typedef struct { uint32_t binding; void *data; uint32_t size; } Buf;
typedef struct { uint32_t binding; id<MTLTexture> texture; } Tex;
/* A binding array of textures or samplers. */
typedef struct { uint32_t binding, count; NSArray *resources; } Arr;

typedef struct {
    const char *entry;
    uint32_t flags;
    const BgnConst *constants; uint32_t constant_count;
    Buf buffers[8]; uint32_t buffer_count;
    Tex textures[8]; uint32_t texture_count;
    Arr arrays[4]; uint32_t array_count;
    uint32_t groups[3];
} Run;

#ifdef WITH_WGPU
static Bt bt;

static WGPUTextureFormat wgpu_format(id<MTLTexture> t) {
    return t.pixelFormat == MTLPixelFormatR32Uint ? WGPUTextureFormat_R32Uint : WGPUTextureFormat_RGBA8Unorm;
}

/* A wgpu copy of a 4-byte-per-texel Metal texture. */
static WGPUTexture copy_texture(id<MTLTexture> t) {
    WGPUTextureUsage usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc;
    if (t.pixelFormat == MTLPixelFormatR32Uint && t.mipmapLevelCount == 1) usage |= WGPUTextureUsage_StorageBinding;
    WGPUTexture out = bt_texture(&bt, "t", (uint32_t)t.width, (uint32_t)t.height, (uint32_t)t.arrayLength, (uint32_t)t.mipmapLevelCount, 1, wgpu_format(t), usage);
    for (uint32_t l = 0; l < t.arrayLength; l++) for (uint32_t m = 0; m < t.mipmapLevelCount; m++) {
        uint32_t texels[64], w = MAX((uint32_t)t.width >> m, 1u), h = MAX((uint32_t)t.height >> m, 1u);
        [t getBytes:texels bytesPerRow:w * 4 bytesPerImage:0 fromRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:m slice:l];
        WGPUTexelCopyTextureInfo to = {.texture = out, .mipLevel = m, .origin = {0, 0, l}};
        WGPUTexelCopyBufferLayout layout = {.bytesPerRow = w * 4, .rowsPerImage = h};
        WGPUExtent3D size = {w, h, 1};
        wgpuQueueWriteTexture(bt.queue, &to, texels, w * h * 4, &layout, &size);
    }
    return out;
}

static void read_texture_back(WGPUTexture from, id<MTLTexture> t) {
    for (uint32_t l = 0; l < t.arrayLength; l++) {
        uint32_t w = (uint32_t)t.width, h = (uint32_t)t.height;
        WGPUBuffer b = bt_buffer(&bt, "copy", 256 * h, WGPUBufferUsage_CopySrc, NULL);
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPUTexelCopyTextureInfo src = {.texture = from, .origin = {0, 0, l}};
        WGPUTexelCopyBufferInfo dst = {.buffer = b, .layout = {.bytesPerRow = 256, .rowsPerImage = h}};
        WGPUExtent3D size = {w, h, 1};
        wgpuCommandEncoderCopyTextureToBuffer(enc, &src, &dst, &size);
        bt_submit(&bt, enc);
        void *p = bt_read_buffer(&bt, b, 0, 256 * h);
        [t replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0 slice:l withBytes:p bytesPerRow:256 bytesPerImage:0];
        free(p);
    }
}

static WGPUTextureView view_of(WGPUTexture t, id<MTLTexture> metal) {
    WGPUTextureViewDescriptor d = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
    d.dimension = metal.textureType == MTLTextureType2DArray ? WGPUTextureViewDimension_2DArray : WGPUTextureViewDimension_2D;
    return wgpuTextureCreateView(t, &d);
}

/* wgpu can't derive a layout with binding arrays from the shader. */
static WGPUPipelineLayout binding_array_layout(Run r) {
    WGPUBindGroupLayoutEntry entries[16] = {0};
    WGPUBindGroupLayoutEntryExtras extras[4];
    uint32_t n = 0;
    for (uint32_t a = 0; a < r.array_count; a++) {
        extras[a] = (WGPUBindGroupLayoutEntryExtras){.chain = {.sType = (WGPUSType)WGPUSType_BindGroupLayoutEntryExtras}, .count = r.arrays[a].count};
        entries[n] = (WGPUBindGroupLayoutEntry){.nextInChain = &extras[a].chain, .binding = r.arrays[a].binding, .visibility = WGPUShaderStage_Compute};
        if ([r.arrays[a].resources[0] conformsToProtocol:@protocol(MTLTexture)]) entries[n++].texture = (WGPUTextureBindingLayout){.sampleType = WGPUTextureSampleType_Float, .viewDimension = WGPUTextureViewDimension_2D};
        else entries[n++].sampler.type = WGPUSamplerBindingType_Filtering;
    }
    for (uint32_t b = 0; b < r.buffer_count; b++)
        entries[n++] = (WGPUBindGroupLayoutEntry){.binding = r.buffers[b].binding, .visibility = WGPUShaderStage_Compute, .buffer.type = WGPUBufferBindingType_Storage};
    WGPUBindGroupLayoutDescriptor gd = {.entryCount = n, .entries = entries};
    WGPUBindGroupLayout group = wgpuDeviceCreateBindGroupLayout(bt.device, &gd);
    WGPUPipelineLayoutDescriptor pd = {.bindGroupLayoutCount = 1, .bindGroupLayouts = &group};
    return wgpuDeviceCreatePipelineLayout(bt.device, &pd);
}

static bool run(const char *wgsl, Run r) {
    WGPUConstantEntry constants[8];
    for (uint32_t i = 0; i < r.constant_count; i++) constants[i] = (WGPUConstantEntry){.key = bt_sv(r.constants[i].key), .value = r.constants[i].value};
    WGPUPipelineLayout layout = r.array_count ? binding_array_layout(r) : NULL;
    WGPUComputePipelineDescriptor d = {.layout = layout, .compute = {.module = bt_shader(&bt, current, wgsl), .entryPoint = bt_sv(r.entry), .constantCount = r.constant_count, .constants = constants}};
    WGPUComputePipeline pipeline = wgpuDeviceCreateComputePipeline(bt.device, &d);
    WGPUBindGroupEntry entries[16];
    WGPUBindGroupEntryExtras extras[4];
    uint32_t n = 0;
    WGPUBuffer buffers[8];
    WGPUTexture textures[8];
    for (uint32_t b = 0; b < r.buffer_count; b++) {
        uint32_t whole = r.buffers[b].size + 2 * GUARD;
        uint8_t *data = malloc(whole);
        memset(data, GUARD_BYTE, whole);
        memcpy(data + GUARD, r.buffers[b].data, r.buffers[b].size);
        buffers[b] = bt_buffer(&bt, "b", whole, WGPUBufferUsage_Storage | WGPUBufferUsage_Uniform | WGPUBufferUsage_CopySrc, data);
        free(data);
        entries[n++] = (WGPUBindGroupEntry){.binding = r.buffers[b].binding, .buffer = buffers[b], .offset = GUARD, .size = r.buffers[b].size};
    }
    for (uint32_t t = 0; t < r.texture_count; t++) {
        textures[t] = copy_texture(r.textures[t].texture);
        entries[n++] = (WGPUBindGroupEntry){.binding = r.textures[t].binding, .textureView = view_of(textures[t], r.textures[t].texture)};
    }
    for (uint32_t a = 0; a < r.array_count; a++) {
        WGPUTextureView *views = calloc(16, sizeof *views);
        WGPUSampler *samplers = calloc(16, sizeof *samplers);
        bool is_texture = [r.arrays[a].resources[0] conformsToProtocol:@protocol(MTLTexture)];
        for (uint32_t i = 0; i < r.arrays[a].count; i++) {
            if (is_texture) { id<MTLTexture> t = r.arrays[a].resources[i]; views[i] = view_of(copy_texture(t), t); continue; }
            /* The only sampler array holds a clamping sampler, then a repeating one. */
            WGPUSamplerDescriptor sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
            sd.addressModeU = sd.addressModeV = i ? WGPUAddressMode_Repeat : WGPUAddressMode_ClampToEdge;
            samplers[i] = wgpuDeviceCreateSampler(bt.device, &sd);
        }
        extras[a] = (WGPUBindGroupEntryExtras){.chain = {.sType = (WGPUSType)WGPUSType_BindGroupEntryExtras}};
        if (is_texture) { extras[a].textureViews = views; extras[a].textureViewCount = r.arrays[a].count; }
        else { extras[a].samplers = samplers; extras[a].samplerCount = r.arrays[a].count; }
        entries[n++] = (WGPUBindGroupEntry){.nextInChain = &extras[a].chain, .binding = r.arrays[a].binding};
    }
    WGPUBindGroupDescriptor bgd = {.layout = wgpuComputePipelineGetBindGroupLayout(pipeline, 0), .entryCount = n, .entries = entries};
    WGPUBindGroup group = wgpuDeviceCreateBindGroup(bt.device, &bgd);
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(enc, NULL);
    wgpuComputePassEncoderSetPipeline(pass, pipeline);
    wgpuComputePassEncoderSetBindGroup(pass, 0, group, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(pass, r.groups[0] ?: 1, r.groups[1] ?: 1, r.groups[2] ?: 1);
    wgpuComputePassEncoderEnd(pass);
    bt_submit(&bt, enc);
    for (uint32_t b = 0; b < r.buffer_count; b++) {
        void *p = bt_read_buffer(&bt, buffers[b], GUARD, r.buffers[b].size);
        memcpy(r.buffers[b].data, p, r.buffers[b].size);
        free(p);
    }
    for (uint32_t t = 0; t < r.texture_count; t++) if (r.textures[t].texture.mipmapLevelCount == 1) read_texture_back(textures[t], r.textures[t].texture);
    return true;
}

static void on_wgpu_device(WGPURequestDeviceStatus s, WGPUDevice d, WGPUStringView m, void *out, void *u2) {
    if (s != WGPURequestDeviceStatus_Success) { fprintf(stderr, "no device: %.*s\n", (int)m.length, m.data); exit(2); }
    *(WGPUDevice *)out = d;
}

static void on_wgpu_error(WGPUDevice const *d, WGPUErrorType t, WGPUStringView m, void *u1, void *u2) {
    CHECK(false, "wgpu error: %.*s", (int)m.length, m.data);
}

static void open_wgpu(void) {
    bt = bt_open();
    WGPUFeatureName features[] = {WGPUFeatureName_ShaderF16, (WGPUFeatureName)WGPUNativeFeature_TextureBindingArray,
        (WGPUFeatureName)WGPUNativeFeature_SampledTextureAndStorageBufferArrayNonUniformIndexing};
    WGPULimits limits = {0};
    wgpuAdapterGetLimits(bt.adapter, &limits);
    WGPUNativeLimits native = WGPU_NATIVE_LIMITS_INIT;
    native.maxBindingArrayElementsPerShaderStage = native.maxBindingArraySamplerElementsPerShaderStage = 16;
    limits.nextInChain = (void *)&native.chain;
    WGPUDeviceDescriptor d = {.requiredFeatureCount = 3, .requiredFeatures = features, .requiredLimits = &limits, .uncapturedErrorCallbackInfo = {.callback = on_wgpu_error}};
    bt.device = NULL;
    wgpuAdapterRequestDevice(bt.adapter, &d, (WGPURequestDeviceCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_wgpu_device, .userdata1 = &bt.device});
    while (!bt.device) wgpuInstanceProcessEvents(bt.instance);
    bt.queue = wgpuDeviceGetQueue(bt.device);
}
#else
static bool run(const char *wgsl, Run r) {
    BgnModule m = bgn_wgsl(wgsl);
    CHECK(m.ok, "module: %s", m.error);
    if (!m.ok) return false;
    BgnMsl msl = bgn_msl(&m, r.entry, BGN_STAGE_COMPUTE, r.flags, r.constants, r.constant_count);
    CHECK(msl.ok, "translate: %s", msl.text);
    if (!msl.ok) return false;
    NSError *error = nil;
    MTLCompileOptions *options = [MTLCompileOptions new];
    options.languageVersion = MTLLanguageVersion3_1;
    id<MTLLibrary> lib = [device newLibraryWithSource:@(msl.text) options:options error:&error];
    CHECK(lib, "Metal: %s\n%s", error.localizedDescription.UTF8String, msl.text);
    if (!lib) return false;
    id<MTLComputePipelineState> pipeline = [device newComputePipelineStateWithFunction:[lib newFunctionWithName:@(msl.name)] error:&error];
    CHECK(pipeline, "pipeline: %s", error.localizedDescription.UTF8String);
    if (!pipeline) return false;

    id<MTLCommandBuffer> cb = [queue commandBuffer];
    id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
    [enc setComputePipelineState:pipeline];
    id<MTLBuffer> bound[8];
    uint32_t next_buffer = 0, next_texture = 0;
    for (uint32_t e = 0; e < m.entry_count; e++) {
        const BgnEntry *ep = &m.entries[e];
        if (ep->name_len != strlen(r.entry) || memcmp(m.strings + ep->name_off, r.entry, ep->name_len)) continue;
        for (uint32_t u = 0; u < ep->use_count; u++) {
            const BgnGlobal *g = &m.globals[m.uses[ep->first_use + u]];
            if (g->array_count) {
                for (uint32_t a = 0; a < r.array_count; a++) {
                    if (r.arrays[a].binding != g->binding) continue;
                    MTLResourceID ids[16];
                    for (uint32_t i = 0; i < r.arrays[a].count; i++) {
                        id resource = r.arrays[a].resources[i];
                        ids[i] = [resource gpuResourceID];
                        if ([resource conformsToProtocol:@protocol(MTLTexture)]) [enc useResource:resource usage:MTLResourceUsageRead];
                    }
                    [enc setBytes:ids length:r.arrays[a].count * sizeof ids[0] atIndex:next_buffer];
                }
                next_buffer++;
            } else if (g->kind <= BGN_KIND_STORAGE_READ_WRITE) {
                for (uint32_t b = 0; b < r.buffer_count; b++) {
                    if (r.buffers[b].binding != g->binding) continue;
                    bound[b] = [device newBufferWithLength:r.buffers[b].size + 2 * GUARD options:MTLResourceStorageModeShared];
                    memset(bound[b].contents, GUARD_BYTE, bound[b].length);
                    memcpy((char *)bound[b].contents + GUARD, r.buffers[b].data, r.buffers[b].size);
                    [enc setBuffer:bound[b] offset:GUARD atIndex:next_buffer];
                }
                next_buffer++;
            } else {
                for (uint32_t t = 0; t < r.texture_count; t++)
                    if (r.textures[t].binding == g->binding) [enc setTexture:r.textures[t].texture atIndex:next_texture];
                next_texture++;
            }
        }
    }
    uint32_t sizes[8] = {0};
    for (uint32_t z = 0; z < msl.size_count; z++)
        for (uint32_t b = 0; b < r.buffer_count; b++)
            if (r.buffers[b].binding == msl.sizes[2 * z + 1]) sizes[z] = r.buffers[b].size;
    if (msl.flags & BGN_OUT_NEEDS_SIZES) [enc setBytes:sizes length:sizeof sizes atIndex:BGN_TEST_SIZES_SLOT];
    for (uint32_t t = 0; t < msl.threadgroup_count; t++) [enc setThreadgroupMemoryLength:msl.threadgroup[t] atIndex:t];
    [enc dispatchThreadgroups:MTLSizeMake(r.groups[0] ?: 1, r.groups[1] ?: 1, r.groups[2] ?: 1)
        threadsPerThreadgroup:MTLSizeMake(msl.workgroup[0], msl.workgroup[1], msl.workgroup[2])];
    [enc endEncoding];
    [cb commit];
    [cb waitUntilCompleted];
    CHECK(cb.status == MTLCommandBufferStatusCompleted, "command buffer: %s", cb.error.localizedDescription.UTF8String);
    for (uint32_t b = 0; b < r.buffer_count; b++) {
        const uint8_t *p = bound[b].contents;
        bool clean = true;
        for (uint32_t i = 0; i < GUARD; i++) clean &= p[i] == GUARD_BYTE && p[GUARD + r.buffers[b].size + i] == GUARD_BYTE;
        CHECK(clean, "binding %u was written outside its range", r.buffers[b].binding);
        memcpy(r.buffers[b].data, p + GUARD, r.buffers[b].size);
    }
    bgn_msl_free(&msl);
    bgn_module_free(&m);
    return true;
}
#endif

static const uint32_t ALL = BGN_TRANSLATE_BOUNDS_CHECKS | BGN_TRANSLATE_LOOP_BOUNDS | BGN_TRANSLATE_ZERO_WORKGROUP;

static void check_words(const uint32_t *got, const uint32_t *want, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) CHECK(got[i] == want[i], "word %u is %u (0x%x), not %u", i, got[i], got[i], want[i]);
}

static void runtime_arrays(void) {
    current = "runtime_arrays";
    const char *wgsl =
        "struct Tail { head: vec4<u32>, items: array<vec3<u32>> }\n"
        "@group(0) @binding(0) var<storage, read> indices: array<u32>;\n"
        "@group(0) @binding(1) var<storage, read_write> data: array<u32>;\n"
        "@group(0) @binding(2) var<storage, read_write> tail: Tail;\n"
        "@group(0) @binding(3) var<storage, read_write> out: array<u32>;\n"
        "fn fetch(i: u32) -> u32 { return data[i]; }\n"
        "@compute @workgroup_size(1) fn main() {\n"
        "  for (var n = 0u; n < 5u; n++) {\n"
        "    let i = indices[n];\n"
        "    out[n] = data[i];\n"
        "    out[5u + n] = tail.items[i].y;\n"
        "    out[10u + n] = fetch(i);\n"
        "    data[i] = 1000u + n;\n"
        "    data[i] += 1u;\n"
        "    tail.items[i] = vec3<u32>(7u, 8u + n, 9u);\n"
        "    tail.items[i].x = 3u;\n"
        "    tail.items[0u][i] = 50u + n;\n"
        "  }\n"
        "  out[15] = indices[5];\n"
        "}\n";
    uint32_t indices[5] = {1, 4, 5, 0x7fffffffu, 0xffffffffu};
    uint32_t data[4] = {10, 11, 12, 13};
    uint32_t tail[12] = {1, 2, 3, 4, 20, 21, 22, 0, 30, 31, 32, 0};
    uint32_t out[16];
    memset(out, 0xff, sizeof out);
    if (!run(wgsl, (Run){.entry = "main", .flags = ALL, .buffer_count = 4, .buffers = {{0, indices, sizeof indices}, {1, data, sizeof data}, {2, tail, sizeof tail}, {3, out, sizeof out}}})) return;
    check_words(out, (uint32_t[]){11, 13, 1002, 1003, 1004, 31, 8, 9, 10, 11, 11, 13, 1002, 1003, 1004, 0xffffffffu}, 16);
    check_words(data, (uint32_t[]){10, 1001, 12, 1005}, 4);
    check_words(tail, (uint32_t[]){1, 2, 3, 4, 20, 50, 54, 0, 3, 12, 9, 0}, 12);
}

static void array_length(void) {
    current = "array_length";
    const char *wgsl =
        "struct Tail { head: vec3<u32>, items: array<vec3<f32>> }\n"
        "@group(0) @binding(0) var<storage> tail: Tail;\n"
        "@group(0) @binding(1) var<storage, read_write> out: array<u32>;\n"
        "fn count() -> u32 { return arrayLength(&tail.items); }\n"
        "@compute @workgroup_size(1) fn main() {\n"
        "  let p = &out;\n"
        "  out[0] = count();\n"
        "  if arrayLength(p) == 3u { out[1] = arrayLength(&(*p)) * 10u; }\n"
        "  for (var i = 0u; i < arrayLength(&tail.items); i++) { out[2] += u32(tail.items[i].y); }\n"
        "}\n";
    float tail[20] = {0};                           /* 16 + 4 * 16 bytes */
    for (uint32_t i = 0; i < 4; i++) tail[4 + 4 * i + 1] = i + 1;
    uint32_t out[3] = {0};
    if (!run(wgsl, (Run){.entry = "main", .flags = ALL, .buffer_count = 2, .buffers = {{0, tail, sizeof tail}, {1, out, sizeof out}}})) return;
    check_words(out, (uint32_t[]){4, 30, 10}, 3);
}

static void nested_and_uniform(void) {
    current = "nested_and_uniform";
    const char *wgsl =
        "struct Inner { m: mat3x3<f32>, a: array<vec4<u32>, 2>, n: u32 }\n"
        "struct U { table: array<vec4<u32>, 3>, index: u32 }\n"
        "@group(0) @binding(0) var<uniform> u: U;\n"
        "@group(0) @binding(1) var<storage, read_write> data: array<Inner, 2>;\n"
        "@group(0) @binding(2) var<storage, read_write> out: array<u32>;\n"
        "@compute @workgroup_size(1) fn main() {\n"
        "  let i = u.index;\n"                      /* 3 */
        "  out[0] = u.table[i].x;\n"
        "  out[1] = u.table[2][i];\n"
        "  out[2] = u.table[i + 1u][i + 1u];\n"
        "  out[3] = data[i].n;\n"
        "  out[4] = u32(data[1].m[i].x);\n"
        "  out[5] = u32(data[1].m[2][i - 1u]);\n"
        "  data[1].m[i] = vec3<f32>(9.0);\n"
        "  data[1].m[1][i] = 9.0;\n"
        "  data[i].a[0] = vec4<u32>(9u);\n"
        "  data[0].a[i] = vec4<u32>(9u);\n"
        "  data[0].a[1][i + 1u] = 9u;\n"
        "  data[0].a[1][i] = 5u;\n"
        "  let whole = data[i];\n"
        "  out[6] = whole.n + whole.a[1].w + u32(whole.m[2].z);\n"
        "  let p = &data[0].a[1];\n"
        "  out[7] = (*p)[i];\n"
        "}\n";
    uint32_t u[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 3};
    uint32_t data[48];
    for (uint32_t i = 0; i < 48; i++) data[i] = 100 + i;
    for (uint32_t s = 0; s < 2; s++) for (uint32_t i = 0; i < 12; i++) ((float *)data)[24 * s + i] = (float)i;
    uint32_t before[48];
    memcpy(before, data, sizeof data);
    uint32_t out[8] = {77, 77, 77, 77, 77, 77, 77, 77};
    if (!run(wgsl, (Run){.entry = "main", .flags = ALL, .buffer_count = 3, .buffers = {{0, u, sizeof u}, {1, data, sizeof data}, {2, out, sizeof out}}})) return;
    check_words(out, (uint32_t[]){9, 12, 12, 144, 8, 10, 296, 5}, 8);
    for (uint32_t i = 16; i < 20; i++) before[i] = before[i + 20] = 9;
    before[19] = 5;
    for (uint32_t i = 32; i < 35; i++) ((float *)before)[i] = 9;
    ((float *)before)[30] = 9;
    check_words(data, before, 48);
}

static void atomics(void) {
    current = "atomics";
    const char *wgsl =
        "@group(0) @binding(0) var<storage, read_write> counters: array<atomic<u32>>;\n"
        "@group(0) @binding(1) var<storage, read_write> out: array<u32>;\n"
        "@group(0) @binding(2) var<storage, read_write> fixed: array<atomic<i32>, 2>;\n"
        "@compute @workgroup_size(1) fn main() {\n"
        "  for (var i = 2u; i < 5u; i++) {\n"
        "    let n = (i - 2u) * 4u;\n"
        "    out[n] = atomicAdd(&counters[i], 5u);\n"
        "    out[n + 1u] = atomicLoad(&counters[i]);\n"
        "    atomicStore(&counters[i], 40u + i);\n"
        "    out[n + 2u] = atomicExchange(&counters[i], 60u + i);\n"
        "    out[n + 3u] = u32(atomicMax(&fixed[i - 1u], 9));\n"
        "    atomicSub(&counters[i], 1u);\n"
        "  }\n"
        "}\n";
    uint32_t counters[3] = {1, 2, 3}, fixed[2] = {4, 5}, out[12];
    memset(out, 0xff, sizeof out);
    if (!run(wgsl, (Run){.entry = "main", .flags = ALL, .buffer_count = 3, .buffers = {{0, counters, sizeof counters}, {1, out, sizeof out}, {2, fixed, sizeof fixed}}})) return;
    check_words(out, (uint32_t[]){3, 8, 42, 5, 61, 66, 43, 9, 62, 67, 44, 9}, 12);
    check_words(counters, (uint32_t[]){1, 2, 63}, 3);
    check_words(fixed, (uint32_t[]){4, 9}, 2);
}

static void clamped_indexing(void) {
    current = "clamped_indexing";
    const char *wgsl =
        "@group(0) @binding(0) var<storage, read_write> io: array<u32>;\n"
        "var<private> table: array<u32, 4> = array<u32, 4>(1u, 2u, 3u, 4u);\n"
        "var<private> start: u32 = 41u;\n"
        "var<workgroup> shared_data: array<u32, 3>;\n"
        "@compute @workgroup_size(1) fn main() {\n"
        "  let i = io[0];\n"                        /* 9 */
        "  var local = array<u32, 3>(10u, 20u, 30u);\n"
        "  var v = vec4<u32>(5u, 6u, 7u, 8u);\n"
        "  io[1] = local[i] + table[i] + start;\n"
        "  io[2] = v[i];\n"
        "  local[i] = 99u;\n"
        "  io[3] = local[2];\n"
        "  shared_data[i] = 12u;\n"
        "  io[4] = shared_data[2];\n"
        "  io[5] = shared_data[0];\n"
        "  io[6] = local[i32(io[7])];\n"            /* -1 */
        "}\n";
    uint32_t io[8] = {9, 0, 0, 0, 0, 0, 0, 0xffffffffu};
    if (!run(wgsl, (Run){.entry = "main", .flags = ALL, .buffer_count = 1, .buffers = {{0, io, sizeof io}}})) return;
    check_words(io, (uint32_t[]){9, 75, 8, 99, 12, 0, 99, 0xffffffffu}, 8);
}

static id<MTLTexture> texture(MTLPixelFormat format, uint32_t w, uint32_t h, uint32_t layers, uint32_t mips, const uint32_t *texels) {
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:w height:h mipmapped:NO];
    d.mipmapLevelCount = mips;
    d.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    d.storageMode = MTLStorageModeShared;
    if (layers) { d.textureType = MTLTextureType2DArray; d.arrayLength = layers; }
    id<MTLTexture> t = [device newTextureWithDescriptor:d];
    for (uint32_t l = 0; l < (layers ?: 1); l++) for (uint32_t m = 0; m < mips; m++) {
        uint32_t mw = MAX(w >> m, 1u), mh = MAX(h >> m, 1u);
        [t replaceRegion:MTLRegionMake2D(0, 0, mw, mh) mipmapLevel:m slice:l withBytes:texels bytesPerRow:mw * 4 bytesPerImage:0];
    }
    return t;
}

static void textures(void) {
    current = "textures";
    const char *wgsl =
        "@group(0) @binding(0) var t: texture_2d<u32>;\n"
        "@group(0) @binding(1) var a: texture_2d_array<u32>;\n"
        "@group(0) @binding(2) var s: texture_storage_2d<r32uint, write>;\n"
        "@group(0) @binding(3) var<storage, read_write> out: array<u32>;\n"
        "@group(0) @binding(4) var rw: texture_storage_2d<r32uint, read_write>;\n"
        "@group(0) @binding(5) var sa: texture_storage_2d_array<r32uint, write>;\n"
        "fn inside(p: vec2<i32>, level: i32) -> u32 { return textureLoad(t, p, level).x; }\n"
        "@compute @workgroup_size(1) fn main() {\n"
        "  out[0] = inside(vec2<i32>(1, 1), 0);\n"
        "  out[1] = inside(vec2<i32>(4, 0), 0);\n"
        "  out[2] = inside(vec2<i32>(-1, 0), 0);\n"
        "  out[3] = inside(vec2<i32>(0, 0), 2);\n"
        "  out[4] = inside(vec2<i32>(1, 1), 1);\n"
        "  out[5] = inside(vec2<i32>(2, 1), 1);\n"
        "  out[6] = textureLoad(a, vec2<u32>(3u, 3u), 1, 0).x;\n"
        "  out[7] = textureLoad(a, vec2<u32>(3u, 3u), 2, 0).x;\n"
        "  out[8] = textureLoad(rw, vec2<u32>(0u, 9u)).x;\n"
        "  textureStore(s, vec2<i32>(2, 0), vec4<u32>(500u));\n"
        "  textureStore(s, vec2<i32>(4, 0), vec4<u32>(600u));\n"
        "  textureStore(s, vec2<i32>(-1, 1), vec4<u32>(700u));\n"
        "  textureStore(s, vec2<i32>(0, 4), vec4<u32>(800u));\n"
        "  textureStore(rw, vec2<i32>(4, 4), vec4<u32>(900u));\n"
        "  textureStore(sa, vec2<i32>(0, 0), 2, vec4<u32>(901u));\n"
        "  textureStore(sa, vec2<i32>(0, 0), -1, vec4<u32>(902u));\n"
        "  textureStore(sa, vec2<i32>(1, 0), 1, vec4<u32>(903u));\n"
        "}\n";
    uint32_t texels[16], out[9];
    memset(out, 0xff, sizeof out);
    for (uint32_t i = 0; i < 16; i++) texels[i] = 100 + i;
    id<MTLTexture> s = texture(MTLPixelFormatR32Uint, 4, 4, 0, 1, texels), rw = texture(MTLPixelFormatR32Uint, 4, 4, 0, 1, texels);
    id<MTLTexture> sa = texture(MTLPixelFormatR32Uint, 4, 4, 2, 1, texels);
    if (!run(wgsl, (Run){.entry = "main", .flags = ALL, .buffer_count = 1, .buffers = {{3, out, sizeof out}}, .texture_count = 5,
            .textures = {{0, texture(MTLPixelFormatR32Uint, 4, 4, 0, 2, texels)}, {1, texture(MTLPixelFormatR32Uint, 4, 4, 2, 1, texels)}, {2, s}, {4, rw}, {5, sa}}})) return;
    check_words(out, (uint32_t[]){105, 103, 103, 100, 103, 103, 115, 115, 112}, 9);
    uint32_t after[16];
    [s getBytes:after bytesPerRow:16 fromRegion:MTLRegionMake2D(0, 0, 4, 4) mipmapLevel:0];
    texels[2] = 500;
    check_words(after, texels, 16);
    texels[2] = 102;
    [rw getBytes:after bytesPerRow:16 fromRegion:MTLRegionMake2D(0, 0, 4, 4) mipmapLevel:0];
    check_words(after, texels, 16);
    [sa getBytes:after bytesPerRow:16 bytesPerImage:0 fromRegion:MTLRegionMake2D(0, 0, 4, 4) mipmapLevel:0 slice:0];
    check_words(after, texels, 16);
    texels[1] = 903;
    [sa getBytes:after bytesPerRow:16 bytesPerImage:0 fromRegion:MTLRegionMake2D(0, 0, 4, 4) mipmapLevel:0 slice:1];
    check_words(after, texels, 16);
}

static id<MTLSamplerState> sampler(MTLSamplerAddressMode address) {
    MTLSamplerDescriptor *d = [MTLSamplerDescriptor new];
    d.sAddressMode = d.tAddressMode = address;
    d.supportArgumentBuffers = YES;
    return [device newSamplerStateWithDescriptor:d];
}

static void binding_arrays(void) {
    current = "binding_arrays";
    const char *wgsl =
        "@group(0) @binding(0) var textures: binding_array<texture_2d<f32>, 3>;\n"
        "@group(0) @binding(1) var samplers: binding_array<sampler, 2>;\n"
        "@group(0) @binding(2) var<storage, read_write> out: array<u32>;\n"
        "@compute @workgroup_size(1) fn main() {\n"
        "  for (var i = 0u; i < 3u; i++) {\n"
        "    out[i] = pack4x8unorm(textureLoad(textures[i], vec2<u32>(i, 1u), 0));\n"
        "    out[3u + i] = pack4x8unorm(textureSampleLevel(textures[i], samplers[i % 2u], vec2<f32>(1.125, 0.125), 0.0));\n"
        "  }\n"
        "}\n";
    uint32_t texels[3][16], out[6] = {0};
    for (uint32_t t = 0; t < 3; t++) for (uint32_t i = 0; i < 16; i++) texels[t][i] = 0x01000000u * (t + 1) + i;
    NSArray *textures = @[texture(MTLPixelFormatRGBA8Unorm, 4, 4, 0, 1, texels[0]), texture(MTLPixelFormatRGBA8Unorm, 4, 4, 0, 1, texels[1]), texture(MTLPixelFormatRGBA8Unorm, 4, 4, 0, 1, texels[2])];
    NSArray *samplers = @[sampler(MTLSamplerAddressModeClampToEdge), sampler(MTLSamplerAddressModeRepeat)];
    if (!run(wgsl, (Run){.entry = "main", .flags = ALL, .buffer_count = 1, .buffers = {{2, out, sizeof out}},
            .array_count = 2, .arrays = {{0, 3, textures}, {1, 2, samplers}}})) return;
    check_words(out, (uint32_t[]){0x01000004, 0x02000005, 0x03000006, 0x01000003, 0x02000000, 0x03000003}, 6);
}

static void compare_exchange(void) {
    current = "compare_exchange";
    const char *wgsl =
        "@group(0) @binding(0) var<storage, read_write> a: array<atomic<u32>>;\n"
        "@group(0) @binding(1) var<storage, read_write> out: array<u32>;\n"
        "var<workgroup> w: atomic<i32>;\n"
        "@compute @workgroup_size(1) fn main() {\n"
        "  let miss = atomicCompareExchangeWeak(&a[0], 9u, 1u);\n"
        "  out[0] = miss.old_value; out[1] = u32(miss.exchanged);\n"
        "  for (var n = 0; n < 1000; n++) {\n"          /* a weak exchange may fail now and then */
        "    let old = atomicLoad(&a[out[2]]);\n"            /* 100: clamped to 1 */
        "    let r = atomicCompareExchangeWeak(&a[out[2]], old, old * 3u);\n"
        "    if r.exchanged { out[3] = r.old_value; break; }\n"
        "  }\n"
        "  for (var n = 0; n < 1000; n++) { if atomicCompareExchangeWeak(&w, 0, -4).exchanged { break; } }\n"
        "  out[4] = u32(-atomicLoad(&w));\n"
        "}\n";
    uint32_t a[2] = {5, 7}, out[5] = {0, 9, 100};
    if (!run(wgsl, (Run){.entry = "main", .flags = ALL, .buffer_count = 2, .buffers = {{0, a, sizeof a}, {1, out, sizeof out}}})) return;
    check_words(a, (uint32_t[]){5, 21}, 2);
    check_words(out, (uint32_t[]){5, 0, 100, 7, 4}, 5);
}

static void half_floats(void) {
    current = "half_floats";
    const char *wgsl =
        "enable f16;\n"
        "struct P { a: vec3<f16>, b: f16, m: mat2x2<f16> }\n"
        "@group(0) @binding(0) var<storage, read_write> d: array<P>;\n"
        "override k: f16 = 2.0h;\n"
        "@compute @workgroup_size(1) fn main() {\n"
        "  var p = d[1];\n"
        "  p.a = p.a * k + vec3<f16>(0.5h);\n"
        "  p.b = f16(f32(p.b) + 0.25) + dot(p.a, vec3<f16>(1.0h));\n"
        "  p.m = p.m * p.m;\n"
        "  d[1] = p;\n"
        "}\n";
    __fp16 d[16] = {0}, want[16] = {0};
    memcpy(d + 8, (__fp16[]){1, 2, 3, 4, 1, 2, 3, 4}, 16);
    memcpy(want + 8, (__fp16[]){3.5, 6.5, 9.5, 23.75, 7, 10, 15, 22}, 16);
    BgnConst k = {"k", 3};
    if (!run(wgsl, (Run){.entry = "main", .flags = ALL, .constants = &k, .constant_count = 1, .buffer_count = 1, .buffers = {{0, d, sizeof d}}})) return;
    check_words((uint32_t *)d, (uint32_t *)want, 8);
}

static void overrides(void) {
    current = "overrides";
    const char *wgsl =
        "@id(3) override width: u32 = 2u;\n"
        "override scale: f32 = 1.5;\n"
        "override enabled: bool = false;\n"
        "override offset: i32;\n"
        "override derived: u32 = width * 4u;\n"
        "override unused: f32;\n"
        "var<workgroup> cells: array<u32, derived>;\n"
        "@group(0) @binding(0) var<storage, read_write> out: array<i32>;\n"
        "@compute @workgroup_size(width, 1, derived / width)\n"
        "fn main(@builtin(local_invocation_index) i: u32, @builtin(global_invocation_id) id: vec3<u32>) {\n"
        "  cells[i] = i + 1u;\n"
        "  workgroupBarrier();\n"
        "  if i == 0u {\n"
        "    var sum = 0u;\n"
        "    for (var k = 0u; k < derived; k++) { sum += cells[k]; }\n"
        "    out[0] = i32(sum); out[1] = i32(width); out[2] = i32(scale * 100.0);\n"
        "    out[3] = select(0, 1, enabled); out[4] = offset; out[5] = i32(derived);\n"
        "  }\n"
        "}\n"
        "@compute @workgroup_size(1) fn other() { out[0] = i32(unused); }\n";
    int32_t out[6] = {0};
    const BgnConst first[] = {{"offset", -7}};
    if (run(wgsl, (Run){.entry = "main", .flags = ALL, .constants = first, .constant_count = 1, .buffer_count = 1, .buffers = {{0, out, sizeof out}}}))
        check_words((uint32_t *)out, (uint32_t *)(int32_t[]){36, 2, 150, 0, -7, 8}, 6);
    const BgnConst second[] = {{"offset", 12}, {"3", 4}, {"scale", 0.25}, {"enabled", 1}};
    if (run(wgsl, (Run){.entry = "main", .flags = ALL, .constants = second, .constant_count = 4, .buffer_count = 1, .buffers = {{0, out, sizeof out}}}))
        check_words((uint32_t *)out, (uint32_t *)(int32_t[]){136, 4, 25, 1, 12, 16}, 6);
}

static void zeroed_workgroup_memory(void) {
    current = "zeroed_workgroup_memory";
    const char *wgsl =
        "struct S { a: vec3<f32>, b: array<atomic<u32>, 5>, c: mat2x2<f32>, d: bool }\n"
        "var<workgroup> s: S;\n"
        "var<workgroup> big: array<vec4<u32>, 256>;\n"
        "@group(0) @binding(0) var<storage, read_write> out: array<u32>;\n"
        "@compute @workgroup_size(64) fn dirty(@builtin(local_invocation_index) i: u32) {\n"
        "  big[i * 4u] = vec4<u32>(7u); big[i * 4u + 1u] = vec4<u32>(7u); big[i * 4u + 2u] = vec4<u32>(7u); big[i * 4u + 3u] = vec4<u32>(7u);\n"
        "  workgroupBarrier(); out[i % 4u] = big[255u - i].x;\n"
        "}\n"
        "@compute @workgroup_size(64) fn main(@builtin(local_invocation_index) i: u32, @builtin(workgroup_id) g: vec3<u32>) {\n"
        "  var bits = 0u;\n"
        "  for (var k = 0u; k < 4u; k++) { let v = big[i * 4u + k]; bits |= v.x | v.y | v.z | v.w; }\n"
        "  bits |= atomicLoad(&s.b[i % 5u]) | u32(s.a.x + s.a.y + s.a.z + s.c[0].x + s.c[1].y) | u32(s.d);\n"
        "  if bits != 0u { out[g.x] = 1u; }\n"
        "}\n";
    uint32_t out[32];
    memset(out, 0, sizeof out);
    run(wgsl, (Run){.entry = "dirty", .flags = ALL, .buffer_count = 1, .buffers = {{0, out, sizeof out}}, .groups = {32}});
    memset(out, 0, sizeof out);
    if (run(wgsl, (Run){.entry = "main", .flags = ALL, .buffer_count = 1, .buffers = {{0, out, sizeof out}}, .groups = {32}}))
        for (uint32_t i = 0; i < 32; i++) CHECK(out[i] == 0, "workgroup %u saw dirty memory", i);
}

int main(int argc, char **argv) {
    @autoreleasepool {
#ifdef WITH_WGPU
        open_wgpu();
#else
        if (argc < 2) { fprintf(stderr, "usage: %s LIBRARY\n", argv[0]); return 2; }
        bgn_load(argv[1]);
#endif
        device = MTLCreateSystemDefaultDevice();
        queue = [device newCommandQueue];
        if (!queue) { fprintf(stderr, "no Metal device\n"); return 2; }
        runtime_arrays();
        array_length();
        nested_and_uniform();
        atomics();
        clamped_indexing();
        textures();
        binding_arrays();
        compare_exchange();
        half_floats();
        overrides();
        zeroed_workgroup_memory();
        printf("%s: %d checks, %d failed\n", failures ? "FAIL" : "ok", checks, failures);
    }
    return failures != 0;
}
