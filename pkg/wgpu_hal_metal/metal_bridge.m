// High-Performance Objective-C ARC Metal HAL bridge for blood-gpu (`pkg/wgpu_hal_metal`).
// 100% wgpu-hal 31.0.1 Metal backend parity: lock-free direct-indexed handle reads,
// batched command-stream executors with cached Obj-C IMPs, unretained command buffers,
// MTLIndirectCommandBuffer, MTLArgumentEncoder, MSAA resolve, MRT, 1D/2D/Array/Cube/3D/swizzled
// textures, occlusion + timestamp queries, MTLBinaryArchive pipeline cache, MTLFence & MTLSharedEvent.
#if !__has_feature(objc_arc)
#error "wgpu_hal_metal/metal_bridge.m requires -fobjc-arc"
#endif

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <CoreGraphics/CoreGraphics.h>
#include <dispatch/dispatch.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <os/lock.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// ============================================================================
// Compile-time ABI verification against conv.blood constants
// ============================================================================

_Static_assert(MTLPixelFormatInvalid == 0, "MTLPixelFormatInvalid");
_Static_assert(MTLPixelFormatR8Unorm == 10, "MTLPixelFormatR8Unorm");
_Static_assert(MTLPixelFormatR8Snorm == 12, "MTLPixelFormatR8Snorm");
_Static_assert(MTLPixelFormatR8Uint == 13, "MTLPixelFormatR8Uint");
_Static_assert(MTLPixelFormatR8Sint == 14, "MTLPixelFormatR8Sint");
_Static_assert(MTLPixelFormatR16Unorm == 20, "MTLPixelFormatR16Unorm");
_Static_assert(MTLPixelFormatR16Snorm == 22, "MTLPixelFormatR16Snorm");
_Static_assert(MTLPixelFormatR16Uint == 23, "MTLPixelFormatR16Uint");
_Static_assert(MTLPixelFormatR16Sint == 24, "MTLPixelFormatR16Sint");
_Static_assert(MTLPixelFormatR16Float == 25, "MTLPixelFormatR16Float");
_Static_assert(MTLPixelFormatRG8Unorm == 30, "MTLPixelFormatRG8Unorm");
_Static_assert(MTLPixelFormatRG8Snorm == 32, "MTLPixelFormatRG8Snorm");
_Static_assert(MTLPixelFormatRG8Uint == 33, "MTLPixelFormatRG8Uint");
_Static_assert(MTLPixelFormatRG8Sint == 34, "MTLPixelFormatRG8Sint");
_Static_assert(MTLPixelFormatR32Uint == 53, "MTLPixelFormatR32Uint");
_Static_assert(MTLPixelFormatR32Sint == 54, "MTLPixelFormatR32Sint");
_Static_assert(MTLPixelFormatR32Float == 55, "MTLPixelFormatR32Float");
_Static_assert(MTLPixelFormatRG16Unorm == 60, "MTLPixelFormatRG16Unorm");
_Static_assert(MTLPixelFormatRG16Snorm == 62, "MTLPixelFormatRG16Snorm");
_Static_assert(MTLPixelFormatRG16Uint == 63, "MTLPixelFormatRG16Uint");
_Static_assert(MTLPixelFormatRG16Sint == 64, "MTLPixelFormatRG16Sint");
_Static_assert(MTLPixelFormatRG16Float == 65, "MTLPixelFormatRG16Float");
_Static_assert(MTLPixelFormatRGBA8Unorm == 70, "MTLPixelFormatRGBA8Unorm");
_Static_assert(MTLPixelFormatRGBA8Unorm_sRGB == 71, "MTLPixelFormatRGBA8Unorm_sRGB");
_Static_assert(MTLPixelFormatRGBA8Snorm == 72, "MTLPixelFormatRGBA8Snorm");
_Static_assert(MTLPixelFormatRGBA8Uint == 73, "MTLPixelFormatRGBA8Uint");
_Static_assert(MTLPixelFormatRGBA8Sint == 74, "MTLPixelFormatRGBA8Sint");
_Static_assert(MTLPixelFormatBGRA8Unorm == 80, "MTLPixelFormatBGRA8Unorm");
_Static_assert(MTLPixelFormatBGRA8Unorm_sRGB == 81, "MTLPixelFormatBGRA8Unorm_sRGB");
_Static_assert(MTLPixelFormatRGB10A2Unorm == 90, "MTLPixelFormatRGB10A2Unorm");
_Static_assert(MTLPixelFormatRGB10A2Uint == 91, "MTLPixelFormatRGB10A2Uint");
_Static_assert(MTLPixelFormatRG11B10Float == 92, "MTLPixelFormatRG11B10Float");
_Static_assert(MTLPixelFormatRGB9E5Float == 93, "MTLPixelFormatRGB9E5Float");
_Static_assert(MTLPixelFormatRG32Uint == 103, "MTLPixelFormatRG32Uint");
_Static_assert(MTLPixelFormatRG32Sint == 104, "MTLPixelFormatRG32Sint");
_Static_assert(MTLPixelFormatRG32Float == 105, "MTLPixelFormatRG32Float");
_Static_assert(MTLPixelFormatRGBA16Unorm == 110, "MTLPixelFormatRGBA16Unorm");
_Static_assert(MTLPixelFormatRGBA16Snorm == 112, "MTLPixelFormatRGBA16Snorm");
_Static_assert(MTLPixelFormatRGBA16Uint == 113, "MTLPixelFormatRGBA16Uint");
_Static_assert(MTLPixelFormatRGBA16Sint == 114, "MTLPixelFormatRGBA16Sint");
_Static_assert(MTLPixelFormatRGBA16Float == 115, "MTLPixelFormatRGBA16Float");
_Static_assert(MTLPixelFormatRGBA32Uint == 123, "MTLPixelFormatRGBA32Uint");
_Static_assert(MTLPixelFormatRGBA32Sint == 124, "MTLPixelFormatRGBA32Sint");
_Static_assert(MTLPixelFormatRGBA32Float == 125, "MTLPixelFormatRGBA32Float");
_Static_assert(MTLPixelFormatBC1_RGBA == 130, "MTLPixelFormatBC1_RGBA");
_Static_assert(MTLPixelFormatBC7_RGBAUnorm == 152, "MTLPixelFormatBC7_RGBAUnorm");
_Static_assert(MTLPixelFormatASTC_4x4_LDR == 204, "MTLPixelFormatASTC_4x4_LDR");
_Static_assert(MTLPixelFormatDepth16Unorm == 250, "MTLPixelFormatDepth16Unorm");
_Static_assert(MTLPixelFormatDepth32Float == 252, "MTLPixelFormatDepth32Float");
_Static_assert(MTLPixelFormatStencil8 == 253, "MTLPixelFormatStencil8");
_Static_assert(MTLPixelFormatDepth24Unorm_Stencil8 == 255, "MTLPixelFormatDepth24Unorm_Stencil8");
_Static_assert(MTLPixelFormatDepth32Float_Stencil8 == 260, "MTLPixelFormatDepth32Float_Stencil8");
_Static_assert(MTLPixelFormatX32_Stencil8 == 261, "MTLPixelFormatX32_Stencil8");
_Static_assert(MTLPixelFormatX24_Stencil8 == 262, "MTLPixelFormatX24_Stencil8");

_Static_assert(MTLVertexFormatFloat == 28, "MTLVertexFormatFloat");
_Static_assert(MTLVertexFormatFloat4 == 31, "MTLVertexFormatFloat4");
_Static_assert(MTLVertexFormatInt1010102Normalized == 40, "MTLVertexFormatInt1010102Normalized");
_Static_assert(MTLVertexFormatUInt1010102Normalized == 41, "MTLVertexFormatUInt1010102Normalized");
_Static_assert(MTLVertexFormatUChar4Normalized_BGRA == 42, "MTLVertexFormatUChar4Normalized_BGRA");
_Static_assert(MTLVertexFormatUChar == 45, "MTLVertexFormatUChar");
_Static_assert(MTLVertexFormatHalf == 53, "MTLVertexFormatHalf");

_Static_assert(MTLBlendFactorSourceAlpha == 4, "MTLBlendFactorSourceAlpha");
_Static_assert(MTLBlendFactorSource1Color == 15, "MTLBlendFactorSource1Color");
_Static_assert(MTLBlendOperationAdd == 0, "MTLBlendOperationAdd");
_Static_assert(MTLColorWriteMaskRed == 8, "MTLColorWriteMaskRed");
_Static_assert(MTLColorWriteMaskAlpha == 1, "MTLColorWriteMaskAlpha");
_Static_assert(MTLCompareFunctionLess == 1, "MTLCompareFunctionLess");
_Static_assert(MTLCompareFunctionAlways == 7, "MTLCompareFunctionAlways");
_Static_assert(MTLSamplerAddressModeClampToEdge == 0, "MTLSamplerAddressModeClampToEdge");
_Static_assert(MTLSamplerAddressModeRepeat == 2, "MTLSamplerAddressModeRepeat");
_Static_assert(MTLSamplerAddressModeClampToBorderColor == 5, "MTLSamplerAddressModeClampToBorderColor");
_Static_assert(MTLPrimitiveTypeTriangle == 3, "MTLPrimitiveTypeTriangle");
_Static_assert(MTLDepthClipModeClip == 0, "MTLDepthClipModeClip");
_Static_assert(MTLDepthClipModeClamp == 1, "MTLDepthClipModeClamp");
_Static_assert(MTLTriangleFillModeFill == 0, "MTLTriangleFillModeFill");
_Static_assert(MTLTriangleFillModeLines == 1, "MTLTriangleFillModeLines");
_Static_assert(MTLIndexTypeUInt16 == 0, "MTLIndexTypeUInt16");
_Static_assert(MTLIndexTypeUInt32 == 1, "MTLIndexTypeUInt32");
_Static_assert(MTLVisibilityResultModeDisabled == 0, "MTLVisibilityResultModeDisabled");
_Static_assert(MTLVisibilityResultModeBoolean == 1, "MTLVisibilityResultModeBoolean");
_Static_assert(MTLVisibilityResultModeCounting == 2, "MTLVisibilityResultModeCounting");
_Static_assert(MTLLoadActionClear == 2, "MTLLoadActionClear");
_Static_assert(MTLStoreActionStore == 1, "MTLStoreActionStore");
_Static_assert(MTLTextureType2D == 2, "MTLTextureType2D");
_Static_assert(MTLTextureSwizzleRed == 2, "MTLTextureSwizzleRed");
_Static_assert(MTLTextureUsageRenderTarget == 4, "MTLTextureUsageRenderTarget");
_Static_assert(MTLResourceStorageModePrivate == 32, "MTLResourceStorageModePrivate");
_Static_assert(MTLResourceHazardTrackingModeUntracked == 256, "MTLResourceHazardTrackingModeUntracked");
_Static_assert(MTLResourceUsageRead == 1, "MTLResourceUsageRead");
_Static_assert(MTLResourceUsageWrite == 2, "MTLResourceUsageWrite");
_Static_assert(MTLIndirectCommandTypeDraw == 1, "MTLIndirectCommandTypeDraw");
_Static_assert(MTLIndirectCommandTypeDrawIndexed == 2, "MTLIndirectCommandTypeDrawIndexed");
_Static_assert(MTLIndirectCommandTypeConcurrentDispatch == 32, "MTLIndirectCommandTypeConcurrentDispatch");
_Static_assert(MTLCounterSamplingPointAtStageBoundary == 0, "MTLCounterSamplingPointAtStageBoundary");
_Static_assert(MTLDispatchTypeSerial == 0, "MTLDispatchTypeSerial");
_Static_assert(MTLDispatchTypeConcurrent == 1, "MTLDispatchTypeConcurrent");
_Static_assert(MTLAccelerationStructureUsageRefit == 1, "MTLAccelerationStructureUsageRefit");
_Static_assert(MTLAccelerationStructureUsagePreferFastBuild == 2, "MTLAccelerationStructureUsagePreferFastBuild");
_Static_assert(MTLAccelerationStructureInstanceOptionOpaque == 4, "MTLAccelerationStructureInstanceOptionOpaque");
_Static_assert(sizeof(MTLAccelerationStructureInstanceDescriptor) == 64, "MTLAccelerationStructureInstanceDescriptor");

// ============================================================================
// Lock-Free Read, Fixed-Address Direct-Indexed ARC Handle Table (65,536 slots)
// Zero mutex locks on EVERY hot-path handle lookup!
// ============================================================================

#define HANDLE_TABLE_CAP 65536u
#define HANDLE_INDEX_MASK (HANDLE_TABLE_CAP - 1u)

typedef struct {
    _Atomic(void *) obj; // CFBridgingRetain'd Obj-C object, or NULL
    _Atomic(uint32_t) gen;
    uint32_t next_free;
} HandleSlot;

static os_unfair_lock g_alloc_lock = OS_UNFAIR_LOCK_INIT;
static HandleSlot g_slots[HANDLE_TABLE_CAP];
static uint32_t g_used = 1u; // index 0 reserved
static uint32_t g_free_head = 0u;

static uint64_t handle_insert(id obj) {
    if (!obj) return 0;
    os_unfair_lock_lock(&g_alloc_lock);
    uint32_t idx = 0;
    if (g_free_head != 0) {
        idx = g_free_head;
        g_free_head = g_slots[idx].next_free;
    } else {
        if (g_used >= HANDLE_TABLE_CAP) {
            os_unfair_lock_unlock(&g_alloc_lock);
            return 0;
        }
        idx = g_used++;
    }
    uint32_t gen = atomic_load_explicit(&g_slots[idx].gen, memory_order_relaxed) + 1u;
    if (gen == 0) gen = 1u;
    atomic_store_explicit(&g_slots[idx].gen, gen, memory_order_relaxed);
    void *retained = (void *)CFBridgingRetain(obj);
    atomic_store_explicit(&g_slots[idx].obj, retained, memory_order_release);
    g_slots[idx].next_free = 0;
    os_unfair_lock_unlock(&g_alloc_lock);
    return ((uint64_t)gen << 32) | (uint64_t)idx;
}

// Lock-free hot-path lookup: single acquire load + generation check, ZERO locks, ZERO retain/release!
static inline __unsafe_unretained id handle_get_fast(uint64_t h) {
    uint32_t idx = (uint32_t)(h & HANDLE_INDEX_MASK);
    if (__builtin_expect(idx == 0, 0)) return nil;
    uint32_t gen = (uint32_t)(h >> 32);
    void *ptr = atomic_load_explicit(&g_slots[idx].obj, memory_order_acquire);
    if (__builtin_expect(ptr == NULL, 0)) return nil;
    if (__builtin_expect(atomic_load_explicit(&g_slots[idx].gen, memory_order_relaxed) != gen, 0)) return nil;
    return (__bridge id)ptr;
}

static void handle_remove(uint64_t h) {
    if (h == 0) return;
    uint32_t idx = (uint32_t)(h & HANDLE_INDEX_MASK);
    uint32_t gen = (uint32_t)(h >> 32);
    void *to_release = NULL;
    os_unfair_lock_lock(&g_alloc_lock);
    if (idx > 0 && idx < g_used && atomic_load_explicit(&g_slots[idx].gen, memory_order_relaxed) == gen) {
        to_release = atomic_exchange_explicit(&g_slots[idx].obj, NULL, memory_order_acq_rel);
        if (to_release != NULL) {
            g_slots[idx].next_free = g_free_head;
            g_free_head = idx;
        }
    }
    os_unfair_lock_unlock(&g_alloc_lock);
    if (to_release != NULL) {
        @autoreleasepool {
            id released = CFBridgingRelease(to_release);
            (void)released;
        }
    }
}

static NSString *ns_string_from_slice(const uint8_t *ptr, size_t len) {
    if (!ptr || len == 0) return @"";
    return [[NSString alloc] initWithBytes:ptr length:len encoding:NSUTF8StringEncoding];
}

static uint64_t write_ns_string_to_slice(NSString *s, uint8_t *out_ptr, size_t out_len) {
    if (!s || !out_ptr || out_len == 0) return 0;
    const char *utf8 = [s UTF8String];
    if (!utf8) return 0;
    size_t n = strlen(utf8);
    if (n > out_len) n = out_len;
    memcpy(out_ptr, utf8, n);
    return (uint64_t)n;
}

static inline double u64_bits_to_f64(uint64_t bits) {
    double d;
    memcpy(&d, &bits, sizeof(double));
    return d;
}

static inline float u32_bits_to_f32(uint32_t bits) {
    float f;
    memcpy(&f, &bits, sizeof(float));
    return f;
}

// ============================================================================
// High-Resolution Monotonic Clock & Lifecycle
// ============================================================================

uint64_t wgpu_mtl_now_ns(void) {
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}

void wgpu_mtl_destroy(uint64_t handle) {
    handle_remove(handle);
}

// ============================================================================
// Device, Adapter & Full PrivateCapabilities / CounterSet Inspection
// ============================================================================

uint64_t wgpu_mtl_enumerate_device_count(void) {
    @autoreleasepool {
        NSArray<id<MTLDevice>> *devices = MTLCopyAllDevices();
        return (uint64_t)[devices count];
    }
}

uint64_t wgpu_mtl_create_system_default_device(void) {
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        return handle_insert(dev);
    }
}

uint64_t wgpu_mtl_device_name(uint64_t device_h, uint8_t *out_ptr, size_t out_len) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        if (!dev) return 0;
        return write_ns_string_to_slice(dev.name, out_ptr, out_len);
    }
}

// Populates 24 u64s matching full wgpu-hal 31.0.1 Metal PrivateCapabilities
uint64_t wgpu_mtl_device_info(uint64_t device_h, uint64_t *out_ptr, size_t out_len) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        if (!dev || !out_ptr || out_len < 24) return 0;
        out_ptr[0] = dev.registryID;
        out_ptr[1] = dev.isLowPower ? 1ull : 0ull;
        out_ptr[2] = dev.isHeadless ? 1ull : 0ull;
        out_ptr[3] = dev.hasUnifiedMemory ? 1ull : 0ull;
        out_ptr[4] = (uint64_t)dev.maxBufferLength;
        out_ptr[5] = (uint64_t)dev.recommendedMaxWorkingSetSize;
        out_ptr[6] = dev.isDepth24Stencil8PixelFormatSupported ? 1ull : 0ull;
        MTLSize mtg = dev.maxThreadsPerThreadgroup;
        out_ptr[7] = (uint64_t)mtg.width;
        out_ptr[8] = (uint64_t)mtg.height;
        out_ptr[9] = (uint64_t)mtg.depth;
        uint64_t apple_tier = 0;
        if ([dev supportsFamily:MTLGPUFamilyApple9]) apple_tier = 9;
        else if ([dev supportsFamily:MTLGPUFamilyApple8]) apple_tier = 8;
        else if ([dev supportsFamily:MTLGPUFamilyApple7]) apple_tier = 7;
        else if ([dev supportsFamily:MTLGPUFamilyApple6]) apple_tier = 6;
        else if ([dev supportsFamily:MTLGPUFamilyApple5]) apple_tier = 5;
        else if ([dev supportsFamily:MTLGPUFamilyApple4]) apple_tier = 4;
        else if ([dev supportsFamily:MTLGPUFamilyApple3]) apple_tier = 3;
        out_ptr[10] = apple_tier;
        out_ptr[11] = (uint64_t)dev.readWriteTextureSupport;
        out_ptr[12] = (uint64_t)dev.argumentBuffersSupport; // 0=Tier1, 1=Tier2
        out_ptr[13] = dev.supportsRaytracing ? 1ull : 0ull;
        out_ptr[14] = dev.supports32BitFloatFiltering ? 1ull : 0ull;
        out_ptr[15] = dev.supportsBCTextureCompression ? 1ull : 0ull;
        out_ptr[16] = dev.supportsShaderBarycentricCoordinates ? 1ull : 0ull;
        out_ptr[17] = dev.supportsPullModelInterpolation ? 1ull : 0ull;
        out_ptr[18] = dev.supportsFunctionPointers ? 1ull : 0ull;
        out_ptr[19] = (uint64_t)dev.maxThreadgroupMemoryLength;
        out_ptr[20] = (uint64_t)dev.maxArgumentBufferSamplerCount;
        uint64_t counter_mask = 0;
        if ([dev supportsCounterSampling:MTLCounterSamplingPointAtStageBoundary]) counter_mask |= (1ull << 0);
        if ([dev supportsCounterSampling:MTLCounterSamplingPointAtDrawBoundary]) counter_mask |= (1ull << 1);
        if ([dev supportsCounterSampling:MTLCounterSamplingPointAtDispatchBoundary]) counter_mask |= (1ull << 2);
        if ([dev supportsCounterSampling:MTLCounterSamplingPointAtBlitBoundary]) counter_mask |= (1ull << 3);
        out_ptr[21] = counter_mask;
        out_ptr[22] = (uint64_t)[dev.counterSets count];
        out_ptr[23] = dev.supportsDynamicLibraries ? 1ull : 0ull;
        return 24;
    }
}

uint64_t wgpu_mtl_device_supports_sample_count(uint64_t device_h, uint64_t sample_count) {
    id<MTLDevice> dev = handle_get_fast(device_h);
    if (!dev) return 0;
    return [dev supportsTextureSampleCount:(NSUInteger)sample_count] ? 1ull : 0ull;
}

// ============================================================================
// Command Queue
// ============================================================================

uint64_t wgpu_mtl_create_command_queue(uint64_t device_h) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        if (!dev) return 0;
        id<MTLCommandQueue> q = [dev newCommandQueueWithMaxCommandBufferCount:4096];
        if (!q) {
            q = [dev newCommandQueue];
        }
        return handle_insert(q);
    }
}

// ============================================================================
// Buffer
// ============================================================================

uint64_t wgpu_mtl_create_buffer(
    uint64_t device_h,
    uint64_t size,
    uint64_t resource_options,
    const uint8_t *label_ptr,
    size_t label_len
) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        if (!dev || size == 0) return 0;
        id<MTLBuffer> buf = [dev newBufferWithLength:(NSUInteger)size options:(MTLResourceOptions)resource_options];
        if (!buf) return 0;
        if (label_ptr && label_len > 0) {
            buf.label = ns_string_from_slice(label_ptr, label_len);
        }
        return handle_insert(buf);
    }
}

uint64_t wgpu_mtl_buffer_length(uint64_t buf_h) {
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!buf) return 0;
    return (uint64_t)buf.length;
}

uint64_t wgpu_mtl_buffer_gpu_address(uint64_t buf_h) {
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!buf) return 0;
    return buf.gpuAddress;
}

uint64_t wgpu_mtl_buffer_write(uint64_t buf_h, uint64_t offset, const uint8_t *data_ptr, size_t data_len) {
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!buf || !data_ptr) return 0;
    if (offset + (uint64_t)data_len > (uint64_t)buf.length) return 0;
    void *dst = buf.contents;
    if (!dst) return 0;
    memcpy((uint8_t *)dst + offset, data_ptr, data_len);
    return (uint64_t)data_len;
}

uint64_t wgpu_mtl_buffer_read(uint64_t buf_h, uint64_t offset, uint8_t *out_ptr, size_t out_len) {
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!buf || !out_ptr) return 0;
    if (offset + (uint64_t)out_len > (uint64_t)buf.length) return 0;
    const void *src = buf.contents;
    if (!src) return 0;
    memcpy(out_ptr, (const uint8_t *)src + offset, out_len);
    return (uint64_t)out_len;
}

uint64_t wgpu_mtl_buffer_write_f32(uint64_t buf_h, uint64_t byte_offset, const float *data_ptr, size_t count) {
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!buf || !data_ptr) return 0;
    uint64_t byte_len = (uint64_t)count * sizeof(float);
    if (byte_offset + byte_len > (uint64_t)buf.length) return 0;
    void *dst = buf.contents;
    if (!dst) return 0;
    memcpy((uint8_t *)dst + byte_offset, data_ptr, (size_t)byte_len);
    return (uint64_t)count;
}

uint64_t wgpu_mtl_buffer_read_f32(uint64_t buf_h, uint64_t byte_offset, float *out_ptr, size_t count) {
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!buf || !out_ptr) return 0;
    uint64_t byte_len = (uint64_t)count * sizeof(float);
    if (byte_offset + byte_len > (uint64_t)buf.length) return 0;
    const void *src = buf.contents;
    if (!src) return 0;
    memcpy(out_ptr, (const uint8_t *)src + byte_offset, (size_t)byte_len);
    return (uint64_t)count;
}

uint64_t wgpu_mtl_buffer_write_u32(uint64_t buf_h, uint64_t byte_offset, const uint32_t *data_ptr, size_t count) {
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!buf || !data_ptr) return 0;
    uint64_t byte_len = (uint64_t)count * sizeof(uint32_t);
    if (byte_offset + byte_len > (uint64_t)buf.length) return 0;
    void *dst = buf.contents;
    if (!dst) return 0;
    memcpy((uint8_t *)dst + byte_offset, data_ptr, (size_t)byte_len);
    return (uint64_t)count;
}

uint64_t wgpu_mtl_buffer_read_u32(uint64_t buf_h, uint64_t byte_offset, uint32_t *out_ptr, size_t count) {
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!buf || !out_ptr) return 0;
    uint64_t byte_len = (uint64_t)count * sizeof(uint32_t);
    if (byte_offset + byte_len > (uint64_t)buf.length) return 0;
    const void *src = buf.contents;
    if (!src) return 0;
    memcpy(out_ptr, (const uint8_t *)src + byte_offset, (size_t)byte_len);
    return (uint64_t)count;
}

uint64_t wgpu_mtl_buffer_read_u64(uint64_t buf_h, uint64_t byte_offset, uint64_t *out_ptr, size_t count) {
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!buf || !out_ptr) return 0;
    uint64_t byte_len = (uint64_t)count * sizeof(uint64_t);
    if (byte_offset + byte_len > (uint64_t)buf.length) return 0;
    const void *src = buf.contents;
    if (!src) return 0;
    memcpy(out_ptr, (const uint8_t *)src + byte_offset, (size_t)byte_len);
    return (uint64_t)count;
}

// ============================================================================
// Texture & TextureView (1D/2D/Array/Cube/CubeArray/3D/MSAA + Swizzle Views)
// ============================================================================

uint64_t wgpu_mtl_create_texture(
    uint64_t device_h,
    uint64_t tex_type,
    uint64_t pixel_format,
    uint64_t width,
    uint64_t height,
    uint64_t depth,
    uint64_t array_len,
    uint64_t mip_levels,
    uint64_t sample_count,
    uint64_t usage,
    uint64_t storage_mode,
    const uint8_t *label_ptr,
    size_t label_len
) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        if (!dev || width == 0 || height == 0 || depth == 0) return 0;
        MTLTextureDescriptor *desc = [[MTLTextureDescriptor alloc] init];
        desc.textureType = (MTLTextureType)tex_type;
        desc.pixelFormat = (MTLPixelFormat)pixel_format;
        desc.width = (NSUInteger)width;
        desc.height = (NSUInteger)height;
        desc.depth = (NSUInteger)depth;
        desc.arrayLength = (NSUInteger)(array_len == 0 ? 1 : array_len);
        desc.mipmapLevelCount = (NSUInteger)(mip_levels == 0 ? 1 : mip_levels);
        desc.sampleCount = (NSUInteger)(sample_count == 0 ? 1 : sample_count);
        desc.usage = (MTLTextureUsage)usage;
        desc.storageMode = (MTLStorageMode)storage_mode;
        id<MTLTexture> tex = [dev newTextureWithDescriptor:desc];
        if (!tex) return 0;
        if (label_ptr && label_len > 0) {
            tex.label = ns_string_from_slice(label_ptr, label_len);
        }
        return handle_insert(tex);
    }
}

uint64_t wgpu_mtl_create_texture_view(
    uint64_t tex_h,
    uint64_t pixel_format,
    uint64_t tex_type,
    uint64_t base_mip,
    uint64_t mip_count,
    uint64_t base_slice,
    uint64_t slice_count
) {
    @autoreleasepool {
        id<MTLTexture> tex = handle_get_fast(tex_h);
        if (!tex) return 0;
        id<MTLTexture> view = [tex newTextureViewWithPixelFormat:(MTLPixelFormat)pixel_format
                                                     textureType:(MTLTextureType)tex_type
                                                          levels:NSMakeRange((NSUInteger)base_mip, (NSUInteger)mip_count)
                                                          slices:NSMakeRange((NSUInteger)base_slice, (NSUInteger)slice_count)];
        return handle_insert(view);
    }
}

uint64_t wgpu_mtl_create_texture_view_swizzled(
    uint64_t tex_h,
    uint64_t pixel_format,
    uint64_t tex_type,
    uint64_t base_mip,
    uint64_t mip_count,
    uint64_t base_slice,
    uint64_t slice_count,
    uint64_t swiz_r,
    uint64_t swiz_g,
    uint64_t swiz_b,
    uint64_t swiz_a
) {
    @autoreleasepool {
        id<MTLTexture> tex = handle_get_fast(tex_h);
        if (!tex) return 0;
        MTLTextureSwizzleChannels swiz = MTLTextureSwizzleChannelsMake(
            (MTLTextureSwizzle)swiz_r,
            (MTLTextureSwizzle)swiz_g,
            (MTLTextureSwizzle)swiz_b,
            (MTLTextureSwizzle)swiz_a
        );
        id<MTLTexture> view = [tex newTextureViewWithPixelFormat:(MTLPixelFormat)pixel_format
                                                     textureType:(MTLTextureType)tex_type
                                                          levels:NSMakeRange((NSUInteger)base_mip, (NSUInteger)mip_count)
                                                          slices:NSMakeRange((NSUInteger)base_slice, (NSUInteger)slice_count)
                                                         swizzle:swiz];
        return handle_insert(view);
    }
}

uint64_t wgpu_mtl_texture_replace_region(
    uint64_t tex_h,
    uint64_t x, uint64_t y, uint64_t z,
    uint64_t w, uint64_t h, uint64_t d,
    uint64_t mip,
    uint64_t slice,
    uint64_t bytes_per_row,
    uint64_t bytes_per_image,
    const uint8_t *data_ptr,
    size_t data_len
) {
    (void)data_len;
    __unsafe_unretained id<MTLTexture> tex = handle_get_fast(tex_h);
    if (!tex || !data_ptr) return 0;
    MTLRegion region = MTLRegionMake3D((NSUInteger)x, (NSUInteger)y, (NSUInteger)z,
                                       (NSUInteger)w, (NSUInteger)h, (NSUInteger)d);
    [tex replaceRegion:region
           mipmapLevel:(NSUInteger)mip
                 slice:(NSUInteger)slice
             withBytes:data_ptr
           bytesPerRow:(NSUInteger)bytes_per_row
         bytesPerImage:(NSUInteger)bytes_per_image];
    return 1;
}

uint64_t wgpu_mtl_texture_get_bytes(
    uint64_t tex_h,
    uint64_t x, uint64_t y, uint64_t z,
    uint64_t w, uint64_t h, uint64_t d,
    uint64_t mip,
    uint64_t slice,
    uint64_t bytes_per_row,
    uint64_t bytes_per_image,
    uint8_t *out_ptr,
    size_t out_len
) {
    (void)out_len;
    __unsafe_unretained id<MTLTexture> tex = handle_get_fast(tex_h);
    if (!tex || !out_ptr) return 0;
    MTLRegion region = MTLRegionMake3D((NSUInteger)x, (NSUInteger)y, (NSUInteger)z,
                                       (NSUInteger)w, (NSUInteger)h, (NSUInteger)d);
    [tex getBytes:out_ptr
      bytesPerRow:(NSUInteger)bytes_per_row
    bytesPerImage:(NSUInteger)bytes_per_image
       fromRegion:region
      mipmapLevel:(NSUInteger)mip
            slice:(NSUInteger)slice];
    return 1;
}

uint64_t wgpu_mtl_texture_dims(uint64_t tex_h, uint64_t *out_ptr, size_t out_len) {
    __unsafe_unretained id<MTLTexture> tex = handle_get_fast(tex_h);
    if (!tex || !out_ptr || out_len < 7) return 0;
    out_ptr[0] = (uint64_t)tex.width;
    out_ptr[1] = (uint64_t)tex.height;
    out_ptr[2] = (uint64_t)tex.depth;
    out_ptr[3] = (uint64_t)tex.arrayLength;
    out_ptr[4] = (uint64_t)tex.mipmapLevelCount;
    out_ptr[5] = (uint64_t)tex.pixelFormat;
    out_ptr[6] = (uint64_t)tex.textureType;
    return 7;
}

// ============================================================================
// Sampler
// ============================================================================

uint64_t wgpu_mtl_create_sampler(
    uint64_t device_h,
    uint64_t min_filter,
    uint64_t mag_filter,
    uint64_t mip_filter,
    uint64_t s_addr,
    uint64_t t_addr,
    uint64_t r_addr,
    float lod_min,
    float lod_max,
    uint64_t max_aniso,
    uint64_t compare_fn,
    uint64_t border_color,
    uint64_t normalized_coords,
    uint64_t support_arg_buffers
) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        if (!dev) return 0;
        MTLSamplerDescriptor *desc = [[MTLSamplerDescriptor alloc] init];
        desc.minFilter = (MTLSamplerMinMagFilter)min_filter;
        desc.magFilter = (MTLSamplerMinMagFilter)mag_filter;
        desc.mipFilter = (MTLSamplerMipFilter)mip_filter;
        desc.sAddressMode = (MTLSamplerAddressMode)s_addr;
        desc.tAddressMode = (MTLSamplerAddressMode)t_addr;
        desc.rAddressMode = (MTLSamplerAddressMode)r_addr;
        desc.lodMinClamp = lod_min;
        desc.lodMaxClamp = lod_max;
        desc.maxAnisotropy = (NSUInteger)(max_aniso == 0 ? 1 : max_aniso);
        desc.compareFunction = (MTLCompareFunction)compare_fn;
        desc.borderColor = (MTLSamplerBorderColor)border_color;
        desc.normalizedCoordinates = (normalized_coords != 0);
        desc.supportArgumentBuffers = (support_arg_buffers != 0);
        id<MTLSamplerState> samp = [dev newSamplerStateWithDescriptor:desc];
        return handle_insert(samp);
    }
}

// ============================================================================
// Shader Library, Pipeline Cache (MTLBinaryArchive), ArgumentEncoder & Pipelines
// ============================================================================

uint64_t wgpu_mtl_create_library_from_source(
    uint64_t device_h,
    const uint8_t *src_ptr,
    size_t src_len,
    uint8_t *err_ptr,
    size_t err_len
) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        if (!dev || !src_ptr || src_len == 0) return 0;
        NSString *source = ns_string_from_slice(src_ptr, src_len);
        MTLCompileOptions *opts = [[MTLCompileOptions alloc] init];
        NSError *error = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:source options:opts error:&error];
        if (!lib) {
            if (error && err_ptr && err_len > 0) {
                write_ns_string_to_slice(error.localizedDescription, err_ptr, err_len);
            }
            return 0;
        }
        return handle_insert(lib);
    }
}

uint64_t wgpu_mtl_library_has_function(uint64_t lib_h, const uint8_t *name_ptr, size_t name_len) {
    @autoreleasepool {
        id<MTLLibrary> lib = handle_get_fast(lib_h);
        if (!lib || !name_ptr || name_len == 0) return 0;
        id<MTLFunction> fn = [lib newFunctionWithName:ns_string_from_slice(name_ptr, name_len)];
        return fn ? 1ull : 0ull;
    }
}

// --- MTLBinaryArchive (Pipeline Cache) ---

uint64_t wgpu_mtl_create_binary_archive(uint64_t device_h, uint8_t *err_ptr, size_t err_len) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        if (!dev) return 0;
        MTLBinaryArchiveDescriptor *desc = [[MTLBinaryArchiveDescriptor alloc] init];
        desc.url = nil;
        NSError *error = nil;
        id<MTLBinaryArchive> archive = [dev newBinaryArchiveWithDescriptor:desc error:&error];
        if (!archive) {
            if (error && err_ptr && err_len > 0) {
                write_ns_string_to_slice(error.localizedDescription, err_ptr, err_len);
            }
            return 0;
        }
        return handle_insert(archive);
    }
}

uint64_t wgpu_mtl_binary_archive_add_compute(
    uint64_t archive_h,
    uint64_t lib_h,
    const uint8_t *entry_ptr,
    size_t entry_len,
    uint8_t *err_ptr,
    size_t err_len
) {
    @autoreleasepool {
        id<MTLBinaryArchive> archive = handle_get_fast(archive_h);
        id<MTLLibrary> lib = handle_get_fast(lib_h);
        if (!archive || !lib || !entry_ptr || entry_len == 0) return 0;
        id<MTLFunction> fn = [lib newFunctionWithName:ns_string_from_slice(entry_ptr, entry_len)];
        if (!fn) return 0;
        MTLComputePipelineDescriptor *desc = [[MTLComputePipelineDescriptor alloc] init];
        desc.computeFunction = fn;
        NSError *error = nil;
        BOOL ok = [archive addComputePipelineFunctionsWithDescriptor:desc error:&error];
        if (!ok) {
            if (error && err_ptr && err_len > 0) {
                write_ns_string_to_slice(error.localizedDescription, err_ptr, err_len);
            }
            return 0;
        }
        return 1;
    }
}

// Serializes the binary archive to a temporary file and returns its byte size (then removes temp file).
uint64_t wgpu_mtl_binary_archive_serialized_size(uint64_t archive_h) {
    @autoreleasepool {
        id<MTLBinaryArchive> archive = handle_get_fast(archive_h);
        if (!archive) return 0;
        NSString *tmp = [NSTemporaryDirectory() stringByAppendingPathComponent:
                         [NSString stringWithFormat:@"wgpu_blood_mtl_%@.metallib", [[NSUUID UUID] UUIDString]]];
        NSURL *url = [NSURL fileURLWithPath:tmp];
        NSError *error = nil;
        BOOL ok = [archive serializeToURL:url error:&error];
        if (!ok) return 0;
        NSDictionary *attrs = [[NSFileManager defaultManager] attributesOfItemAtPath:tmp error:nil];
        uint64_t sz = [attrs fileSize];
        [[NSFileManager defaultManager] removeItemAtPath:tmp error:nil];
        return sz;
    }
}

// --- MTLArgumentEncoder (Tier 2 Argument Buffers / Bind Groups) ---

uint64_t wgpu_mtl_create_argument_encoder(
    uint64_t lib_h,
    const uint8_t *fn_ptr,
    size_t fn_len,
    uint64_t buffer_index,
    uint64_t *out_encoded_len,
    size_t out_len
) {
    @autoreleasepool {
        id<MTLLibrary> lib = handle_get_fast(lib_h);
        if (!lib || !fn_ptr || fn_len == 0) return 0;
        id<MTLFunction> fn = [lib newFunctionWithName:ns_string_from_slice(fn_ptr, fn_len)];
        if (!fn) return 0;
        id<MTLArgumentEncoder> enc = [fn newArgumentEncoderWithBufferIndex:(NSUInteger)buffer_index];
        if (!enc) return 0;
        if (out_encoded_len && out_len >= 2) {
            out_encoded_len[0] = (uint64_t)enc.encodedLength;
            out_encoded_len[1] = (uint64_t)enc.alignment;
        }
        return handle_insert(enc);
    }
}

void wgpu_mtl_arg_encoder_set_destination(uint64_t arg_enc_h, uint64_t buf_h, uint64_t offset) {
    __unsafe_unretained id<MTLArgumentEncoder> enc = handle_get_fast(arg_enc_h);
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!enc || !buf) return;
    [enc setArgumentBuffer:buf offset:(NSUInteger)offset];
}

void wgpu_mtl_arg_encoder_set_buffer(uint64_t arg_enc_h, uint64_t buf_h, uint64_t offset, uint64_t id_idx) {
    __unsafe_unretained id<MTLArgumentEncoder> enc = handle_get_fast(arg_enc_h);
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!enc) return;
    [enc setBuffer:buf offset:(NSUInteger)offset atIndex:(NSUInteger)id_idx];
}

void wgpu_mtl_arg_encoder_set_texture(uint64_t arg_enc_h, uint64_t tex_h, uint64_t id_idx) {
    __unsafe_unretained id<MTLArgumentEncoder> enc = handle_get_fast(arg_enc_h);
    __unsafe_unretained id<MTLTexture> tex = handle_get_fast(tex_h);
    if (!enc) return;
    [enc setTexture:tex atIndex:(NSUInteger)id_idx];
}

void wgpu_mtl_arg_encoder_set_sampler(uint64_t arg_enc_h, uint64_t samp_h, uint64_t id_idx) {
    __unsafe_unretained id<MTLArgumentEncoder> enc = handle_get_fast(arg_enc_h);
    __unsafe_unretained id<MTLSamplerState> samp = handle_get_fast(samp_h);
    if (!enc) return;
    [enc setSamplerState:samp atIndex:(NSUInteger)id_idx];
}

uint64_t wgpu_mtl_arg_encoder_set_bytes(uint64_t arg_enc_h, const uint8_t *data_ptr, size_t data_len, uint64_t id_idx) {
    __unsafe_unretained id<MTLArgumentEncoder> enc = handle_get_fast(arg_enc_h);
    if (!enc || !data_ptr || data_len == 0) return 0;
    void *dst = [enc constantDataAtIndex:(NSUInteger)id_idx];
    if (!dst) return 0;
    memcpy(dst, data_ptr, data_len);
    return (uint64_t)data_len;
}

void wgpu_mtl_arg_encoder_set_icb(uint64_t arg_enc_h, uint64_t icb_h, uint64_t id_idx) {
    __unsafe_unretained id<MTLArgumentEncoder> enc = handle_get_fast(arg_enc_h);
    __unsafe_unretained id<MTLIndirectCommandBuffer> icb = handle_get_fast(icb_h);
    if (!enc || !icb) return;
    [enc setIndirectCommandBuffer:icb atIndex:(NSUInteger)id_idx];
}

// Fast shared-memory indirect draw array filler for GPU-driven ICB lowering
uint64_t wgpu_mtl_buffer_fill_indirect_draws(
    uint64_t buf_h,
    uint64_t draw_count,
    uint32_t vertex_count,
    uint32_t instance_count,
    uint32_t vertex_start
) {
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!buf) return 0;
    uint64_t needed = draw_count * sizeof(MTLDrawPrimitivesIndirectArguments);
    if (needed > (uint64_t)buf.length) return 0;
    MTLDrawPrimitivesIndirectArguments *dst = (MTLDrawPrimitivesIndirectArguments *)buf.contents;
    if (!dst) return 0;
    for (uint64_t i = 0; i < draw_count; i++) {
        dst[i].vertexCount = vertex_count;
        dst[i].instanceCount = instance_count;
        dst[i].vertexStart = vertex_start;
        dst[i].baseInstance = (uint32_t)(i & 255u);
    }
    return draw_count;
}

// --- Compute & Render Pipelines ---

uint64_t wgpu_mtl_create_compute_pipeline(
    uint64_t device_h,
    uint64_t lib_h,
    const uint8_t *entry_ptr,
    size_t entry_len,
    uint64_t archive_h,
    uint8_t *err_ptr,
    size_t err_len
) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        id<MTLLibrary> lib = handle_get_fast(lib_h);
        if (!dev || !lib || !entry_ptr || entry_len == 0) return 0;
        id<MTLFunction> fn = [lib newFunctionWithName:ns_string_from_slice(entry_ptr, entry_len)];
        if (!fn) {
            if (err_ptr && err_len > 0) {
                write_ns_string_to_slice(@"compute entry point not found", err_ptr, err_len);
            }
            return 0;
        }
        NSError *error = nil;
        id<MTLComputePipelineState> pso = nil;
        if (archive_h != 0) {
            id<MTLBinaryArchive> archive = handle_get_fast(archive_h);
            MTLComputePipelineDescriptor *desc = [[MTLComputePipelineDescriptor alloc] init];
            desc.computeFunction = fn;
            if (archive) {
                desc.binaryArchives = @[archive];
            }
            pso = [dev newComputePipelineStateWithDescriptor:desc
                                                     options:MTLPipelineOptionNone
                                                  reflection:nil
                                                       error:&error];
        } else {
            pso = [dev newComputePipelineStateWithFunction:fn error:&error];
        }
        if (!pso) {
            if (error && err_ptr && err_len > 0) {
                write_ns_string_to_slice(error.localizedDescription, err_ptr, err_len);
            }
            return 0;
        }
        return handle_insert(pso);
    }
}

uint64_t wgpu_mtl_compute_pipeline_info(uint64_t pso_h, uint64_t *out_ptr, size_t out_len) {
    __unsafe_unretained id<MTLComputePipelineState> pso = handle_get_fast(pso_h);
    if (!pso || !out_ptr || out_len < 2) return 0;
    out_ptr[0] = (uint64_t)pso.maxTotalThreadsPerThreadgroup;
    out_ptr[1] = (uint64_t)pso.threadExecutionWidth;
    return 2;
}

uint64_t wgpu_mtl_create_depth_stencil_state(
    uint64_t device_h,
    uint64_t depth_compare,
    uint64_t depth_write_enabled,
    uint64_t stencil_enabled,
    uint64_t front_compare,
    uint64_t front_fail,
    uint64_t front_depth_fail,
    uint64_t front_pass,
    uint64_t back_compare,
    uint64_t back_fail,
    uint64_t back_depth_fail,
    uint64_t back_pass,
    uint32_t read_mask,
    uint32_t write_mask
) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        if (!dev) return 0;
        MTLDepthStencilDescriptor *desc = [[MTLDepthStencilDescriptor alloc] init];
        desc.depthCompareFunction = (MTLCompareFunction)depth_compare;
        desc.depthWriteEnabled = (depth_write_enabled != 0);
        if (stencil_enabled != 0) {
            MTLStencilDescriptor *front = [[MTLStencilDescriptor alloc] init];
            front.stencilCompareFunction = (MTLCompareFunction)front_compare;
            front.stencilFailureOperation = (MTLStencilOperation)front_fail;
            front.depthFailureOperation = (MTLStencilOperation)front_depth_fail;
            front.depthStencilPassOperation = (MTLStencilOperation)front_pass;
            front.readMask = read_mask;
            front.writeMask = write_mask;
            desc.frontFaceStencil = front;

            MTLStencilDescriptor *back = [[MTLStencilDescriptor alloc] init];
            back.stencilCompareFunction = (MTLCompareFunction)back_compare;
            back.stencilFailureOperation = (MTLStencilOperation)back_fail;
            back.depthFailureOperation = (MTLStencilOperation)back_depth_fail;
            back.depthStencilPassOperation = (MTLStencilOperation)back_pass;
            back.readMask = read_mask;
            back.writeMask = write_mask;
            desc.backFaceStencil = back;
        }
        id<MTLDepthStencilState> dss = [dev newDepthStencilStateWithDescriptor:desc];
        return handle_insert(dss);
    }
}

uint64_t wgpu_mtl_create_render_pipeline(
    uint64_t device_h,
    uint64_t vs_lib_h,
    const uint8_t *vs_entry_ptr,
    size_t vs_entry_len,
    uint64_t fs_lib_h,
    const uint8_t *fs_entry_ptr,
    size_t fs_entry_len,
    const uint64_t *color_targets_ptr,
    size_t color_targets_u64s,
    uint64_t depth_format,
    uint64_t stencil_format,
    uint64_t sample_count,
    uint64_t alpha_to_coverage,
    uint64_t topology_class,
    const uint64_t *vertex_attrs_ptr,
    size_t vertex_attrs_u64s,
    const uint64_t *vertex_layouts_ptr,
    size_t vertex_layouts_u64s,
    uint64_t support_icb,
    uint64_t archive_h,
    uint8_t *err_ptr,
    size_t err_len
) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        id<MTLLibrary> vs_lib = handle_get_fast(vs_lib_h);
        if (!dev || !vs_lib || !vs_entry_ptr || vs_entry_len == 0) return 0;

        id<MTLFunction> vs_fn = [vs_lib newFunctionWithName:ns_string_from_slice(vs_entry_ptr, vs_entry_len)];
        if (!vs_fn) {
            if (err_ptr && err_len > 0) {
                write_ns_string_to_slice(@"vertex entry point not found", err_ptr, err_len);
            }
            return 0;
        }

        MTLRenderPipelineDescriptor *desc = [[MTLRenderPipelineDescriptor alloc] init];
        desc.vertexFunction = vs_fn;
        desc.supportIndirectCommandBuffers = (support_icb != 0);

        if (fs_lib_h != 0 && fs_entry_ptr && fs_entry_len > 0) {
            id<MTLLibrary> fs_lib = handle_get_fast(fs_lib_h);
            if (!fs_lib) return 0;
            id<MTLFunction> fs_fn = [fs_lib newFunctionWithName:ns_string_from_slice(fs_entry_ptr, fs_entry_len)];
            if (!fs_fn) {
                if (err_ptr && err_len > 0) {
                    write_ns_string_to_slice(@"fragment entry point not found", err_ptr, err_len);
                }
                return 0;
            }
            desc.fragmentFunction = fs_fn;
        }

        size_t color_count = color_targets_u64s / 9;
        for (size_t i = 0; i < color_count && i < 8; i++) {
            const uint64_t *c = color_targets_ptr + i * 9;
            MTLRenderPipelineColorAttachmentDescriptor *att = desc.colorAttachments[i];
            att.pixelFormat = (MTLPixelFormat)c[0];
            att.writeMask = (MTLColorWriteMask)c[1];
            att.blendingEnabled = (c[2] != 0);
            if (c[2] != 0) {
                att.rgbBlendOperation = (MTLBlendOperation)c[3];
                att.sourceRGBBlendFactor = (MTLBlendFactor)c[4];
                att.destinationRGBBlendFactor = (MTLBlendFactor)c[5];
                att.alphaBlendOperation = (MTLBlendOperation)c[6];
                att.sourceAlphaBlendFactor = (MTLBlendFactor)c[7];
                att.destinationAlphaBlendFactor = (MTLBlendFactor)c[8];
            }
        }

        desc.depthAttachmentPixelFormat = (MTLPixelFormat)depth_format;
        desc.stencilAttachmentPixelFormat = (MTLPixelFormat)stencil_format;
        desc.rasterSampleCount = (NSUInteger)(sample_count == 0 ? 1 : sample_count);
        desc.alphaToCoverageEnabled = (alpha_to_coverage != 0);
        if (topology_class != 0) {
            desc.inputPrimitiveTopology = (MTLPrimitiveTopologyClass)topology_class;
        }

        size_t attr_count = vertex_attrs_u64s / 4;
        size_t layout_count = vertex_layouts_u64s / 4;
        if (attr_count > 0 || layout_count > 0) {
            MTLVertexDescriptor *vdesc = [MTLVertexDescriptor vertexDescriptor];
            for (size_t i = 0; i < attr_count; i++) {
                const uint64_t *a = vertex_attrs_ptr + i * 4;
                NSUInteger loc = (NSUInteger)a[0];
                vdesc.attributes[loc].format = (MTLVertexFormat)a[1];
                vdesc.attributes[loc].offset = (NSUInteger)a[2];
                vdesc.attributes[loc].bufferIndex = (NSUInteger)a[3];
            }
            for (size_t i = 0; i < layout_count; i++) {
                const uint64_t *l = vertex_layouts_ptr + i * 4;
                NSUInteger bidx = (NSUInteger)l[0];
                vdesc.layouts[bidx].stride = (NSUInteger)l[1];
                vdesc.layouts[bidx].stepFunction = (MTLVertexStepFunction)l[2];
                vdesc.layouts[bidx].stepRate = (NSUInteger)(l[3] == 0 ? 1 : l[3]);
            }
            desc.vertexDescriptor = vdesc;
        }

        if (archive_h != 0) {
            id<MTLBinaryArchive> archive = handle_get_fast(archive_h);
            if (archive) {
                desc.binaryArchives = @[archive];
            }
        }

        NSError *error = nil;
        id<MTLRenderPipelineState> pso = [dev newRenderPipelineStateWithDescriptor:desc error:&error];
        if (!pso) {
            if (error && err_ptr && err_len > 0) {
                write_ns_string_to_slice(error.localizedDescription, err_ptr, err_len);
            }
            return 0;
        }
        return handle_insert(pso);
    }
}

// ============================================================================
// Indirect Command Buffer (`MTLIndirectCommandBuffer` — wgpu-hal icb.rs parity)
// ============================================================================

uint64_t wgpu_mtl_create_icb(
    uint64_t device_h,
    uint64_t max_commands,
    uint64_t command_types,
    uint64_t inherit_pipeline,
    uint64_t inherit_buffers,
    uint64_t max_vertex_binds,
    uint64_t max_fragment_binds
) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        if (!dev || max_commands == 0) return 0;
        MTLIndirectCommandBufferDescriptor *desc = [[MTLIndirectCommandBufferDescriptor alloc] init];
        desc.commandTypes = (MTLIndirectCommandType)command_types;
        desc.inheritPipelineState = (inherit_pipeline != 0);
        desc.inheritBuffers = (inherit_buffers != 0);
        desc.maxVertexBufferBindCount = (NSUInteger)max_vertex_binds;
        desc.maxFragmentBufferBindCount = (NSUInteger)max_fragment_binds;
        id<MTLIndirectCommandBuffer> icb =
            [dev newIndirectCommandBufferWithDescriptor:desc
                                        maxCommandCount:(NSUInteger)max_commands
                                                options:MTLResourceStorageModeShared];
        return handle_insert(icb);
    }
}

void wgpu_mtl_icb_encode_draw(
    uint64_t icb_h,
    uint64_t cmd_index,
    uint64_t prim_type,
    uint64_t vertex_start,
    uint64_t vertex_count,
    uint64_t instance_count,
    uint64_t base_instance
) {
    @autoreleasepool {
        __unsafe_unretained id<MTLIndirectCommandBuffer> icb = handle_get_fast(icb_h);
        if (!icb) return;
        id<MTLIndirectRenderCommand> cmd = [icb indirectRenderCommandAtIndex:(NSUInteger)cmd_index];
        [cmd drawPrimitives:(MTLPrimitiveType)prim_type
                vertexStart:(NSUInteger)vertex_start
                vertexCount:(NSUInteger)vertex_count
              instanceCount:(NSUInteger)instance_count
               baseInstance:(NSUInteger)base_instance];
    }
}

void wgpu_mtl_icb_encode_draw_range(
    uint64_t icb_h,
    uint64_t start_index,
    uint64_t count,
    uint64_t prim_type,
    uint64_t vertex_start,
    uint64_t vertex_count,
    uint64_t instance_count
) {
    @autoreleasepool {
        __unsafe_unretained id<MTLIndirectCommandBuffer> icb = handle_get_fast(icb_h);
        if (!icb) return;
        for (uint64_t i = 0; i < count; i++) {
            id<MTLIndirectRenderCommand> cmd = [icb indirectRenderCommandAtIndex:(NSUInteger)(start_index + i)];
            [cmd drawPrimitives:(MTLPrimitiveType)prim_type
                    vertexStart:(NSUInteger)vertex_start
                    vertexCount:(NSUInteger)vertex_count
                  instanceCount:(NSUInteger)instance_count
                   baseInstance:(NSUInteger)(i & 255ull)];
        }
    }
}

typedef id<MTLIndirectRenderCommand> (*IcbAtIndexIMP)(id, SEL, NSUInteger);
typedef void (*IcbDrawPrimIMP)(id, SEL, MTLPrimitiveType, NSUInteger, NSUInteger, NSUInteger, NSUInteger);

uint64_t wgpu_mtl_icb_encode_draw_range_parallel(
    uint64_t icb_h,
    uint64_t start_index,
    uint64_t count,
    uint64_t prim_type,
    uint64_t vertex_start,
    uint64_t vertex_count,
    uint64_t instance_count,
    uint64_t thread_count
) {
    @autoreleasepool {
        id<MTLIndirectCommandBuffer> icb = handle_get_fast(icb_h);
        if (!icb || count == 0) return 0;
        uint64_t workers = (thread_count == 0) ? 12 : thread_count;
        if (workers > 16) workers = 16;
        if (workers > count) workers = count;

        SEL sel_at = @selector(indirectRenderCommandAtIndex:);
        SEL sel_draw = @selector(drawPrimitives:vertexStart:vertexCount:instanceCount:baseInstance:);
        IcbAtIndexIMP fn_at = (IcbAtIndexIMP)[(NSObject *)icb methodForSelector:sel_at];
        id<MTLIndirectRenderCommand> probe = fn_at(icb, sel_at, (NSUInteger)start_index);
        if (!probe) return 0;
        IcbDrawPrimIMP fn_draw = (IcbDrawPrimIMP)[(NSObject *)probe methodForSelector:sel_draw];

        uint64_t per_worker = (count + workers - 1) / workers;
        dispatch_apply((size_t)workers, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^(size_t t) {
            @autoreleasepool {
                uint64_t s = (uint64_t)t * per_worker;
                uint64_t e = s + per_worker;
                if (e > count) e = count;
                for (uint64_t i = s; i < e; i++) {
                    id<MTLIndirectRenderCommand> cmd = fn_at(icb, sel_at, (NSUInteger)(start_index + i));
                    fn_draw(cmd, sel_draw, (MTLPrimitiveType)prim_type,
                            (NSUInteger)vertex_start, (NSUInteger)vertex_count,
                            (NSUInteger)instance_count, (NSUInteger)(i & 255ull));
                }
            }
        });
        return count;
    }
}

void wgpu_mtl_icb_encode_draw_indexed(
    uint64_t icb_h,
    uint64_t cmd_index,
    uint64_t prim_type,
    uint64_t index_count,
    uint64_t index_type,
    uint64_t index_buf_h,
    uint64_t index_off,
    uint64_t instance_count,
    int64_t base_vertex,
    uint64_t base_instance
) {
    @autoreleasepool {
        __unsafe_unretained id<MTLIndirectCommandBuffer> icb = handle_get_fast(icb_h);
        __unsafe_unretained id<MTLBuffer> ibuf = handle_get_fast(index_buf_h);
        if (!icb || !ibuf) return;
        id<MTLIndirectRenderCommand> cmd = [icb indirectRenderCommandAtIndex:(NSUInteger)cmd_index];
        [cmd drawIndexedPrimitives:(MTLPrimitiveType)prim_type
                        indexCount:(NSUInteger)index_count
                         indexType:(MTLIndexType)index_type
                       indexBuffer:ibuf
                 indexBufferOffset:(NSUInteger)index_off
                     instanceCount:(NSUInteger)instance_count
                        baseVertex:(NSInteger)base_vertex
                      baseInstance:(NSUInteger)base_instance];
    }
}

void wgpu_mtl_icb_reset(uint64_t icb_h, uint64_t start, uint64_t count) {
    __unsafe_unretained id<MTLIndirectCommandBuffer> icb = handle_get_fast(icb_h);
    if (!icb) return;
    [icb resetWithRange:NSMakeRange((NSUInteger)start, (NSUInteger)count)];
}

// ============================================================================
// QuerySet (Timestamp MTLCounterSampleBuffer & Occlusion MTLBuffer)
// ============================================================================

uint64_t wgpu_mtl_create_timestamp_query_set(
    uint64_t device_h,
    uint64_t count,
    const uint8_t *label_ptr,
    size_t label_len,
    uint8_t *err_ptr,
    size_t err_len
) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        if (!dev || count == 0) return 0;
        id<MTLCounterSet> ts_set = nil;
        for (id<MTLCounterSet> cs in dev.counterSets) {
            if ([cs.name isEqualToString:MTLCommonCounterSetTimestamp]) {
                ts_set = cs;
                break;
            }
        }
        if (!ts_set) {
            if (err_ptr && err_len > 0) {
                write_ns_string_to_slice(@"MTLCommonCounterSetTimestamp not supported", err_ptr, err_len);
            }
            return 0;
        }
        MTLCounterSampleBufferDescriptor *desc = [[MTLCounterSampleBufferDescriptor alloc] init];
        desc.counterSet = ts_set;
        desc.storageMode = MTLStorageModeShared;
        desc.sampleCount = (NSUInteger)count;
        if (label_ptr && label_len > 0) {
            desc.label = ns_string_from_slice(label_ptr, label_len);
        }
        NSError *error = nil;
        id<MTLCounterSampleBuffer> csb = [dev newCounterSampleBufferWithDescriptor:desc error:&error];
        if (!csb) {
            if (error && err_ptr && err_len > 0) {
                write_ns_string_to_slice(error.localizedDescription, err_ptr, err_len);
            }
            return 0;
        }
        return handle_insert(csb);
    }
}

uint64_t wgpu_mtl_resolve_timestamp_queries_cpu(
    uint64_t csb_h,
    uint64_t start,
    uint64_t count,
    uint64_t *out_ptr,
    size_t out_len
) {
    @autoreleasepool {
        id<MTLCounterSampleBuffer> csb = handle_get_fast(csb_h);
        if (!csb || !out_ptr || count == 0 || out_len < count) return 0;
        NSData *data = [csb resolveCounterRange:NSMakeRange((NSUInteger)start, (NSUInteger)count)];
        if (!data) return 0;
        size_t expected = (size_t)count * sizeof(uint64_t);
        size_t avail = [data length];
        if (avail < expected) expected = avail;
        memcpy(out_ptr, [data bytes], expected);
        return (uint64_t)(expected / sizeof(uint64_t));
    }
}

// ============================================================================
// Command Buffer, Intra-Queue MTLFence & Cross-Queue MTLSharedEvent
// ============================================================================

uint64_t wgpu_mtl_create_command_buffer(uint64_t queue_h, uint64_t unretained) {
    @autoreleasepool {
        __unsafe_unretained id<MTLCommandQueue> q = handle_get_fast(queue_h);
        if (!q) return 0;
        id<MTLCommandBuffer> cb = (unretained != 0)
            ? [q commandBufferWithUnretainedReferences]
            : [q commandBuffer];
        return handle_insert(cb);
    }
}

void wgpu_mtl_command_buffer_commit(uint64_t cb_h) {
    __unsafe_unretained id<MTLCommandBuffer> cb = handle_get_fast(cb_h);
    if (!cb) return;
    [cb commit];
}

uint64_t wgpu_mtl_command_buffer_wait_completed(uint64_t cb_h) {
    __unsafe_unretained id<MTLCommandBuffer> cb = handle_get_fast(cb_h);
    if (!cb) return 0;
    [cb waitUntilCompleted];
    return (uint64_t)cb.status;
}

uint64_t wgpu_mtl_command_buffer_gpu_time_ns(uint64_t cb_h) {
    __unsafe_unretained id<MTLCommandBuffer> cb = handle_get_fast(cb_h);
    if (!cb) return 0;
    CFTimeInterval start = cb.GPUStartTime;
    CFTimeInterval end = cb.GPUEndTime;
    if (end <= start || start <= 0.0) return 0;
    return (uint64_t)((end - start) * 1e9);
}

void wgpu_mtl_command_buffer_encode_signal_event(uint64_t cb_h, uint64_t ev_h, uint64_t value) {
    __unsafe_unretained id<MTLCommandBuffer> cb = handle_get_fast(cb_h);
    __unsafe_unretained id<MTLSharedEvent> ev = handle_get_fast(ev_h);
    if (!cb || !ev) return;
    [cb encodeSignalEvent:ev value:value];
}

void wgpu_mtl_command_buffer_encode_wait_event(uint64_t cb_h, uint64_t ev_h, uint64_t value) {
    __unsafe_unretained id<MTLCommandBuffer> cb = handle_get_fast(cb_h);
    __unsafe_unretained id<MTLSharedEvent> ev = handle_get_fast(ev_h);
    if (!cb || !ev) return;
    [cb encodeWaitForEvent:ev value:value];
}

void wgpu_mtl_command_buffer_present_drawable(uint64_t cb_h, uint64_t drawable_h) {
    __unsafe_unretained id<MTLCommandBuffer> cb = handle_get_fast(cb_h);
    __unsafe_unretained id<MTLDrawable> dr = handle_get_fast(drawable_h);
    if (!cb || !dr) return;
    [cb presentDrawable:dr];
}

// Intra-queue MTLFence
uint64_t wgpu_mtl_create_gpu_fence(uint64_t device_h) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        if (!dev) return 0;
        id<MTLFence> fence = [dev newFence];
        return handle_insert(fence);
    }
}

// ============================================================================
// Blit Command Encoder (with Stage-Boundary Timestamp Sampling & Counter Resolve)
// ============================================================================

uint64_t wgpu_mtl_begin_blit_encoder(uint64_t cb_h, uint64_t ts_csb_h, uint64_t start_sample, uint64_t end_sample) {
    @autoreleasepool {
        __unsafe_unretained id<MTLCommandBuffer> cb = handle_get_fast(cb_h);
        if (!cb) return 0;
        id<MTLBlitCommandEncoder> enc = nil;
        if (ts_csb_h != 0) {
            id<MTLCounterSampleBuffer> csb = handle_get_fast(ts_csb_h);
            MTLBlitPassDescriptor *desc = [MTLBlitPassDescriptor blitPassDescriptor];
            if (csb) {
                desc.sampleBufferAttachments[0].sampleBuffer = csb;
                desc.sampleBufferAttachments[0].startOfEncoderSampleIndex =
                    (start_sample == UINT64_MAX) ? MTLCounterDontSample : (NSUInteger)start_sample;
                desc.sampleBufferAttachments[0].endOfEncoderSampleIndex =
                    (end_sample == UINT64_MAX) ? MTLCounterDontSample : (NSUInteger)end_sample;
            }
            enc = [cb blitCommandEncoderWithDescriptor:desc];
        } else {
            enc = [cb blitCommandEncoder];
        }
        return handle_insert(enc);
    }
}

void wgpu_mtl_blit_copy_buffer_to_buffer(
    uint64_t enc_h, uint64_t src_h, uint64_t src_off, uint64_t dst_h, uint64_t dst_off, uint64_t size
) {
    __unsafe_unretained id<MTLBlitCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLBuffer> src = handle_get_fast(src_h);
    __unsafe_unretained id<MTLBuffer> dst = handle_get_fast(dst_h);
    if (!enc || !src || !dst || size == 0) return;
    [enc copyFromBuffer:src sourceOffset:(NSUInteger)src_off toBuffer:dst destinationOffset:(NSUInteger)dst_off size:(NSUInteger)size];
}

void wgpu_mtl_blit_copy_buffer_to_texture(
    uint64_t enc_h,
    uint64_t src_buf_h, uint64_t src_off, uint64_t src_bpr, uint64_t src_bpi,
    uint64_t w, uint64_t h, uint64_t d,
    uint64_t dst_tex_h, uint64_t dst_slice, uint64_t dst_mip,
    uint64_t dst_x, uint64_t dst_y, uint64_t dst_z,
    uint64_t blit_opts
) {
    __unsafe_unretained id<MTLBlitCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLBuffer> src = handle_get_fast(src_buf_h);
    __unsafe_unretained id<MTLTexture> dst = handle_get_fast(dst_tex_h);
    if (!enc || !src || !dst) return;
    [enc copyFromBuffer:src
           sourceOffset:(NSUInteger)src_off
      sourceBytesPerRow:(NSUInteger)src_bpr
    sourceBytesPerImage:(NSUInteger)src_bpi
             sourceSize:MTLSizeMake((NSUInteger)w, (NSUInteger)h, (NSUInteger)d)
              toTexture:dst
       destinationSlice:(NSUInteger)dst_slice
       destinationLevel:(NSUInteger)dst_mip
      destinationOrigin:MTLOriginMake((NSUInteger)dst_x, (NSUInteger)dst_y, (NSUInteger)dst_z)
                options:(MTLBlitOption)blit_opts];
}

void wgpu_mtl_blit_copy_texture_to_buffer(
    uint64_t enc_h,
    uint64_t src_tex_h, uint64_t src_slice, uint64_t src_mip,
    uint64_t src_x, uint64_t src_y, uint64_t src_z,
    uint64_t w, uint64_t h, uint64_t d,
    uint64_t dst_buf_h, uint64_t dst_off, uint64_t dst_bpr, uint64_t dst_bpi,
    uint64_t blit_opts
) {
    __unsafe_unretained id<MTLBlitCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLTexture> src = handle_get_fast(src_tex_h);
    __unsafe_unretained id<MTLBuffer> dst = handle_get_fast(dst_buf_h);
    if (!enc || !src || !dst) return;
    [enc copyFromTexture:src
             sourceSlice:(NSUInteger)src_slice
             sourceLevel:(NSUInteger)src_mip
            sourceOrigin:MTLOriginMake((NSUInteger)src_x, (NSUInteger)src_y, (NSUInteger)src_z)
              sourceSize:MTLSizeMake((NSUInteger)w, (NSUInteger)h, (NSUInteger)d)
                toBuffer:dst
       destinationOffset:(NSUInteger)dst_off
  destinationBytesPerRow:(NSUInteger)dst_bpr
destinationBytesPerImage:(NSUInteger)dst_bpi
                 options:(MTLBlitOption)blit_opts];
}

void wgpu_mtl_blit_copy_texture_to_texture(
    uint64_t enc_h,
    uint64_t src_tex_h, uint64_t src_slice, uint64_t src_mip,
    uint64_t src_x, uint64_t src_y, uint64_t src_z,
    uint64_t w, uint64_t h, uint64_t d,
    uint64_t dst_tex_h, uint64_t dst_slice, uint64_t dst_mip,
    uint64_t dst_x, uint64_t dst_y, uint64_t dst_z
) {
    __unsafe_unretained id<MTLBlitCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLTexture> src = handle_get_fast(src_tex_h);
    __unsafe_unretained id<MTLTexture> dst = handle_get_fast(dst_tex_h);
    if (!enc || !src || !dst) return;
    [enc copyFromTexture:src
             sourceSlice:(NSUInteger)src_slice
             sourceLevel:(NSUInteger)src_mip
            sourceOrigin:MTLOriginMake((NSUInteger)src_x, (NSUInteger)src_y, (NSUInteger)src_z)
              sourceSize:MTLSizeMake((NSUInteger)w, (NSUInteger)h, (NSUInteger)d)
               toTexture:dst
        destinationSlice:(NSUInteger)dst_slice
        destinationLevel:(NSUInteger)dst_mip
       destinationOrigin:MTLOriginMake((NSUInteger)dst_x, (NSUInteger)dst_y, (NSUInteger)dst_z)];
}

void wgpu_mtl_blit_fill_buffer(uint64_t enc_h, uint64_t buf_h, uint64_t offset, uint64_t length, uint8_t value) {
    __unsafe_unretained id<MTLBlitCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!enc || !buf || length == 0) return;
    [enc fillBuffer:buf range:NSMakeRange((NSUInteger)offset, (NSUInteger)length) value:value];
}

void wgpu_mtl_blit_generate_mipmaps(uint64_t enc_h, uint64_t tex_h) {
    __unsafe_unretained id<MTLBlitCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLTexture> tex = handle_get_fast(tex_h);
    if (!enc || !tex) return;
    [enc generateMipmapsForTexture:tex];
}

void wgpu_mtl_blit_resolve_counters(
    uint64_t enc_h, uint64_t csb_h, uint64_t start, uint64_t count, uint64_t dst_buf_h, uint64_t dst_off
) {
    __unsafe_unretained id<MTLBlitCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLCounterSampleBuffer> csb = handle_get_fast(csb_h);
    __unsafe_unretained id<MTLBuffer> dst = handle_get_fast(dst_buf_h);
    if (!enc || !csb || !dst || count == 0) return;
    [enc resolveCounters:csb
                 inRange:NSMakeRange((NSUInteger)start, (NSUInteger)count)
       destinationBuffer:dst
       destinationOffset:(NSUInteger)dst_off];
}

void wgpu_mtl_blit_update_fence(uint64_t enc_h, uint64_t fence_h) {
    __unsafe_unretained id<MTLBlitCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLFence> fence = handle_get_fast(fence_h);
    if (!enc || !fence) return;
    [enc updateFence:fence];
}

void wgpu_mtl_blit_wait_for_fence(uint64_t enc_h, uint64_t fence_h) {
    __unsafe_unretained id<MTLBlitCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLFence> fence = handle_get_fast(fence_h);
    if (!enc || !fence) return;
    [enc waitForFence:fence];
}

void wgpu_mtl_end_encoding(uint64_t enc_h) {
    __unsafe_unretained id<MTLCommandEncoder> enc = handle_get_fast(enc_h);
    if (enc) {
        [enc endEncoding];
    }
    handle_remove(enc_h);
}

// Generic debug groups & markers for any encoder (Blit, Compute, Render)
void wgpu_mtl_encoder_push_debug_group(uint64_t enc_h, const uint8_t *label_ptr, size_t label_len) {
    @autoreleasepool {
        __unsafe_unretained id<MTLCommandEncoder> enc = handle_get_fast(enc_h);
        if (!enc || !label_ptr || label_len == 0) return;
        [enc pushDebugGroup:ns_string_from_slice(label_ptr, label_len)];
    }
}

void wgpu_mtl_encoder_pop_debug_group(uint64_t enc_h) {
    __unsafe_unretained id<MTLCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    [enc popDebugGroup];
}

void wgpu_mtl_encoder_insert_debug_marker(uint64_t enc_h, const uint8_t *label_ptr, size_t label_len) {
    @autoreleasepool {
        __unsafe_unretained id<MTLCommandEncoder> enc = handle_get_fast(enc_h);
        if (!enc || !label_ptr || label_len == 0) return;
        [enc insertDebugSignpost:ns_string_from_slice(label_ptr, label_len)];
    }
}

// ============================================================================
// Compute Command Encoder + Batched Stream Executor
// ============================================================================

uint64_t wgpu_mtl_begin_compute_encoder(uint64_t cb_h, uint64_t ts_csb_h, uint64_t start_sample, uint64_t end_sample) {
    @autoreleasepool {
        __unsafe_unretained id<MTLCommandBuffer> cb = handle_get_fast(cb_h);
        if (!cb) return 0;
        id<MTLComputeCommandEncoder> enc = nil;
        if (ts_csb_h != 0) {
            id<MTLCounterSampleBuffer> csb = handle_get_fast(ts_csb_h);
            MTLComputePassDescriptor *desc = [MTLComputePassDescriptor computePassDescriptor];
            if (csb) {
                desc.sampleBufferAttachments[0].sampleBuffer = csb;
                desc.sampleBufferAttachments[0].startOfEncoderSampleIndex =
                    (start_sample == UINT64_MAX) ? MTLCounterDontSample : (NSUInteger)start_sample;
                desc.sampleBufferAttachments[0].endOfEncoderSampleIndex =
                    (end_sample == UINT64_MAX) ? MTLCounterDontSample : (NSUInteger)end_sample;
            }
            enc = [cb computeCommandEncoderWithDescriptor:desc];
        } else {
            enc = [cb computeCommandEncoder];
        }
        return handle_insert(enc);
    }
}

void wgpu_mtl_compute_set_pipeline(uint64_t enc_h, uint64_t pso_h) {
    __unsafe_unretained id<MTLComputeCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLComputePipelineState> pso = handle_get_fast(pso_h);
    if (!enc || !pso) return;
    [enc setComputePipelineState:pso];
}

void wgpu_mtl_compute_set_buffer(uint64_t enc_h, uint64_t buf_h, uint64_t offset, uint64_t index) {
    __unsafe_unretained id<MTLComputeCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!enc) return;
    [enc setBuffer:buf offset:(NSUInteger)offset atIndex:(NSUInteger)index];
}

void wgpu_mtl_compute_set_buffer_offset(uint64_t enc_h, uint64_t offset, uint64_t index) {
    __unsafe_unretained id<MTLComputeCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    [enc setBufferOffset:(NSUInteger)offset atIndex:(NSUInteger)index];
}

uint64_t wgpu_mtl_begin_compute_encoder_concurrent(uint64_t cb_h) {
    @autoreleasepool {
        __unsafe_unretained id<MTLCommandBuffer> cb = handle_get_fast(cb_h);
        if (!cb) return 0;
        id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoderWithDispatchType:MTLDispatchTypeConcurrent];
        return handle_insert(enc);
    }
}

void wgpu_mtl_compute_set_bytes(uint64_t enc_h, const uint8_t *data_ptr, size_t data_len, uint64_t index) {
    __unsafe_unretained id<MTLComputeCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc || !data_ptr || data_len == 0) return;
    [enc setBytes:data_ptr length:(NSUInteger)data_len atIndex:(NSUInteger)index];
}

void wgpu_mtl_compute_set_texture(uint64_t enc_h, uint64_t tex_h, uint64_t index) {
    __unsafe_unretained id<MTLComputeCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLTexture> tex = handle_get_fast(tex_h);
    if (!enc) return;
    [enc setTexture:tex atIndex:(NSUInteger)index];
}

void wgpu_mtl_compute_set_sampler(uint64_t enc_h, uint64_t samp_h, uint64_t index) {
    __unsafe_unretained id<MTLComputeCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLSamplerState> samp = handle_get_fast(samp_h);
    if (!enc) return;
    [enc setSamplerState:samp atIndex:(NSUInteger)index];
}

void wgpu_mtl_compute_set_threadgroup_memory(uint64_t enc_h, uint64_t length, uint64_t index) {
    __unsafe_unretained id<MTLComputeCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    [enc setThreadgroupMemoryLength:(NSUInteger)length atIndex:(NSUInteger)index];
}

void wgpu_mtl_compute_use_resource(uint64_t enc_h, uint64_t res_h, uint64_t usage) {
    __unsafe_unretained id<MTLComputeCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLResource> res = handle_get_fast(res_h);
    if (!enc || !res) return;
    [enc useResource:res usage:(MTLResourceUsage)usage];
}

void wgpu_mtl_compute_update_fence(uint64_t enc_h, uint64_t fence_h) {
    __unsafe_unretained id<MTLComputeCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLFence> fence = handle_get_fast(fence_h);
    if (!enc || !fence) return;
    [enc updateFence:fence];
}

void wgpu_mtl_compute_wait_for_fence(uint64_t enc_h, uint64_t fence_h) {
    __unsafe_unretained id<MTLComputeCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLFence> fence = handle_get_fast(fence_h);
    if (!enc || !fence) return;
    [enc waitForFence:fence];
}

void wgpu_mtl_compute_dispatch_threadgroups(
    uint64_t enc_h, uint64_t gx, uint64_t gy, uint64_t gz, uint64_t tx, uint64_t ty, uint64_t tz
) {
    __unsafe_unretained id<MTLComputeCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    [enc dispatchThreadgroups:MTLSizeMake((NSUInteger)gx, (NSUInteger)gy, (NSUInteger)gz)
        threadsPerThreadgroup:MTLSizeMake((NSUInteger)tx, (NSUInteger)ty, (NSUInteger)tz)];
}

void wgpu_mtl_compute_dispatch_threads(
    uint64_t enc_h, uint64_t gx, uint64_t gy, uint64_t gz, uint64_t tx, uint64_t ty, uint64_t tz
) {
    __unsafe_unretained id<MTLComputeCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    [enc dispatchThreads:MTLSizeMake((NSUInteger)gx, (NSUInteger)gy, (NSUInteger)gz)
   threadsPerThreadgroup:MTLSizeMake((NSUInteger)tx, (NSUInteger)ty, (NSUInteger)tz)];
}

void wgpu_mtl_compute_dispatch_indirect(
    uint64_t enc_h, uint64_t buf_h, uint64_t offset, uint64_t tx, uint64_t ty, uint64_t tz
) {
    __unsafe_unretained id<MTLComputeCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!enc || !buf) return;
    [enc dispatchThreadgroupsWithIndirectBuffer:buf
                           indirectBufferOffset:(NSUInteger)offset
                          threadsPerThreadgroup:MTLSizeMake((NSUInteger)tx, (NSUInteger)ty, (NSUInteger)tz)];
}

// Compute Command Stream Opcodes (matches metal_hal.blood CCMD_* constants)
enum {
    CCMD_SET_PIPELINE = 1,          // [op, pso_h]
    CCMD_SET_BUFFER = 2,            // [op, buf_h, offset, index]
    CCMD_SET_TEXTURE = 3,           // [op, tex_h, index]
    CCMD_SET_SAMPLER = 4,           // [op, samp_h, index]
    CCMD_SET_TG_MEM = 5,            // [op, length, index]
    CCMD_DISPATCH_GROUPS = 6,       // [op, gx, gy, gz, tx, ty, tz]
    CCMD_DISPATCH_THREADS = 7,      // [op, gx, gy, gz, tx, ty, tz]
    CCMD_DISPATCH_INDIRECT = 8,     // [op, buf_h, offset, tx, ty, tz]
    CCMD_USE_RESOURCE = 9,          // [op, res_h, usage]
    CCMD_SET_BUFFER_OFFSET = 10,    // [op, offset, index]
};

typedef void (*DispatchGroupsIMP)(id, SEL, MTLSize, MTLSize);

uint64_t wgpu_mtl_compute_execute_stream(uint64_t enc_h, const uint64_t *cmds, size_t len) {
    __unsafe_unretained id<MTLComputeCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc || !cmds || len == 0) return 0;
    SEL sel_dispatch = @selector(dispatchThreadgroups:threadsPerThreadgroup:);
    DispatchGroupsIMP fn_dispatch = (DispatchGroupsIMP)[(NSObject *)enc methodForSelector:sel_dispatch];
    size_t i = 0;
    uint64_t executed = 0;
    while (i < len) {
        uint64_t op = cmds[i++];
        switch (op) {
            case CCMD_SET_PIPELINE: {
                if (i + 1 > len) return executed;
                __unsafe_unretained id<MTLComputePipelineState> pso = handle_get_fast(cmds[i++]);
                if (pso) [enc setComputePipelineState:pso];
                break;
            }
            case CCMD_SET_BUFFER: {
                if (i + 3 > len) return executed;
                __unsafe_unretained id<MTLBuffer> b = handle_get_fast(cmds[i]);
                [enc setBuffer:b offset:(NSUInteger)cmds[i + 1] atIndex:(NSUInteger)cmds[i + 2]];
                i += 3;
                break;
            }
            case CCMD_SET_TEXTURE: {
                if (i + 2 > len) return executed;
                __unsafe_unretained id<MTLTexture> t = handle_get_fast(cmds[i]);
                [enc setTexture:t atIndex:(NSUInteger)cmds[i + 1]];
                i += 2;
                break;
            }
            case CCMD_SET_SAMPLER: {
                if (i + 2 > len) return executed;
                __unsafe_unretained id<MTLSamplerState> s = handle_get_fast(cmds[i]);
                [enc setSamplerState:s atIndex:(NSUInteger)cmds[i + 1]];
                i += 2;
                break;
            }
            case CCMD_SET_TG_MEM: {
                if (i + 2 > len) return executed;
                [enc setThreadgroupMemoryLength:(NSUInteger)cmds[i] atIndex:(NSUInteger)cmds[i + 1]];
                i += 2;
                break;
            }
            case CCMD_DISPATCH_GROUPS: {
                if (i + 6 > len) return executed;
                fn_dispatch(enc, sel_dispatch,
                            MTLSizeMake((NSUInteger)cmds[i], (NSUInteger)cmds[i + 1], (NSUInteger)cmds[i + 2]),
                            MTLSizeMake((NSUInteger)cmds[i + 3], (NSUInteger)cmds[i + 4], (NSUInteger)cmds[i + 5]));
                i += 6;
                break;
            }
            case CCMD_DISPATCH_THREADS: {
                if (i + 6 > len) return executed;
                [enc dispatchThreads:MTLSizeMake((NSUInteger)cmds[i], (NSUInteger)cmds[i + 1], (NSUInteger)cmds[i + 2])
               threadsPerThreadgroup:MTLSizeMake((NSUInteger)cmds[i + 3], (NSUInteger)cmds[i + 4], (NSUInteger)cmds[i + 5])];
                i += 6;
                break;
            }
            case CCMD_DISPATCH_INDIRECT: {
                if (i + 5 > len) return executed;
                __unsafe_unretained id<MTLBuffer> b = handle_get_fast(cmds[i]);
                if (b) {
                    [enc dispatchThreadgroupsWithIndirectBuffer:b
                                           indirectBufferOffset:(NSUInteger)cmds[i + 1]
                                          threadsPerThreadgroup:MTLSizeMake((NSUInteger)cmds[i + 2], (NSUInteger)cmds[i + 3], (NSUInteger)cmds[i + 4])];
                }
                i += 5;
                break;
            }
            case CCMD_USE_RESOURCE: {
                if (i + 2 > len) return executed;
                __unsafe_unretained id<MTLResource> r = handle_get_fast(cmds[i]);
                if (r) [enc useResource:r usage:(MTLResourceUsage)cmds[i + 1]];
                i += 2;
                break;
            }
            case CCMD_SET_BUFFER_OFFSET: {
                if (i + 2 > len) return executed;
                [enc setBufferOffset:(NSUInteger)cmds[i] atIndex:(NSUInteger)cmds[i + 1]];
                i += 2;
                break;
            }
            default:
                return executed;
        }
        executed++;
    }
    return executed;
}

// Fused single-FFI unretained compute command buffer submit (serial or concurrent!)
static uint64_t submit_compute_stream_impl(uint64_t queue_h, const uint64_t *cmds, size_t len, MTLDispatchType dtype) {
    @autoreleasepool {
        __unsafe_unretained id<MTLCommandQueue> q = handle_get_fast(queue_h);
        if (!q || !cmds || len == 0) return 0;
        id<MTLCommandBuffer> cb = [q commandBufferWithUnretainedReferences];
        if (!cb) return 0;
        id<MTLComputeCommandEncoder> enc = (dtype == MTLDispatchTypeConcurrent)
            ? [cb computeCommandEncoderWithDispatchType:MTLDispatchTypeConcurrent]
            : [cb computeCommandEncoder];
        if (!enc) return 0;
        SEL sel_dispatch = @selector(dispatchThreadgroups:threadsPerThreadgroup:);
        DispatchGroupsIMP fn_dispatch = (DispatchGroupsIMP)[(NSObject *)enc methodForSelector:sel_dispatch];
        size_t i = 0;
        while (i < len) {
            uint64_t op = cmds[i++];
            switch (op) {
                case CCMD_SET_PIPELINE: {
                    if (i + 1 > len) break;
                    __unsafe_unretained id<MTLComputePipelineState> pso = handle_get_fast(cmds[i++]);
                    if (pso) [enc setComputePipelineState:pso];
                    break;
                }
                case CCMD_SET_BUFFER: {
                    if (i + 3 > len) break;
                    __unsafe_unretained id<MTLBuffer> b = handle_get_fast(cmds[i]);
                    [enc setBuffer:b offset:(NSUInteger)cmds[i + 1] atIndex:(NSUInteger)cmds[i + 2]];
                    i += 3;
                    break;
                }
                case CCMD_SET_BUFFER_OFFSET: {
                    if (i + 2 > len) break;
                    [enc setBufferOffset:(NSUInteger)cmds[i] atIndex:(NSUInteger)cmds[i + 1]];
                    i += 2;
                    break;
                }
                case CCMD_SET_TEXTURE: {
                    if (i + 2 > len) break;
                    __unsafe_unretained id<MTLTexture> t = handle_get_fast(cmds[i]);
                    [enc setTexture:t atIndex:(NSUInteger)cmds[i + 1]];
                    i += 2;
                    break;
                }
                case CCMD_SET_SAMPLER: {
                    if (i + 2 > len) break;
                    __unsafe_unretained id<MTLSamplerState> s = handle_get_fast(cmds[i]);
                    [enc setSamplerState:s atIndex:(NSUInteger)cmds[i + 1]];
                    i += 2;
                    break;
                }
                case CCMD_SET_TG_MEM: {
                    if (i + 2 > len) break;
                    [enc setThreadgroupMemoryLength:(NSUInteger)cmds[i] atIndex:(NSUInteger)cmds[i + 1]];
                    i += 2;
                    break;
                }
                case CCMD_DISPATCH_GROUPS: {
                    if (i + 6 > len) break;
                    fn_dispatch(enc, sel_dispatch,
                                MTLSizeMake((NSUInteger)cmds[i], (NSUInteger)cmds[i + 1], (NSUInteger)cmds[i + 2]),
                                MTLSizeMake((NSUInteger)cmds[i + 3], (NSUInteger)cmds[i + 4], (NSUInteger)cmds[i + 5]));
                    i += 6;
                    break;
                }
                case CCMD_DISPATCH_THREADS: {
                    if (i + 6 > len) break;
                    [enc dispatchThreads:MTLSizeMake((NSUInteger)cmds[i], (NSUInteger)cmds[i + 1], (NSUInteger)cmds[i + 2])
                   threadsPerThreadgroup:MTLSizeMake((NSUInteger)cmds[i + 3], (NSUInteger)cmds[i + 4], (NSUInteger)cmds[i + 5])];
                    i += 6;
                    break;
                }
                case CCMD_DISPATCH_INDIRECT: {
                    if (i + 5 > len) break;
                    __unsafe_unretained id<MTLBuffer> b = handle_get_fast(cmds[i]);
                    if (b) {
                        [enc dispatchThreadgroupsWithIndirectBuffer:b
                                               indirectBufferOffset:(NSUInteger)cmds[i + 1]
                                              threadsPerThreadgroup:MTLSizeMake((NSUInteger)cmds[i + 2], (NSUInteger)cmds[i + 3], (NSUInteger)cmds[i + 4])];
                    }
                    i += 5;
                    break;
                }
                case CCMD_USE_RESOURCE: {
                    if (i + 2 > len) break;
                    __unsafe_unretained id<MTLResource> r = handle_get_fast(cmds[i]);
                    if (r) [enc useResource:r usage:(MTLResourceUsage)cmds[i + 1]];
                    i += 2;
                    break;
                }
                default:
                    i = len;
                    break;
            }
        }
        [enc endEncoding];
        [cb commit];
        return handle_insert(cb);
    }
}

uint64_t wgpu_mtl_submit_compute_stream_unretained(uint64_t queue_h, const uint64_t *cmds, size_t len) {
    return submit_compute_stream_impl(queue_h, cmds, len, MTLDispatchTypeSerial);
}

uint64_t wgpu_mtl_submit_compute_stream_concurrent(uint64_t queue_h, const uint64_t *cmds, size_t len) {
    return submit_compute_stream_impl(queue_h, cmds, len, MTLDispatchTypeConcurrent);
}

// ============================================================================
// Render Command Encoder + Zero-Overhead Batched Command Stream Executor
// ============================================================================

// Color attachment meta stride = 6 u64s:
// [0] tex_h, [1] resolve_h, [2] load_action, [3] store_action, [4] level, [5] slice
// Clear colors stride = 4 f64s per attachment: [r, g, b, a]
uint64_t wgpu_mtl_begin_render_encoder(
    uint64_t cb_h,
    const uint64_t *color_meta_ptr,
    size_t color_meta_u64s,
    const double *clear_colors_ptr,
    size_t clear_colors_f64s,
    uint64_t depth_tex_h,
    uint64_t depth_load,
    uint64_t depth_store,
    double clear_depth,
    uint64_t stencil_tex_h,
    uint64_t stencil_load,
    uint64_t stencil_store,
    uint32_t clear_stencil,
    uint64_t visibility_buf_h,
    uint64_t ts_csb_h,
    uint64_t ts_vs_start,
    uint64_t ts_vs_end,
    uint64_t ts_fs_start,
    uint64_t ts_fs_end
) {
    @autoreleasepool {
        __unsafe_unretained id<MTLCommandBuffer> cb = handle_get_fast(cb_h);
        if (!cb) return 0;
        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
        size_t color_count = color_meta_u64s / 6;
        for (size_t i = 0; i < color_count && i < 8; i++) {
            const uint64_t *m = color_meta_ptr + i * 6;
            id<MTLTexture> tex = handle_get_fast(m[0]);
            if (!tex) continue;
            MTLRenderPassColorAttachmentDescriptor *att = rp.colorAttachments[i];
            att.texture = tex;
            att.level = (NSUInteger)m[4];
            att.slice = (NSUInteger)m[5];
            if (m[1] != 0) {
                att.resolveTexture = handle_get_fast(m[1]);
            }
            att.loadAction = (MTLLoadAction)m[2];
            att.storeAction = (MTLStoreAction)m[3];
            if ((i + 1) * 4 <= clear_colors_f64s) {
                const double *cc = clear_colors_ptr + i * 4;
                att.clearColor = MTLClearColorMake(cc[0], cc[1], cc[2], cc[3]);
            }
        }
        if (depth_tex_h != 0) {
            id<MTLTexture> dtex = handle_get_fast(depth_tex_h);
            if (dtex) {
                rp.depthAttachment.texture = dtex;
                rp.depthAttachment.loadAction = (MTLLoadAction)depth_load;
                rp.depthAttachment.storeAction = (MTLStoreAction)depth_store;
                rp.depthAttachment.clearDepth = clear_depth;
            }
        }
        if (stencil_tex_h != 0) {
            id<MTLTexture> stex = handle_get_fast(stencil_tex_h);
            if (stex) {
                rp.stencilAttachment.texture = stex;
                rp.stencilAttachment.loadAction = (MTLLoadAction)stencil_load;
                rp.stencilAttachment.storeAction = (MTLStoreAction)stencil_store;
                rp.stencilAttachment.clearStencil = clear_stencil;
            }
        }
        if (visibility_buf_h != 0) {
            id<MTLBuffer> vbuf = handle_get_fast(visibility_buf_h);
            if (vbuf) {
                rp.visibilityResultBuffer = vbuf;
            }
        }
        if (ts_csb_h != 0) {
            id<MTLCounterSampleBuffer> csb = handle_get_fast(ts_csb_h);
            if (csb) {
                rp.sampleBufferAttachments[0].sampleBuffer = csb;
                rp.sampleBufferAttachments[0].startOfVertexSampleIndex =
                    (ts_vs_start == UINT64_MAX) ? MTLCounterDontSample : (NSUInteger)ts_vs_start;
                rp.sampleBufferAttachments[0].endOfVertexSampleIndex =
                    (ts_vs_end == UINT64_MAX) ? MTLCounterDontSample : (NSUInteger)ts_vs_end;
                rp.sampleBufferAttachments[0].startOfFragmentSampleIndex =
                    (ts_fs_start == UINT64_MAX) ? MTLCounterDontSample : (NSUInteger)ts_fs_start;
                rp.sampleBufferAttachments[0].endOfFragmentSampleIndex =
                    (ts_fs_end == UINT64_MAX) ? MTLCounterDontSample : (NSUInteger)ts_fs_end;
            }
        }
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
        return handle_insert(enc);
    }
}

void wgpu_mtl_render_set_pipeline(uint64_t enc_h, uint64_t pso_h) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLRenderPipelineState> pso = handle_get_fast(pso_h);
    if (!enc || !pso) return;
    [enc setRenderPipelineState:pso];
}

void wgpu_mtl_render_set_depth_stencil_state(uint64_t enc_h, uint64_t dss_h) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLDepthStencilState> dss = handle_get_fast(dss_h);
    if (!enc || !dss) return;
    [enc setDepthStencilState:dss];
}

void wgpu_mtl_render_set_stencil_ref(uint64_t enc_h, uint32_t front_ref, uint32_t back_ref) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    [enc setStencilFrontReferenceValue:front_ref backReferenceValue:back_ref];
}

void wgpu_mtl_render_set_viewport(uint64_t enc_h, double x, double y, double w, double h, double znear, double zfar) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    MTLViewport vp = { x, y, w, h, znear, zfar };
    [enc setViewport:vp];
}

void wgpu_mtl_render_set_scissor(uint64_t enc_h, uint64_t x, uint64_t y, uint64_t w, uint64_t h) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    MTLScissorRect sc = { (NSUInteger)x, (NSUInteger)y, (NSUInteger)w, (NSUInteger)h };
    [enc setScissorRect:sc];
}

void wgpu_mtl_render_set_cull_mode(uint64_t enc_h, uint64_t cull_mode) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    [enc setCullMode:(MTLCullMode)cull_mode];
}

void wgpu_mtl_render_set_front_facing_winding(uint64_t enc_h, uint64_t winding) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    [enc setFrontFacingWinding:(MTLWinding)winding];
}

void wgpu_mtl_render_set_depth_clip_mode(uint64_t enc_h, uint64_t mode) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    [enc setDepthClipMode:(MTLDepthClipMode)mode];
}

void wgpu_mtl_render_set_triangle_fill_mode(uint64_t enc_h, uint64_t mode) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    [enc setTriangleFillMode:(MTLTriangleFillMode)mode];
}

void wgpu_mtl_render_set_depth_bias(uint64_t enc_h, float depth_bias, float slope_scale, float clamp) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    [enc setDepthBias:depth_bias slopeScale:slope_scale clamp:clamp];
}

void wgpu_mtl_render_set_blend_color(uint64_t enc_h, float r, float g, float b, float a) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    [enc setBlendColorRed:r green:g blue:b alpha:a];
}

void wgpu_mtl_render_set_visibility_result_mode(uint64_t enc_h, uint64_t mode, uint64_t offset) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    [enc setVisibilityResultMode:(MTLVisibilityResultMode)mode offset:(NSUInteger)offset];
}

void wgpu_mtl_render_use_resource(uint64_t enc_h, uint64_t res_h, uint64_t usage, uint64_t stages) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLResource> res = handle_get_fast(res_h);
    if (!enc || !res) return;
    [enc useResource:res usage:(MTLResourceUsage)usage stages:(MTLRenderStages)stages];
}

void wgpu_mtl_render_update_fence(uint64_t enc_h, uint64_t fence_h, uint64_t after_stages) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLFence> fence = handle_get_fast(fence_h);
    if (!enc || !fence) return;
    [enc updateFence:fence afterStages:(MTLRenderStages)after_stages];
}

void wgpu_mtl_render_wait_for_fence(uint64_t enc_h, uint64_t fence_h, uint64_t before_stages) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLFence> fence = handle_get_fast(fence_h);
    if (!enc || !fence) return;
    [enc waitForFence:fence beforeStages:(MTLRenderStages)before_stages];
}

void wgpu_mtl_render_set_vertex_buffer(uint64_t enc_h, uint64_t buf_h, uint64_t offset, uint64_t index) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!enc) return;
    [enc setVertexBuffer:buf offset:(NSUInteger)offset atIndex:(NSUInteger)index];
}

void wgpu_mtl_render_set_vertex_buffer_offset(uint64_t enc_h, uint64_t offset, uint64_t index) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    [enc setVertexBufferOffset:(NSUInteger)offset atIndex:(NSUInteger)index];
}

void wgpu_mtl_render_set_vertex_bytes(uint64_t enc_h, const uint8_t *data_ptr, size_t data_len, uint64_t index) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc || !data_ptr || data_len == 0) return;
    [enc setVertexBytes:data_ptr length:(NSUInteger)data_len atIndex:(NSUInteger)index];
}

void wgpu_mtl_render_set_vertex_texture(uint64_t enc_h, uint64_t tex_h, uint64_t index) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLTexture> tex = handle_get_fast(tex_h);
    if (!enc) return;
    [enc setVertexTexture:tex atIndex:(NSUInteger)index];
}

void wgpu_mtl_render_set_vertex_sampler(uint64_t enc_h, uint64_t samp_h, uint64_t index) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLSamplerState> samp = handle_get_fast(samp_h);
    if (!enc) return;
    [enc setVertexSamplerState:samp atIndex:(NSUInteger)index];
}

void wgpu_mtl_render_set_fragment_buffer(uint64_t enc_h, uint64_t buf_h, uint64_t offset, uint64_t index) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!enc) return;
    [enc setFragmentBuffer:buf offset:(NSUInteger)offset atIndex:(NSUInteger)index];
}

void wgpu_mtl_render_set_fragment_buffer_offset(uint64_t enc_h, uint64_t offset, uint64_t index) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    [enc setFragmentBufferOffset:(NSUInteger)offset atIndex:(NSUInteger)index];
}

void wgpu_mtl_render_set_fragment_bytes(uint64_t enc_h, const uint8_t *data_ptr, size_t data_len, uint64_t index) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc || !data_ptr || data_len == 0) return;
    [enc setFragmentBytes:data_ptr length:(NSUInteger)data_len atIndex:(NSUInteger)index];
}

void wgpu_mtl_render_set_fragment_texture(uint64_t enc_h, uint64_t tex_h, uint64_t index) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLTexture> tex = handle_get_fast(tex_h);
    if (!enc) return;
    [enc setFragmentTexture:tex atIndex:(NSUInteger)index];
}

void wgpu_mtl_render_set_fragment_sampler(uint64_t enc_h, uint64_t samp_h, uint64_t index) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLSamplerState> samp = handle_get_fast(samp_h);
    if (!enc) return;
    [enc setFragmentSamplerState:samp atIndex:(NSUInteger)index];
}

void wgpu_mtl_render_draw(
    uint64_t enc_h, uint64_t prim_type, uint64_t vertex_start, uint64_t vertex_count, uint64_t instance_count, uint64_t base_instance
) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    [enc drawPrimitives:(MTLPrimitiveType)prim_type
            vertexStart:(NSUInteger)vertex_start
            vertexCount:(NSUInteger)vertex_count
          instanceCount:(NSUInteger)instance_count
           baseInstance:(NSUInteger)base_instance];
}

void wgpu_mtl_render_draw_indexed(
    uint64_t enc_h,
    uint64_t prim_type, uint64_t index_count, uint64_t index_type,
    uint64_t index_buf_h, uint64_t index_off,
    uint64_t instance_count, int64_t base_vertex, uint64_t base_instance
) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLBuffer> ibuf = handle_get_fast(index_buf_h);
    if (!enc || !ibuf) return;
    [enc drawIndexedPrimitives:(MTLPrimitiveType)prim_type
                    indexCount:(NSUInteger)index_count
                     indexType:(MTLIndexType)index_type
                   indexBuffer:ibuf
             indexBufferOffset:(NSUInteger)index_off
                 instanceCount:(NSUInteger)instance_count
                    baseVertex:(NSInteger)base_vertex
                  baseInstance:(NSUInteger)base_instance];
}

void wgpu_mtl_render_draw_indirect(uint64_t enc_h, uint64_t prim_type, uint64_t indirect_buf_h, uint64_t offset) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLBuffer> ibuf = handle_get_fast(indirect_buf_h);
    if (!enc || !ibuf) return;
    [enc drawPrimitives:(MTLPrimitiveType)prim_type indirectBuffer:ibuf indirectBufferOffset:(NSUInteger)offset];
}

void wgpu_mtl_render_draw_indexed_indirect(
    uint64_t enc_h, uint64_t prim_type, uint64_t index_type,
    uint64_t index_buf_h, uint64_t index_off,
    uint64_t indirect_buf_h, uint64_t indirect_off
) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLBuffer> idx_buf = handle_get_fast(index_buf_h);
    __unsafe_unretained id<MTLBuffer> ind_buf = handle_get_fast(indirect_buf_h);
    if (!enc || !idx_buf || !ind_buf) return;
    [enc drawIndexedPrimitives:(MTLPrimitiveType)prim_type
                     indexType:(MTLIndexType)index_type
                   indexBuffer:idx_buf
             indexBufferOffset:(NSUInteger)index_off
                indirectBuffer:ind_buf
          indirectBufferOffset:(NSUInteger)indirect_off];
}

void wgpu_mtl_render_execute_icb(uint64_t enc_h, uint64_t icb_h, uint64_t start, uint64_t count) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLIndirectCommandBuffer> icb = handle_get_fast(icb_h);
    if (!enc || !icb || count == 0) return;
    [enc executeCommandsInBuffer:icb withRange:NSMakeRange((NSUInteger)start, (NSUInteger)count)];
}

// ============================================================================
// Zero-Overhead Batched Render Command Stream Executor (Cached Obj-C IMPs!)
// Eliminates per-draw FFI crossings, mutexes, and Obj-C selector dispatch!
// ============================================================================

enum {
    RCMD_SET_PIPELINE = 1,          // [op, pso_h]
    RCMD_SET_DSS = 2,               // [op, dss_h]
    RCMD_SET_VERTEX_BUFFER = 3,     // [op, buf_h, offset, index]
    RCMD_SET_FRAGMENT_BUFFER = 4,   // [op, buf_h, offset, index]
    RCMD_SET_FRAGMENT_TEXTURE = 5,  // [op, tex_h, index]
    RCMD_SET_FRAGMENT_SAMPLER = 6,  // [op, samp_h, index]
    RCMD_DRAW = 7,                  // [op, prim, vstart, vcount, icount, base_inst]
    RCMD_DRAW_INDEXED = 8,          // [op, prim, icount, itype, ibuf_h, ioff, inst_cnt, base_vtx, base_inst]
    RCMD_DRAW_INDIRECT = 9,         // [op, prim, ind_buf_h, ind_off]
    RCMD_DRAW_INDEXED_INDIRECT = 10,// [op, prim, itype, ibuf_h, ioff, ind_buf_h, ind_off]
    RCMD_EXECUTE_ICB = 11,          // [op, icb_h, start, count]
    RCMD_SET_SCISSOR = 12,          // [op, x, y, w, h]
    RCMD_SET_CULL = 13,             // [op, cull_mode]
    RCMD_SET_WINDING = 14,          // [op, winding]
    RCMD_SET_STENCIL_REF = 15,      // [op, front_ref, back_ref]
    RCMD_SET_VISIBILITY = 16,       // [op, mode, offset]
    RCMD_USE_RESOURCE = 17,         // [op, res_h, usage, stages]
    RCMD_SET_VIEWPORT = 18,         // [op, x_bits, y_bits, w_bits, h_bits, zn_bits, zf_bits]
    RCMD_SET_VERTEX_BUF_OFF = 19,   // [op, offset, index]
    RCMD_SET_FRAGMENT_BUF_OFF = 20, // [op, offset, index]
};

typedef void (*DrawPrimIMP)(id, SEL, MTLPrimitiveType, NSUInteger, NSUInteger, NSUInteger, NSUInteger);
typedef void (*DrawIndexedIMP)(id, SEL, MTLPrimitiveType, NSUInteger, MTLIndexType, id<MTLBuffer>, NSUInteger, NSUInteger, NSInteger, NSUInteger);
typedef void (*SetBufIMP)(id, SEL, id<MTLBuffer>, NSUInteger, NSUInteger);

uint64_t wgpu_mtl_render_execute_stream(uint64_t enc_h, const uint64_t *cmds, size_t len) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc || !cmds || len == 0) return 0;

    // Cache Obj-C IMP function pointers once for the entire batch!
    SEL sel_draw = @selector(drawPrimitives:vertexStart:vertexCount:instanceCount:baseInstance:);
    SEL sel_draw_idx = @selector(drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:instanceCount:baseVertex:baseInstance:);
    SEL sel_vbuf = @selector(setVertexBuffer:offset:atIndex:);
    DrawPrimIMP fn_draw = (DrawPrimIMP)[(NSObject *)enc methodForSelector:sel_draw];
    DrawIndexedIMP fn_draw_idx = (DrawIndexedIMP)[(NSObject *)enc methodForSelector:sel_draw_idx];
    SetBufIMP fn_vbuf = (SetBufIMP)[(NSObject *)enc methodForSelector:sel_vbuf];

    size_t i = 0;
    uint64_t executed = 0;
    while (i < len) {
        uint64_t op = cmds[i++];
        switch (op) {
            case RCMD_DRAW: {
                if (__builtin_expect(i + 5 > len, 0)) return executed;
                fn_draw(enc, sel_draw,
                        (MTLPrimitiveType)cmds[i],
                        (NSUInteger)cmds[i + 1],
                        (NSUInteger)cmds[i + 2],
                        (NSUInteger)cmds[i + 3],
                        (NSUInteger)cmds[i + 4]);
                i += 5;
                break;
            }
            case RCMD_DRAW_INDEXED: {
                if (__builtin_expect(i + 8 > len, 0)) return executed;
                __unsafe_unretained id<MTLBuffer> ibuf = handle_get_fast(cmds[i + 3]);
                if (ibuf) {
                    fn_draw_idx(enc, sel_draw_idx,
                                (MTLPrimitiveType)cmds[i],
                                (NSUInteger)cmds[i + 1],
                                (MTLIndexType)cmds[i + 2],
                                ibuf,
                                (NSUInteger)cmds[i + 4],
                                (NSUInteger)cmds[i + 5],
                                (NSInteger)(int64_t)cmds[i + 6],
                                (NSUInteger)cmds[i + 7]);
                }
                i += 8;
                break;
            }
            case RCMD_SET_VERTEX_BUFFER: {
                if (i + 3 > len) return executed;
                __unsafe_unretained id<MTLBuffer> b = handle_get_fast(cmds[i]);
                fn_vbuf(enc, sel_vbuf, b, (NSUInteger)cmds[i + 1], (NSUInteger)cmds[i + 2]);
                i += 3;
                break;
            }
            case RCMD_SET_PIPELINE: {
                if (i + 1 > len) return executed;
                __unsafe_unretained id<MTLRenderPipelineState> pso = handle_get_fast(cmds[i++]);
                if (pso) [enc setRenderPipelineState:pso];
                break;
            }
            case RCMD_SET_DSS: {
                if (i + 1 > len) return executed;
                __unsafe_unretained id<MTLDepthStencilState> dss = handle_get_fast(cmds[i++]);
                if (dss) [enc setDepthStencilState:dss];
                break;
            }
            case RCMD_SET_FRAGMENT_BUFFER: {
                if (i + 3 > len) return executed;
                __unsafe_unretained id<MTLBuffer> b = handle_get_fast(cmds[i]);
                [enc setFragmentBuffer:b offset:(NSUInteger)cmds[i + 1] atIndex:(NSUInteger)cmds[i + 2]];
                i += 3;
                break;
            }
            case RCMD_SET_FRAGMENT_TEXTURE: {
                if (i + 2 > len) return executed;
                __unsafe_unretained id<MTLTexture> t = handle_get_fast(cmds[i]);
                [enc setFragmentTexture:t atIndex:(NSUInteger)cmds[i + 1]];
                i += 2;
                break;
            }
            case RCMD_SET_FRAGMENT_SAMPLER: {
                if (i + 2 > len) return executed;
                __unsafe_unretained id<MTLSamplerState> s = handle_get_fast(cmds[i]);
                [enc setFragmentSamplerState:s atIndex:(NSUInteger)cmds[i + 1]];
                i += 2;
                break;
            }
            case RCMD_DRAW_INDIRECT: {
                if (i + 3 > len) return executed;
                __unsafe_unretained id<MTLBuffer> ib = handle_get_fast(cmds[i + 1]);
                if (ib) [enc drawPrimitives:(MTLPrimitiveType)cmds[i] indirectBuffer:ib indirectBufferOffset:(NSUInteger)cmds[i + 2]];
                i += 3;
                break;
            }
            case RCMD_DRAW_INDEXED_INDIRECT: {
                if (i + 6 > len) return executed;
                __unsafe_unretained id<MTLBuffer> idx_b = handle_get_fast(cmds[i + 2]);
                __unsafe_unretained id<MTLBuffer> ind_b = handle_get_fast(cmds[i + 4]);
                if (idx_b && ind_b) {
                    [enc drawIndexedPrimitives:(MTLPrimitiveType)cmds[i]
                                     indexType:(MTLIndexType)cmds[i + 1]
                                   indexBuffer:idx_b
                             indexBufferOffset:(NSUInteger)cmds[i + 3]
                                indirectBuffer:ind_b
                          indirectBufferOffset:(NSUInteger)cmds[i + 5]];
                }
                i += 6;
                break;
            }
            case RCMD_EXECUTE_ICB: {
                if (i + 3 > len) return executed;
                __unsafe_unretained id<MTLIndirectCommandBuffer> icb = handle_get_fast(cmds[i]);
                if (icb && cmds[i + 2] > 0) {
                    [enc executeCommandsInBuffer:icb withRange:NSMakeRange((NSUInteger)cmds[i + 1], (NSUInteger)cmds[i + 2])];
                }
                i += 3;
                break;
            }
            case RCMD_SET_SCISSOR: {
                if (i + 4 > len) return executed;
                MTLScissorRect sc = { (NSUInteger)cmds[i], (NSUInteger)cmds[i + 1], (NSUInteger)cmds[i + 2], (NSUInteger)cmds[i + 3] };
                [enc setScissorRect:sc];
                i += 4;
                break;
            }
            case RCMD_SET_CULL: {
                if (i + 1 > len) return executed;
                [enc setCullMode:(MTLCullMode)cmds[i++]];
                break;
            }
            case RCMD_SET_WINDING: {
                if (i + 1 > len) return executed;
                [enc setFrontFacingWinding:(MTLWinding)cmds[i++]];
                break;
            }
            case RCMD_SET_STENCIL_REF: {
                if (i + 2 > len) return executed;
                [enc setStencilFrontReferenceValue:(uint32_t)cmds[i] backReferenceValue:(uint32_t)cmds[i + 1]];
                i += 2;
                break;
            }
            case RCMD_SET_VISIBILITY: {
                if (i + 2 > len) return executed;
                [enc setVisibilityResultMode:(MTLVisibilityResultMode)cmds[i] offset:(NSUInteger)cmds[i + 1]];
                i += 2;
                break;
            }
            case RCMD_USE_RESOURCE: {
                if (i + 3 > len) return executed;
                __unsafe_unretained id<MTLResource> r = handle_get_fast(cmds[i]);
                if (r) [enc useResource:r usage:(MTLResourceUsage)cmds[i + 1] stages:(MTLRenderStages)cmds[i + 2]];
                i += 3;
                break;
            }
            case RCMD_SET_VIEWPORT: {
                if (i + 6 > len) return executed;
                MTLViewport vp = {
                    u64_bits_to_f64(cmds[i]),
                    u64_bits_to_f64(cmds[i + 1]),
                    u64_bits_to_f64(cmds[i + 2]),
                    u64_bits_to_f64(cmds[i + 3]),
                    u64_bits_to_f64(cmds[i + 4]),
                    u64_bits_to_f64(cmds[i + 5]),
                };
                [enc setViewport:vp];
                i += 6;
                break;
            }
            case RCMD_SET_VERTEX_BUF_OFF: {
                if (i + 2 > len) return executed;
                [enc setVertexBufferOffset:(NSUInteger)cmds[i] atIndex:(NSUInteger)cmds[i + 1]];
                i += 2;
                break;
            }
            case RCMD_SET_FRAGMENT_BUF_OFF: {
                if (i + 2 > len) return executed;
                [enc setFragmentBufferOffset:(NSUInteger)cmds[i] atIndex:(NSUInteger)cmds[i + 1]];
                i += 2;
                break;
            }
            default:
                return executed;
        }
        executed++;
    }
    return executed;
}

// ============================================================================
// MTLSharedEvent / Cross-Queue Fence
// ============================================================================

static MTLSharedEventListener *shared_event_listener(void) {
    static MTLSharedEventListener *listener = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        dispatch_queue_t q = dispatch_queue_create("wgpu.blood.metal.fence", DISPATCH_QUEUE_CONCURRENT);
        listener = [[MTLSharedEventListener alloc] initWithDispatchQueue:q];
    });
    return listener;
}

uint64_t wgpu_mtl_create_shared_event(uint64_t device_h) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        if (!dev) return 0;
        id<MTLSharedEvent> ev = [dev newSharedEvent];
        return handle_insert(ev);
    }
}

uint64_t wgpu_mtl_shared_event_signaled_value(uint64_t ev_h) {
    __unsafe_unretained id<MTLSharedEvent> ev = handle_get_fast(ev_h);
    if (!ev) return 0;
    return ev.signaledValue;
}

void wgpu_mtl_shared_event_set_signaled_value(uint64_t ev_h, uint64_t value) {
    __unsafe_unretained id<MTLSharedEvent> ev = handle_get_fast(ev_h);
    if (!ev) return;
    ev.signaledValue = value;
}

uint64_t wgpu_mtl_shared_event_wait(uint64_t ev_h, uint64_t value, uint64_t timeout_ms) {
    @autoreleasepool {
        id<MTLSharedEvent> ev = handle_get_fast(ev_h);
        if (!ev) return 0;
        if (ev.signaledValue >= value) return 1;
        dispatch_semaphore_t sem = dispatch_semaphore_create(0);
        [ev notifyListener:shared_event_listener()
                   atValue:value
                     block:^(id<MTLSharedEvent> event, uint64_t signaled) {
                         (void)event;
                         (void)signaled;
                         dispatch_semaphore_signal(sem);
                     }];
        dispatch_time_t deadline = timeout_ms == 0
            ? DISPATCH_TIME_FOREVER
            : dispatch_time(DISPATCH_TIME_NOW, (int64_t)timeout_ms * NSEC_PER_MSEC);
        long rc = dispatch_semaphore_wait(sem, deadline);
        return (rc == 0 || ev.signaledValue >= value) ? 1ull : 0ull;
    }
}

// ============================================================================
// CAMetalLayer Surface
// ============================================================================

uint64_t wgpu_mtl_surface_create_layer(void) {
    @autoreleasepool {
        CAMetalLayer *layer = [CAMetalLayer layer];
        return handle_insert(layer);
    }
}

uint64_t wgpu_mtl_surface_from_raw_layer(uint64_t raw_ca_metal_layer_ptr) {
    @autoreleasepool {
        if (raw_ca_metal_layer_ptr == 0) return 0;
        id obj = (__bridge id)(void *)(uintptr_t)raw_ca_metal_layer_ptr;
        if (!obj || ![obj isKindOfClass:[CAMetalLayer class]]) return 0;
        CAMetalLayer *layer = (CAMetalLayer *)obj;
        return handle_insert(layer);
    }
}

uint64_t wgpu_mtl_surface_raw_layer_ptr(uint64_t layer_h) {
    @autoreleasepool {
        CAMetalLayer *layer = handle_get_fast(layer_h);
        if (!layer) return 0;
        return (uint64_t)(uintptr_t)(__bridge void *)layer;
    }
}

uint64_t wgpu_mtl_surface_configure(
    uint64_t layer_h,
    uint64_t device_h,
    uint64_t pixel_format,
    uint64_t width,
    uint64_t height,
    uint64_t framebuffer_only,
    uint64_t display_sync,
    uint64_t max_drawables,
    uint64_t opaque
) {
    @autoreleasepool {
        CAMetalLayer *layer = handle_get_fast(layer_h);
        id<MTLDevice> dev = handle_get_fast(device_h);
        if (!layer || !dev || width == 0 || height == 0) return 0;
        layer.device = dev;
        layer.pixelFormat = (MTLPixelFormat)pixel_format;
        layer.drawableSize = CGSizeMake((CGFloat)width, (CGFloat)height);
        layer.framebufferOnly = (framebuffer_only != 0);
        layer.displaySyncEnabled = (display_sync != 0);
        NSUInteger clamped = (NSUInteger)max_drawables;
        if (clamped < 2) clamped = 2;
        if (clamped > 3) clamped = 3;
        layer.maximumDrawableCount = clamped;
        layer.opaque = (opaque != 0);
        layer.allowsNextDrawableTimeout = NO;
        return 1;
    }
}

uint64_t wgpu_mtl_surface_next_drawable(uint64_t layer_h, uint64_t *out_ptr, size_t out_len) {
    @autoreleasepool {
        CAMetalLayer *layer = handle_get_fast(layer_h);
        if (!layer || !out_ptr || out_len < 2) return 0;
        id<CAMetalDrawable> drawable = [layer nextDrawable];
        if (!drawable) return 0;
        id<MTLTexture> tex = drawable.texture;
        if (!tex) return 0;
        out_ptr[0] = handle_insert(drawable);
        out_ptr[1] = handle_insert(tex);
        return 1;
    }
}

uint64_t wgpu_mtl_surface_info(uint64_t layer_h, uint64_t *out_ptr, size_t out_len) {
    @autoreleasepool {
        CAMetalLayer *layer = handle_get_fast(layer_h);
        if (!layer || !out_ptr || out_len < 7) return 0;
        CGSize sz = layer.drawableSize;
        out_ptr[0] = (uint64_t)layer.pixelFormat;
        out_ptr[1] = (uint64_t)sz.width;
        out_ptr[2] = (uint64_t)sz.height;
        out_ptr[3] = layer.framebufferOnly ? 1ull : 0ull;
        out_ptr[4] = layer.displaySyncEnabled ? 1ull : 0ull;
        out_ptr[5] = (uint64_t)layer.maximumDrawableCount;
        out_ptr[6] = layer.opaque ? 1ull : 0ull;
        return 7;
    }
}

// ============================================================================
// Multi-Threaded MTLParallelRenderCommandEncoder & Zero-Copy Multi-Pass Frame Batcher
// ============================================================================

uint64_t wgpu_mtl_render_execute_parallel_draws(
    uint64_t cb_h,
    uint64_t color_tex_h,
    uint64_t depth_tex_h,
    uint64_t pso_h,
    uint64_t dss_h,
    uint64_t prim_type,
    uint64_t vertex_start,
    uint64_t vertex_count,
    uint64_t draw_count,
    uint64_t thread_count
) {
    @autoreleasepool {
        __unsafe_unretained id<MTLCommandBuffer> cb = handle_get_fast(cb_h);
        __unsafe_unretained id<MTLTexture> ctex = handle_get_fast(color_tex_h);
        __unsafe_unretained id<MTLRenderPipelineState> pso = handle_get_fast(pso_h);
        if (!cb || !ctex || !pso || draw_count == 0) return 0;

        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = ctex;
        rp.colorAttachments[0].loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        rp.colorAttachments[0].clearColor = MTLClearColorMake(0.05, 0.05, 0.08, 1.0);
        if (depth_tex_h != 0) {
            id<MTLTexture> dtex = handle_get_fast(depth_tex_h);
            if (dtex) {
                rp.depthAttachment.texture = dtex;
                rp.depthAttachment.loadAction = MTLLoadActionClear;
                rp.depthAttachment.storeAction = MTLStoreActionDontCare;
                rp.depthAttachment.clearDepth = 1.0;
            }
        }
        id<MTLParallelRenderCommandEncoder> parallel = [cb parallelRenderCommandEncoderWithDescriptor:rp];
        if (!parallel) return 0;

        uint64_t workers = thread_count == 0 ? 8 : thread_count;
        if (workers > 16) workers = 16;
        if (workers > draw_count) workers = draw_count;

        __unsafe_unretained id<MTLDepthStencilState> dss = (dss_h != 0) ? handle_get_fast(dss_h) : nil;

        NSMutableArray<id<MTLRenderCommandEncoder>> *sub_encoders = [NSMutableArray arrayWithCapacity:(NSUInteger)workers];
        for (uint64_t t = 0; t < workers; t++) {
            id<MTLRenderCommandEncoder> sub = [parallel renderCommandEncoder];
            if (!sub) {
                for (id<MTLRenderCommandEncoder> prev in sub_encoders) {
                    [prev endEncoding];
                }
                [parallel endEncoding];
                return 0;
            }
            [sub_encoders addObject:sub];
        }

        uint64_t per_worker = (draw_count + workers - 1) / workers;
        SEL sel_draw = @selector(drawPrimitives:vertexStart:vertexCount:instanceCount:baseInstance:);
        dispatch_apply((size_t)workers, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^(size_t t) {
            @autoreleasepool {
                id<MTLRenderCommandEncoder> enc = sub_encoders[t];
                uint64_t start = (uint64_t)t * per_worker;
                uint64_t end = start + per_worker;
                if (end > draw_count) end = draw_count;
                if (start < end) {
                    [enc setRenderPipelineState:pso];
                    if (dss) [enc setDepthStencilState:dss];
                    DrawPrimIMP fn_draw = (DrawPrimIMP)[(NSObject *)enc methodForSelector:sel_draw];
                    for (uint64_t i = start; i < end; i++) {
                        fn_draw(enc, sel_draw, (MTLPrimitiveType)prim_type,
                                (NSUInteger)vertex_start, (NSUInteger)vertex_count,
                                1, (NSUInteger)(i & 255u));
                    }
                }
                [enc endEncoding];
            }
        });

        [parallel endEncoding];
        return draw_count;
    }
}

uint64_t wgpu_mtl_submit_pipelined_render_frames(
    uint64_t queue_h,
    uint64_t color_tex_h,
    uint64_t depth_tex_h,
    uint64_t pso_h,
    uint64_t dss_h,
    uint64_t prim_type,
    uint64_t vertex_count,
    uint64_t instance_count,
    uint64_t width,
    uint64_t height,
    uint64_t frame_count,
    uint64_t *out_gpu_ns,
    size_t out_len
) {
    @autoreleasepool {
        __unsafe_unretained id<MTLCommandQueue> q = handle_get_fast(queue_h);
        __unsafe_unretained id<MTLTexture> ctex = handle_get_fast(color_tex_h);
        __unsafe_unretained id<MTLRenderPipelineState> pso = handle_get_fast(pso_h);
        __unsafe_unretained id<MTLDepthStencilState> dss = (dss_h != 0) ? handle_get_fast(dss_h) : nil;
        __unsafe_unretained id<MTLTexture> dtex = (depth_tex_h != 0) ? handle_get_fast(depth_tex_h) : nil;
        if (!q || !ctex || !pso || frame_count == 0) return 0;

        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = ctex;
        rp.colorAttachments[0].loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        rp.colorAttachments[0].clearColor = MTLClearColorMake(0.1, 0.15, 0.2, 1.0);
        if (dtex) {
            rp.depthAttachment.texture = dtex;
            rp.depthAttachment.loadAction = MTLLoadActionClear;
            rp.depthAttachment.storeAction = MTLStoreActionDontCare;
            rp.depthAttachment.clearDepth = 1.0;
        }
        MTLViewport vp = { 0.0, 0.0, (double)width, (double)height, 0.0, 1.0 };

        id<MTLCommandBuffer> last_cb = nil;
        for (uint64_t f = 0; f < frame_count; f++) {
            @autoreleasepool {
                id<MTLCommandBuffer> cb = [q commandBufferWithUnretainedReferences];
                id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
                [enc setViewport:vp];
                [enc setRenderPipelineState:pso];
                if (dss) [enc setDepthStencilState:dss];
                [enc drawPrimitives:(MTLPrimitiveType)prim_type
                        vertexStart:0
                        vertexCount:(NSUInteger)vertex_count
                      instanceCount:(NSUInteger)instance_count
                       baseInstance:0];
                [enc endEncoding];
                [cb commit];
                last_cb = cb;
            }
        }
        if (last_cb) {
            [last_cb waitUntilCompleted];
            if (out_gpu_ns && out_len >= 1) {
                CFTimeInterval dt = last_cb.GPUEndTime - last_cb.GPUStartTime;
                out_gpu_ns[0] = (dt > 0.0) ? (uint64_t)(dt * 1e9) : 0ull;
            }
            return (last_cb.status == MTLCommandBufferStatusCompleted) ? frame_count : 0;
        }
        return 0;
    }
}

uint64_t wgpu_mtl_render_execute_multithreaded_draws(
    uint64_t queue_h,
    uint64_t color_tex_h,
    uint64_t depth_tex_h,
    uint64_t pso_h,
    uint64_t dss_h,
    uint64_t prim_type,
    uint64_t vertex_start,
    uint64_t vertex_count,
    uint64_t draw_count,
    uint64_t thread_count,
    uint64_t *out_encode_ns,
    size_t out_len
) {
    @autoreleasepool {
        __unsafe_unretained id<MTLCommandQueue> q = handle_get_fast(queue_h);
        __unsafe_unretained id<MTLTexture> ctex = handle_get_fast(color_tex_h);
        __unsafe_unretained id<MTLRenderPipelineState> pso = handle_get_fast(pso_h);
        __unsafe_unretained id<MTLDepthStencilState> dss = (dss_h != 0) ? handle_get_fast(dss_h) : nil;
        __unsafe_unretained id<MTLTexture> dtex = (depth_tex_h != 0) ? handle_get_fast(depth_tex_h) : nil;
        if (!q || !ctex || !pso || draw_count == 0) return 0;

        uint64_t workers = thread_count == 0 ? 8 : thread_count;
        if (workers > 16) workers = 16;
        if (workers > draw_count) workers = draw_count;

        // Pre-allocate and enqueue independent unretained command buffers in strict order (zero lock contention!)
        NSMutableArray<id<MTLCommandBuffer>> *cbs = [NSMutableArray arrayWithCapacity:(NSUInteger)workers];
        for (uint64_t t = 0; t < workers; t++) {
            id<MTLCommandBuffer> cb = [q commandBufferWithUnretainedReferences];
            if (!cb) return 0;
            [cb enqueue];
            [cbs addObject:cb];
        }

        uint64_t per_worker = (draw_count + workers - 1) / workers;
        SEL sel_draw = @selector(drawPrimitives:vertexStart:vertexCount:instanceCount:baseInstance:);
        uint64_t t0 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        dispatch_apply((size_t)workers, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^(size_t t) {
            @autoreleasepool {
                id<MTLCommandBuffer> cb = cbs[t];
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = ctex;
                rp.colorAttachments[0].loadAction = (t == 0) ? MTLLoadActionClear : MTLLoadActionLoad;
                rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                rp.colorAttachments[0].clearColor = MTLClearColorMake(0.05, 0.05, 0.08, 1.0);
                if (dtex) {
                    rp.depthAttachment.texture = dtex;
                    rp.depthAttachment.loadAction = MTLLoadActionClear;
                    rp.depthAttachment.storeAction = MTLStoreActionDontCare;
                    rp.depthAttachment.clearDepth = 1.0;
                }
                id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
                uint64_t start = (uint64_t)t * per_worker;
                uint64_t end = start + per_worker;
                if (end > draw_count) end = draw_count;
                if (enc && start < end) {
                    [enc setRenderPipelineState:pso];
                    if (dss) [enc setDepthStencilState:dss];
                    DrawPrimIMP fn_draw = (DrawPrimIMP)[(NSObject *)enc methodForSelector:sel_draw];
                    for (uint64_t i = start; i < end; i++) {
                        fn_draw(enc, sel_draw, (MTLPrimitiveType)prim_type,
                                (NSUInteger)vertex_start, (NSUInteger)vertex_count,
                                1, (NSUInteger)(i & 255u));
                    }
                }
                [enc endEncoding];
            }
        });
        uint64_t t1 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        if (out_encode_ns && out_len >= 1) {
            out_encode_ns[0] = (t1 >= t0) ? (t1 - t0) : 1ull;
        }
        for (uint64_t t = 0; t < workers; t++) {
            [cbs[t] commit];
        }
        id<MTLCommandBuffer> last_cb = cbs[workers - 1];
        [last_cb waitUntilCompleted];
        return (last_cb.status == MTLCommandBufferStatusCompleted) ? draw_count : 0;
    }
}

uint64_t wgpu_mtl_submit_multipass_render_frames(
    uint64_t queue_h,
    uint64_t color_tex_h,
    uint64_t depth_tex_h,
    uint64_t pso_h,
    uint64_t dss_h,
    uint64_t prim_type,
    uint64_t vertex_count,
    uint64_t instance_count,
    uint64_t width,
    uint64_t height,
    uint64_t frame_count,
    uint64_t passes_per_cb,
    uint64_t *out_gpu_ns,
    size_t out_len
) {
    @autoreleasepool {
        __unsafe_unretained id<MTLCommandQueue> q = handle_get_fast(queue_h);
        __unsafe_unretained id<MTLTexture> ctex = handle_get_fast(color_tex_h);
        __unsafe_unretained id<MTLRenderPipelineState> pso = handle_get_fast(pso_h);
        __unsafe_unretained id<MTLDepthStencilState> dss = (dss_h != 0) ? handle_get_fast(dss_h) : nil;
        __unsafe_unretained id<MTLTexture> dtex = (depth_tex_h != 0) ? handle_get_fast(depth_tex_h) : nil;
        if (!q || !ctex || !pso || frame_count == 0) return 0;

        uint64_t batch = (passes_per_cb == 0) ? 16 : passes_per_cb;
        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = ctex;
        rp.colorAttachments[0].loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        rp.colorAttachments[0].clearColor = MTLClearColorMake(0.1, 0.15, 0.2, 1.0);
        if (dtex) {
            rp.depthAttachment.texture = dtex;
            rp.depthAttachment.loadAction = MTLLoadActionClear;
            rp.depthAttachment.storeAction = MTLStoreActionDontCare;
            rp.depthAttachment.clearDepth = 1.0;
        }
        MTLViewport vp = { 0.0, 0.0, (double)width, (double)height, 0.0, 1.0 };

        NSMutableArray<id<MTLCommandBuffer>> *submitted = [NSMutableArray array];
        uint64_t remaining = frame_count;
        while (remaining > 0) {
            @autoreleasepool {
                uint64_t n = remaining < batch ? remaining : batch;
                id<MTLCommandBuffer> cb = [q commandBufferWithUnretainedReferences];
                for (uint64_t p = 0; p < n; p++) {
                    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
                    [enc setViewport:vp];
                    [enc setRenderPipelineState:pso];
                    if (dss) [enc setDepthStencilState:dss];
                    [enc drawPrimitives:(MTLPrimitiveType)prim_type
                            vertexStart:0
                            vertexCount:(NSUInteger)vertex_count
                          instanceCount:(NSUInteger)instance_count
                           baseInstance:0];
                    [enc endEncoding];
                }
                [cb commit];
                [submitted addObject:cb];
                remaining -= n;
            }
        }
        id<MTLCommandBuffer> last_cb = [submitted lastObject];
        if (!last_cb) return 0;
        [last_cb waitUntilCompleted];
        uint64_t total_gpu_ns = 0;
        for (id<MTLCommandBuffer> cb in submitted) {
            CFTimeInterval dt = cb.GPUEndTime - cb.GPUStartTime;
            if (dt > 0.0) total_gpu_ns += (uint64_t)(dt * 1e9);
        }
        if (out_gpu_ns && out_len >= 1) {
            out_gpu_ns[0] = total_gpu_ns;
        }
        return (last_cb.status == MTLCommandBufferStatusCompleted) ? frame_count : 0;
    }
}

// ============================================================================
// Hardware Ray Tracing / Acceleration Structures (`MTLAccelerationStructure`)
// ============================================================================

uint64_t wgpu_mtl_create_triangle_blas_desc(
    uint64_t vbuf_h,
    uint64_t voff,
    uint64_t vstride,
    uint64_t vfmt,
    uint64_t tri_count,
    uint64_t ibuf_h,
    uint64_t ioff,
    uint64_t itype,
    uint64_t opaque,
    uint64_t usage_flags
) {
    @autoreleasepool {
        id<MTLBuffer> vbuf = handle_get_fast(vbuf_h);
        if (!vbuf || tri_count == 0) return 0;
        MTLAccelerationStructureTriangleGeometryDescriptor *geo =
            [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
        geo.vertexBuffer = vbuf;
        geo.vertexBufferOffset = (NSUInteger)voff;
        geo.vertexStride = (NSUInteger)vstride;
        geo.vertexFormat = (MTLAttributeFormat)vfmt;
        geo.triangleCount = (NSUInteger)tri_count;
        if (ibuf_h != 0) {
            id<MTLBuffer> ibuf = handle_get_fast(ibuf_h);
            if (ibuf) {
                geo.indexBuffer = ibuf;
                geo.indexBufferOffset = (NSUInteger)ioff;
                geo.indexType = (MTLIndexType)itype;
            }
        }
        geo.opaque = (opaque != 0);
        MTLPrimitiveAccelerationStructureDescriptor *desc = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
        desc.geometryDescriptors = @[geo];
        desc.usage = (MTLAccelerationStructureUsage)usage_flags;
        return handle_insert(desc);
    }
}

uint64_t wgpu_mtl_create_aabb_blas_desc(
    uint64_t aabb_buf_h,
    uint64_t off,
    uint64_t stride,
    uint64_t count,
    uint64_t opaque,
    uint64_t usage_flags
) {
    @autoreleasepool {
        id<MTLBuffer> buf = handle_get_fast(aabb_buf_h);
        if (!buf || count == 0) return 0;
        MTLAccelerationStructureBoundingBoxGeometryDescriptor *geo =
            [MTLAccelerationStructureBoundingBoxGeometryDescriptor descriptor];
        geo.boundingBoxBuffer = buf;
        geo.boundingBoxBufferOffset = (NSUInteger)off;
        geo.boundingBoxStride = (NSUInteger)stride;
        geo.boundingBoxCount = (NSUInteger)count;
        geo.opaque = (opaque != 0);
        MTLPrimitiveAccelerationStructureDescriptor *desc = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
        desc.geometryDescriptors = @[geo];
        desc.usage = (MTLAccelerationStructureUsage)usage_flags;
        return handle_insert(desc);
    }
}

uint64_t wgpu_mtl_create_tlas_desc(
    uint64_t inst_buf_h,
    uint64_t inst_off,
    uint64_t inst_count,
    const uint64_t *blas_handles,
    size_t blas_count,
    uint64_t usage_flags
) {
    @autoreleasepool {
        id<MTLBuffer> ibuf = handle_get_fast(inst_buf_h);
        if (!ibuf || !blas_handles || blas_count == 0) return 0;
        NSMutableArray<id<MTLAccelerationStructure>> *arr = [NSMutableArray arrayWithCapacity:blas_count];
        for (size_t i = 0; i < blas_count; i++) {
            id<MTLAccelerationStructure> blas = handle_get_fast(blas_handles[i]);
            if (!blas) return 0;
            [arr addObject:blas];
        }
        MTLInstanceAccelerationStructureDescriptor *desc = [MTLInstanceAccelerationStructureDescriptor descriptor];
        desc.instanceDescriptorType = MTLAccelerationStructureInstanceDescriptorTypeDefault;
        desc.instanceDescriptorBuffer = ibuf;
        desc.instanceDescriptorBufferOffset = (NSUInteger)inst_off;
        desc.instanceCount = (NSUInteger)inst_count;
        desc.instancedAccelerationStructures = arr;
        desc.usage = (MTLAccelerationStructureUsage)usage_flags;
        return handle_insert(desc);
    }
}

uint64_t wgpu_mtl_accel_build_sizes(uint64_t device_h, uint64_t desc_h, uint64_t *out_ptr, size_t out_len) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        MTLAccelerationStructureDescriptor *desc = handle_get_fast(desc_h);
        if (!dev || !desc || !out_ptr || out_len < 3) return 0;
        MTLAccelerationStructureSizes sz = [dev accelerationStructureSizesWithDescriptor:desc];
        out_ptr[0] = (uint64_t)sz.accelerationStructureSize;
        out_ptr[1] = (uint64_t)sz.buildScratchBufferSize;
        out_ptr[2] = (uint64_t)sz.refitScratchBufferSize;
        return 3;
    }
}

uint64_t wgpu_mtl_create_accel_struct(uint64_t device_h, uint64_t size) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        if (!dev || size == 0) return 0;
        id<MTLAccelerationStructure> as = [dev newAccelerationStructureWithSize:(NSUInteger)size];
        return handle_insert(as);
    }
}

uint64_t wgpu_mtl_write_tlas_instance(
    uint64_t inst_buf_h,
    uint64_t byte_offset,
    const float *mat12,
    size_t mat_len,
    uint32_t options,
    uint32_t mask,
    uint32_t ift_offset,
    uint32_t blas_index
) {
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(inst_buf_h);
    if (!buf || !mat12 || mat_len < 12) return 0;
    if (byte_offset + sizeof(MTLAccelerationStructureInstanceDescriptor) > (uint64_t)buf.length) return 0;
    MTLAccelerationStructureInstanceDescriptor d;
    memset(&d, 0, sizeof(d));
    d.transformationMatrix.columns[0] = MTLPackedFloat3Make(mat12[0], mat12[1], mat12[2]);
    d.transformationMatrix.columns[1] = MTLPackedFloat3Make(mat12[3], mat12[4], mat12[5]);
    d.transformationMatrix.columns[2] = MTLPackedFloat3Make(mat12[6], mat12[7], mat12[8]);
    d.transformationMatrix.columns[3] = MTLPackedFloat3Make(mat12[9], mat12[10], mat12[11]);
    d.options = (MTLAccelerationStructureInstanceOptions)options;
    d.mask = mask;
    d.intersectionFunctionTableOffset = ift_offset;
    d.accelerationStructureIndex = blas_index;
    memcpy((uint8_t *)buf.contents + byte_offset, &d, sizeof(d));
    return 1;
}

uint64_t wgpu_mtl_begin_accel_encoder(uint64_t cb_h) {
    @autoreleasepool {
        __unsafe_unretained id<MTLCommandBuffer> cb = handle_get_fast(cb_h);
        if (!cb) return 0;
        id<MTLAccelerationStructureCommandEncoder> enc = [cb accelerationStructureCommandEncoder];
        return handle_insert(enc);
    }
}

void wgpu_mtl_accel_build(uint64_t enc_h, uint64_t as_h, uint64_t desc_h, uint64_t scratch_h, uint64_t scratch_off) {
    __unsafe_unretained id<MTLAccelerationStructureCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLAccelerationStructure> as = handle_get_fast(as_h);
    __unsafe_unretained MTLAccelerationStructureDescriptor *desc = handle_get_fast(desc_h);
    __unsafe_unretained id<MTLBuffer> scratch = handle_get_fast(scratch_h);
    if (!enc || !as || !desc || !scratch) return;
    [enc buildAccelerationStructure:as descriptor:desc scratchBuffer:scratch scratchBufferOffset:(NSUInteger)scratch_off];
}

void wgpu_mtl_accel_refit(
    uint64_t enc_h, uint64_t src_h, uint64_t desc_h, uint64_t dst_h, uint64_t scratch_h, uint64_t scratch_off
) {
    __unsafe_unretained id<MTLAccelerationStructureCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLAccelerationStructure> src = handle_get_fast(src_h);
    __unsafe_unretained MTLAccelerationStructureDescriptor *desc = handle_get_fast(desc_h);
    __unsafe_unretained id<MTLAccelerationStructure> dst = handle_get_fast(dst_h);
    __unsafe_unretained id<MTLBuffer> scratch = handle_get_fast(scratch_h);
    if (!enc || !src || !desc || !dst || !scratch) return;
    [enc refitAccelerationStructure:src descriptor:desc destination:dst scratchBuffer:scratch scratchBufferOffset:(NSUInteger)scratch_off];
}

void wgpu_mtl_accel_write_compacted_size(uint64_t enc_h, uint64_t as_h, uint64_t size_buf_h, uint64_t off) {
    __unsafe_unretained id<MTLAccelerationStructureCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLAccelerationStructure> as = handle_get_fast(as_h);
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(size_buf_h);
    if (!enc || !as || !buf) return;
    [enc writeCompactedAccelerationStructureSize:as toBuffer:buf offset:(NSUInteger)off sizeDataType:MTLDataTypeUInt];
}

void wgpu_mtl_accel_copy_and_compact(uint64_t enc_h, uint64_t src_h, uint64_t dst_h) {
    __unsafe_unretained id<MTLAccelerationStructureCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLAccelerationStructure> src = handle_get_fast(src_h);
    __unsafe_unretained id<MTLAccelerationStructure> dst = handle_get_fast(dst_h);
    if (!enc || !src || !dst) return;
    [enc copyAndCompactAccelerationStructure:src toAccelerationStructure:dst];
}

void wgpu_mtl_compute_set_accel_struct(uint64_t enc_h, uint64_t as_h, uint64_t index) {
    __unsafe_unretained id<MTLComputeCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLAccelerationStructure> as = handle_get_fast(as_h);
    if (!enc) return;
    [enc setAccelerationStructure:as atBufferIndex:(NSUInteger)index];
}

void wgpu_mtl_render_set_fragment_accel_struct(uint64_t enc_h, uint64_t as_h, uint64_t index) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLAccelerationStructure> as = handle_get_fast(as_h);
    if (!enc) return;
    [enc setFragmentAccelerationStructure:as atBufferIndex:(NSUInteger)index];
}

// ============================================================================
// Hardware Mesh Shaders (`MTLMeshRenderPipelineDescriptor` + `drawMeshThreadgroups`)
// ============================================================================

uint64_t wgpu_mtl_create_mesh_pipeline(
    uint64_t device_h,
    uint64_t obj_lib_h,
    const uint8_t *obj_entry_ptr,
    size_t obj_entry_len,
    uint64_t mesh_lib_h,
    const uint8_t *mesh_entry_ptr,
    size_t mesh_entry_len,
    uint64_t fs_lib_h,
    const uint8_t *fs_entry_ptr,
    size_t fs_entry_len,
    const uint64_t *color_targets_ptr,
    size_t color_targets_u64s,
    uint64_t depth_format,
    uint64_t sample_count,
    uint8_t *err_ptr,
    size_t err_len
) {
    @autoreleasepool {
        id<MTLDevice> dev = handle_get_fast(device_h);
        id<MTLLibrary> mesh_lib = handle_get_fast(mesh_lib_h);
        if (!dev || !mesh_lib || !mesh_entry_ptr || mesh_entry_len == 0) return 0;

        MTLMeshRenderPipelineDescriptor *desc = [[MTLMeshRenderPipelineDescriptor alloc] init];
        if (obj_lib_h != 0 && obj_entry_ptr && obj_entry_len > 0) {
            id<MTLLibrary> obj_lib = handle_get_fast(obj_lib_h);
            if (!obj_lib) return 0;
            id<MTLFunction> obj_fn = [obj_lib newFunctionWithName:ns_string_from_slice(obj_entry_ptr, obj_entry_len)];
            if (!obj_fn) {
                if (err_ptr && err_len > 0) write_ns_string_to_slice(@"object entry point not found", err_ptr, err_len);
                return 0;
            }
            desc.objectFunction = obj_fn;
        }
        id<MTLFunction> mesh_fn = [mesh_lib newFunctionWithName:ns_string_from_slice(mesh_entry_ptr, mesh_entry_len)];
        if (!mesh_fn) {
            if (err_ptr && err_len > 0) write_ns_string_to_slice(@"mesh entry point not found", err_ptr, err_len);
            return 0;
        }
        desc.meshFunction = mesh_fn;

        if (fs_lib_h != 0 && fs_entry_ptr && fs_entry_len > 0) {
            id<MTLLibrary> fs_lib = handle_get_fast(fs_lib_h);
            if (!fs_lib) return 0;
            id<MTLFunction> fs_fn = [fs_lib newFunctionWithName:ns_string_from_slice(fs_entry_ptr, fs_entry_len)];
            if (!fs_fn) {
                if (err_ptr && err_len > 0) write_ns_string_to_slice(@"fragment entry point not found", err_ptr, err_len);
                return 0;
            }
            desc.fragmentFunction = fs_fn;
        }

        size_t color_count = color_targets_u64s / 9;
        for (size_t i = 0; i < color_count && i < 8; i++) {
            const uint64_t *c = color_targets_ptr + i * 9;
            MTLRenderPipelineColorAttachmentDescriptor *att = desc.colorAttachments[i];
            att.pixelFormat = (MTLPixelFormat)c[0];
            att.writeMask = (MTLColorWriteMask)c[1];
            att.blendingEnabled = (c[2] != 0);
            if (c[2] != 0) {
                att.rgbBlendOperation = (MTLBlendOperation)c[3];
                att.sourceRGBBlendFactor = (MTLBlendFactor)c[4];
                att.destinationRGBBlendFactor = (MTLBlendFactor)c[5];
                att.alphaBlendOperation = (MTLBlendOperation)c[6];
                att.sourceAlphaBlendFactor = (MTLBlendFactor)c[7];
                att.destinationAlphaBlendFactor = (MTLBlendFactor)c[8];
            }
        }
        desc.depthAttachmentPixelFormat = (MTLPixelFormat)depth_format;
        desc.rasterSampleCount = (NSUInteger)(sample_count == 0 ? 1 : sample_count);

        NSError *error = nil;
        id<MTLRenderPipelineState> pso = [dev newRenderPipelineStateWithMeshDescriptor:desc
                                                                               options:MTLPipelineOptionNone
                                                                            reflection:nil
                                                                                 error:&error];
        if (!pso) {
            if (error && err_ptr && err_len > 0) write_ns_string_to_slice(error.localizedDescription, err_ptr, err_len);
            return 0;
        }
        return handle_insert(pso);
    }
}

void wgpu_mtl_render_set_object_buffer(uint64_t enc_h, uint64_t buf_h, uint64_t offset, uint64_t index) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!enc) return;
    [enc setObjectBuffer:buf offset:(NSUInteger)offset atIndex:(NSUInteger)index];
}

void wgpu_mtl_render_set_mesh_buffer(uint64_t enc_h, uint64_t buf_h, uint64_t offset, uint64_t index) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLBuffer> buf = handle_get_fast(buf_h);
    if (!enc) return;
    [enc setMeshBuffer:buf offset:(NSUInteger)offset atIndex:(NSUInteger)index];
}

void wgpu_mtl_render_draw_mesh_threadgroups(
    uint64_t enc_h,
    uint64_t gx, uint64_t gy, uint64_t gz,
    uint64_t ox, uint64_t oy, uint64_t oz,
    uint64_t mx, uint64_t my, uint64_t mz
) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    if (!enc) return;
    [enc drawMeshThreadgroups:MTLSizeMake((NSUInteger)gx, (NSUInteger)gy, (NSUInteger)gz)
  threadsPerObjectThreadgroup:MTLSizeMake((NSUInteger)ox, (NSUInteger)oy, (NSUInteger)oz)
    threadsPerMeshThreadgroup:MTLSizeMake((NSUInteger)mx, (NSUInteger)my, (NSUInteger)mz)];
}

void wgpu_mtl_render_draw_mesh_threadgroups_indirect(
    uint64_t enc_h,
    uint64_t ind_buf_h,
    uint64_t ind_off,
    uint64_t ox, uint64_t oy, uint64_t oz,
    uint64_t mx, uint64_t my, uint64_t mz
) {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = handle_get_fast(enc_h);
    __unsafe_unretained id<MTLBuffer> ind = handle_get_fast(ind_buf_h);
    if (!enc || !ind) return;
    [enc drawMeshThreadgroupsWithIndirectBuffer:ind
                           indirectBufferOffset:(NSUInteger)ind_off
                    threadsPerObjectThreadgroup:MTLSizeMake((NSUInteger)ox, (NSUInteger)oy, (NSUInteger)oz)
                      threadsPerMeshThreadgroup:MTLSizeMake((NSUInteger)mx, (NSUInteger)my, (NSUInteger)mz)];
}
