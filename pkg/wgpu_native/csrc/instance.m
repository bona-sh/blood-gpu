/* Instances, adapters, device creation, limits and features. */
#include "bgn_internal.h"
#include <stdio.h>

/* ---- Instance ------------------------------------------------------------------------------------ */
WGPUInstance wgpuCreateInstance(WGPUInstanceDescriptor const *desc) {
    WGPUInstance i = bgn_calloc(1, sizeof *i);
    atomic_store(&i->refs, 1);
    i->lock = OS_UNFAIR_LOCK_INIT;
    i->metal = i->check_indirect = true;
    if (desc) {
        if (desc->requiredLimits && desc->requiredLimits->timedWaitAnyMaxCount > 0) bgn_panic("Unsupported timed WaitAny features specified");
        const WGPUInstanceExtras *ex = (const void *)bgn_chain(desc->nextInChain, WGPUSType_InstanceExtras);
        if (ex && ex->backends != WGPUInstanceBackend_All) i->metal = (ex->backends & WGPUInstanceBackend_Metal) != 0;
        if (ex) { /* the other flags change nothing on Metal */
            const char *env = ex->flags & WGPUInstanceFlag_WithEnv ? getenv("WGPU_VALIDATION_INDIRECT_CALL") : NULL;
            i->check_indirect = ex->flags & (WGPUInstanceFlag_ValidationIndirectCall | WGPUInstanceFlag_Default | WGPUInstanceFlag_Debugging | WGPUInstanceFlag_AdvancedDebugging) || (env && strcmp(env, "0"));
        }
    }
    return i;
}

void bgn_instance_unref(WGPUInstance i) {
    if (atomic_fetch_sub(&i->refs, 1) == 1) free(i);
}
void wgpuInstanceAddRef(WGPUInstance i) { if (!i) bgn_panic("wgpuInstanceAddRef: NULL object"); atomic_fetch_add(&i->refs, 1); }
void wgpuInstanceRelease(WGPUInstance i) { if (!i) bgn_panic("wgpuInstanceRelease: NULL object"); bgn_instance_unref(i); }

WGPUStatus wgpuGetInstanceLimits(WGPUInstanceLimits *limits) {
    NEED(limits, "return pointer \"limits\"");
    limits->timedWaitAnyMaxCount = 0;
    return WGPUStatus_Success;
}
uint32_t wgpuGetVersion(void) { return BGN_VERSION; }

void wgpuInstanceProcessEvents(WGPUInstance i) {
    NEED(i, "instance");
    WGPUDevice local[16], *list = local;
    uint32_t n = 0, count = 0;
    os_unfair_lock_lock(&i->lock);
    for (WGPUDevice d = i->devices; d; d = d->next_in_instance) count++;
    if (count > COUNT_OF(local)) list = bgn_calloc(count, sizeof *list);
    for (WGPUDevice d = i->devices; d; d = d->next_in_instance) {
        uint32_t r = atomic_load(&d->inner);
        while (r && !atomic_compare_exchange_weak(&d->inner, &r, r + 1)) {}
        if (r) list[n++] = d;
    }
    os_unfair_lock_unlock(&i->lock);
    for (uint32_t k = 0; k < n; k++) {
        bgn_deliver(list[k]);
        bgn_device_unref_inner(list[k]);
    }
    if (list != local) free(list);
}

static void report(WGPURegistryReport *r, BgnKind k, size_t size) {
    int64_t n = atomic_load(&bgn_live[k]);
    *r = (WGPURegistryReport){.numAllocated = (size_t)n, .numKeptFromUser = (size_t)n, .elementSize = size};
}
void wgpuGenerateReport(WGPUInstance i, WGPUGlobalReport *out) {
    if (!i) bgn_panic("wgpuGenerateReport: invalid instance");
    if (!out) bgn_panic("wgpuGenerateReport: invalid return pointer \"report\"");
    WGPUHubReport *h = &out->hub;
    report(&out->surfaces, BGN_SURFACE, sizeof(struct WGPUSurfaceImpl));
    report(&h->adapters, BGN_ADAPTER, sizeof(struct WGPUAdapterImpl));
    report(&h->devices, BGN_DEVICE, sizeof(struct WGPUDeviceImpl));
    report(&h->queues, BGN_QUEUE, sizeof(struct WGPUQueueImpl));
    report(&h->pipelineLayouts, BGN_PIPELINE_LAYOUT, sizeof(struct WGPUPipelineLayoutImpl));
    report(&h->shaderModules, BGN_SHADER_MODULE, sizeof(struct WGPUShaderModuleImpl));
    report(&h->bindGroupLayouts, BGN_BIND_GROUP_LAYOUT, sizeof(struct WGPUBindGroupLayoutImpl));
    report(&h->bindGroups, BGN_BIND_GROUP, sizeof(struct WGPUBindGroupImpl));
    report(&h->commandBuffers, BGN_COMMAND_BUFFER, sizeof(struct WGPUCommandBufferImpl));
    report(&h->renderBundles, BGN_RENDER_BUNDLE, sizeof(struct WGPURenderBundleImpl));
    report(&h->renderPipelines, BGN_RENDER_PIPELINE, sizeof(struct WGPURenderPipelineImpl));
    report(&h->computePipelines, BGN_COMPUTE_PIPELINE, sizeof(struct WGPUComputePipelineImpl));
    h->pipelineCaches = (WGPURegistryReport){0};
    report(&h->querySets, BGN_QUERY_SET, sizeof(struct WGPUQuerySetImpl));
    report(&h->buffers, BGN_BUFFER, sizeof(struct WGPUBufferImpl));
    report(&h->textures, BGN_TEXTURE, sizeof(struct WGPUTextureImpl));
    report(&h->textureViews, BGN_TEXTURE_VIEW, sizeof(struct WGPUTextureViewImpl));
    report(&h->samplers, BGN_SAMPLER, sizeof(struct WGPUSamplerImpl));
}

/* ---- Limits ---------------------------------------------------------------------------------------- */
/* X(field, adapter value, default for a device, 1 = smaller is better) */
#define LIMITS(X) \
    X(maxTextureDimension1D, 16384, 8192, 0) \
    X(maxTextureDimension2D, 16384, 8192, 0) \
    X(maxTextureDimension3D, 2048, 2048, 0) \
    X(maxTextureArrayLayers, 2048, 256, 0) \
    X(maxBindGroups, 8, 4, 0) \
    X(maxBindingsPerBindGroup, 65535, 1000, 0) \
    X(maxDynamicUniformBuffersPerPipelineLayout, 8, 8, 0) \
    X(maxDynamicStorageBuffersPerPipelineLayout, 4, 4, 0) \
    X(maxSampledTexturesPerShaderStage, 128, 16, 0) \
    X(maxSamplersPerShaderStage, 16, 16, 0) \
    X(maxStorageBuffersPerShaderStage, 31, 8, 0) \
    X(maxStorageTexturesPerShaderStage, 128, 4, 0) \
    X(maxUniformBuffersPerShaderStage, 31, 12, 0) \
    X(maxUniformBufferBindingSize, 4294967295u, 65536, 0) \
    X(maxStorageBufferBindingSize, 4294967292u, 134217728, 0) \
    X(minUniformBufferOffsetAlignment, 256, 256, 1) \
    X(minStorageBufferOffsetAlignment, 256, 256, 1) \
    X(maxVertexBuffers, 16, 8, 0) \
    X(maxBufferSize, 0, 268435456, 0) \
    X(maxVertexAttributes, 31, 16, 0) \
    X(maxVertexBufferArrayStride, 2048, 2048, 0) \
    X(maxInterStageShaderVariables, 31, 16, 0) \
    X(maxColorAttachments, 8, 8, 0) \
    X(maxColorAttachmentBytesPerSample, 128, 32, 0) \
    X(maxComputeWorkgroupStorageSize, 32768, 16384, 0) \
    X(maxComputeInvocationsPerWorkgroup, 1024, 256, 0) \
    X(maxComputeWorkgroupSizeX, 1024, 256, 0) \
    X(maxComputeWorkgroupSizeY, 1024, 256, 0) \
    X(maxComputeWorkgroupSizeZ, 1024, 64, 0) \
    X(maxComputeWorkgroupsPerDimension, 65535, 65535, 0) \
    X(maxImmediateSize, 4096, 0, 0)

static void adapter_limits(id<MTLDevice> m, WGPULimits *l) {
#define X(f, a, b, s) l->f = (__typeof__(l->f))(a);
    LIMITS(X)
#undef X
    l->maxBufferSize = m.maxBufferLength;
    l->maxUniformBufferBindingSize = MIN2(l->maxUniformBufferBindingSize, l->maxBufferSize);
    l->maxStorageBufferBindingSize = MIN2(l->maxStorageBufferBindingSize, l->maxBufferSize) & ~3ull;
    if (![m supportsFamily:MTLGPUFamilyApple7]) l->maxColorAttachmentBytesPerSample = [m supportsFamily:MTLGPUFamilyApple4] ? 64 : 32;
    MTLSize wg = m.maxThreadsPerThreadgroup;
    l->maxComputeWorkgroupSizeX = (uint32_t)wg.width;
    l->maxComputeWorkgroupSizeY = (uint32_t)wg.height;
    l->maxComputeWorkgroupSizeZ = (uint32_t)wg.depth;
    l->maxComputeWorkgroupStorageSize = (uint32_t)m.maxThreadgroupMemoryLength;
}
static void default_limits(const WGPULimits *adapter, WGPULimits *l) {
#define X(f, a, b, s) l->f = (__typeof__(l->f))(b);
    LIMITS(X)
#undef X
    l->maxBufferSize = MIN2(l->maxBufferSize, adapter->maxBufferSize);
}

#define NATIVE_LIMITS(X) X(maxNonSamplerBindings) X(maxBindingArrayElementsPerShaderStage) X(maxBindingArraySamplerElementsPerShaderStage) X(maxMultiviewViewCount)
static const WGPUNativeLimits adapter_native = {.maxNonSamplerBindings = 4294967295u, .maxBindingArrayElementsPerShaderStage = 1000000, .maxMultiviewViewCount = 0};
static const WGPUNativeLimits default_native = {.maxNonSamplerBindings = 1000000};

/* Copies values only, so that the caller's chain pointers stay as they are. */
static WGPUStatus get_limits(const char *fn, const WGPULimits *from, const WGPUNativeLimits *nat, WGPULimits *to) {
    if (!to) bgn_panic("%s: invalid return pointer \"limits\" (NULL)", fn);
#define X(f, a, b, s) to->f = from->f;
    LIMITS(X)
#undef X
    for (WGPUChainedStruct *c = to->nextInChain; c; c = c->next)
        if ((uint32_t)c->sType == WGPUSType_NativeLimits) {
            WGPUNativeLimits *n = (void *)c;
#define X(f) n->f = nat->f;
            NATIVE_LIMITS(X)
#undef X
        }
    return WGPUStatus_Success;
}

/* ---- Features ----------------------------------------------------------------------------------------- */
/* What the official library offers on Apple silicon, except what only makes sense with parts of
 * wgpu that have no C API (ray queries, multiview) or that the shader compiler lacks. */
static const uint32_t always[] = {
    WGPUFeatureName_DepthClipControl, WGPUFeatureName_Depth32FloatStencil8, WGPUFeatureName_IndirectFirstInstance,
    WGPUFeatureName_ShaderF16, WGPUFeatureName_RG11B10UfloatRenderable, WGPUFeatureName_BGRA8UnormStorage,
    WGPUFeatureName_Float32Blendable, WGPUFeatureName_DualSourceBlending, WGPUFeatureName_PrimitiveIndex,
    WGPUNativeFeature_Immediates, WGPUNativeFeature_TextureAdapterSpecificFormatFeatures,
    WGPUNativeFeature_VertexWritableStorage, WGPUNativeFeature_TextureBindingArray,
    WGPUNativeFeature_SampledTextureAndStorageBufferArrayNonUniformIndexing, WGPUNativeFeature_StorageResourceBindingArray,
    WGPUNativeFeature_PartiallyBoundBindingArray, WGPUNativeFeature_TextureFormat16bitNorm,
    WGPUNativeFeature_MappablePrimaryBuffers, WGPUNativeFeature_StorageTextureArrayNonUniformIndexing,
    WGPUNativeFeature_AddressModeClampToZero, WGPUNativeFeature_AddressModeClampToBorder, WGPUNativeFeature_PolygonModeLine,
    WGPUNativeFeature_ClearTexture, WGPUNativeFeature_Subgroup, WGPUNativeFeature_SubgroupBarrier,
    WGPUNativeFeature_ShaderInt64, WGPUNativeFeature_ShaderFloat32Atomic, WGPUNativeFeature_TextureAtomic,
    WGPUNativeFeature_ShaderBarycentrics, WGPUNativeFeature_MemoryDecorationCoherent,
};
static void add(BgnFeatures *f, uint32_t name) {
    int b = bgn_feature_bit(name);
    f->w[b / 64] |= 1ull << (b % 64);
}
static void adapter_features(id<MTLDevice> m, BgnFeatures *f) {
    for (size_t i = 0; i < COUNT_OF(always); i++) add(f, always[i]);
    if ([m supportsFamily:MTLGPUFamilyMac2] || m.supports32BitFloatFiltering) add(f, WGPUFeatureName_Float32Filterable);
    if ([m supportsFamily:MTLGPUFamilyMac2] || m.supportsBCTextureCompression) { add(f, WGPUFeatureName_TextureCompressionBC); add(f, WGPUFeatureName_TextureCompressionBCSliced3D); }
    if ([m supportsFamily:MTLGPUFamilyApple7]) add(f, WGPUFeatureName_TextureCompressionETC2);
    if ([m supportsFamily:MTLGPUFamilyApple2]) add(f, WGPUFeatureName_TextureCompressionASTC);
    if ([m supportsFamily:MTLGPUFamilyApple3]) add(f, WGPUFeatureName_TextureCompressionASTCSliced3D);
    if ([m supportsFamily:MTLGPUFamilyApple9] || ([m supportsFamily:MTLGPUFamilyApple8] && [m supportsFamily:MTLGPUFamilyMac2])) add(f, WGPUNativeFeature_ShaderInt64AtomicMinMax);
    if ([m supportsCounterSampling:MTLCounterSamplingPointAtStageBoundary]) { add(f, WGPUFeatureName_TimestampQuery); add(f, WGPUNativeFeature_TimestampQueryInsideEncoders); }
}

static void list_features(const char *fn, const BgnFeatures *f, WGPUSupportedFeatures *out) {
    if (!out) bgn_panic("%s: invalid return pointer \"features\" (NULL)", fn);
    size_t n = (size_t)(__builtin_popcountll(f->w[0]) + __builtin_popcountll(f->w[1])), k = 0;
    WGPUFeatureName *list = bgn_calloc(n, sizeof *list);
    for (uint32_t b = 0; b < 128; b++)
        if (f->w[b / 64] >> (b % 64) & 1) list[k++] = (WGPUFeatureName)(b < 64 ? b : 0x30000 + b - 64);
    *out = (WGPUSupportedFeatures){n, list};
}
void wgpuSupportedFeaturesFreeMembers(WGPUSupportedFeatures f) { free((void *)f.features); }

/* ---- Adapter -------------------------------------------------------------------------------------------- */
static WGPUAdapter adapter_new(WGPUInstance i, id<MTLDevice> m) {
    WGPUAdapter a = bgn_new(sizeof *a, BGN_ADAPTER, NULL, (WGPUStringView){0});
    a->instance = i;
    wgpuInstanceAddRef(i);
    a->mtl = m;
    adapter_features(m, &a->features);
    adapter_limits(m, &a->limits);
    a->native = adapter_native;
    a->native.maxBindingArraySamplerElementsPerShaderStage =
        [m supportsFamily:MTLGPUFamilyApple9] ? 500000
        : ([m supportsFamily:MTLGPUFamilyApple7] || [m supportsFamily:MTLGPUFamilyMac2]) ? 1024
        : [m supportsFamily:MTLGPUFamilyApple6] ? 128 : 16;
    return a;
}
void bgn_adapter_free(WGPUAdapter a) {
    a->mtl = nil;
    bgn_instance_unref(a->instance);
    free(a);
}

/* An Apple7 (M1) or newer GPU, or the one a virtual machine on such a Mac gets, which says it is an Apple5 and a Mac2. */
static NSArray<id<MTLDevice>> *usable_devices(void) {
    NSMutableArray *out = [NSMutableArray new];
    for (id<MTLDevice> m in MTLCopyAllDevices())
        if ([m supportsFamily:MTLGPUFamilyApple7] || [m supportsFamily:MTLGPUFamilyMac2]) [out addObject:m];
    return out;
}

WGPUFuture wgpuInstanceRequestAdapter(WGPUInstance i, WGPURequestAdapterOptions const *o, WGPURequestAdapterCallbackInfo cb) {
    NEED(i, "instance");
    if (!cb.callback) bgn_panic("wgpuInstanceRequestAdapter: invalid callback");
    const char *why = NULL;
    WGPUAdapter a = NULL;
    if (o && o->backendType > WGPUBackendType_OpenGLES) bgn_panic("invalid backend type: 0x%08X", (unsigned)o->backendType);
    if (!i->metal || (o && o->backendType != WGPUBackendType_Undefined && o->backendType != WGPUBackendType_Metal)) why = "No suitable graphics adapter found; only the Metal backend is available";
    else if (o && o->forceFallbackAdapter) why = "No suitable graphics adapter found; metal found no fallback adapters";
    else @autoreleasepool {
        id<MTLDevice> best = nil;
        for (id<MTLDevice> m in usable_devices())
            if (!best || (o && o->powerPreference == WGPUPowerPreference_LowPower && m.lowPower && !best.lowPower)) best = m;
        if (best) a = adapter_new(i, best);
        else why = "No suitable graphics adapter found; this library needs an Apple silicon GPU";
    }
    WGPURequestAdapterStatus st = a ? WGPURequestAdapterStatus_Success : WGPURequestAdapterStatus_Unavailable;
    cb.callback(st, a, bgn_sv(why ? why : ""), cb.userdata1, cb.userdata2);
    return (WGPUFuture){0};
}

size_t wgpuInstanceEnumerateAdapters(WGPUInstance i, WGPUInstanceEnumerateAdapterOptions const *o, WGPUAdapter *out) {
    NEED(i, "instance");
    if (!i->metal || (o && o->backends != WGPUInstanceBackend_All && !(o->backends & WGPUInstanceBackend_Metal))) return 0;
    @autoreleasepool {
        NSArray<id<MTLDevice>> *all = usable_devices();
        if (out) for (NSUInteger k = 0; k < all.count; k++) out[k] = adapter_new(i, all[k]);
        return all.count;
    }
}

void wgpuAdapterGetFeatures(WGPUAdapter a, WGPUSupportedFeatures *f) { NEED(a, "adapter"); list_features(__func__, &a->features, f); }
WGPUBool wgpuAdapterHasFeature(WGPUAdapter a, WGPUFeatureName f) { NEED(a, "adapter"); return bgn_has(&a->features, f); }
WGPUStatus wgpuAdapterGetLimits(WGPUAdapter a, WGPULimits *l) { NEED(a, "adapter"); return get_limits(__func__, &a->limits, &a->native, l); }

static WGPUStringView owned(const char *s) { return (WGPUStringView){strdup(s), strlen(s)}; }
WGPUStatus wgpuAdapterGetInfo(WGPUAdapter a, WGPUAdapterInfo *info) {
    NEED(a, "adapter");
    NEED(info, "return pointer \"info\"");
    @autoreleasepool {
        info->vendor = owned("");
        info->architecture = owned("");
        info->device = owned(a->mtl.name.UTF8String);
        info->description = owned("");
        info->backendType = WGPUBackendType_Metal;
        info->adapterType = a->mtl.hasUnifiedMemory ? WGPUAdapterType_IntegratedGPU : WGPUAdapterType_DiscreteGPU;
        info->vendorID = 0;
        info->deviceID = 0;
    }
    return WGPUStatus_Success;
}
void wgpuAdapterInfoFreeMembers(WGPUAdapterInfo i) {
    free((void *)i.vendor.data);
    free((void *)i.architecture.data);
    free((void *)i.device.data);
    free((void *)i.description.data);
}

/* ---- Device ----------------------------------------------------------------------------------------------- */
/* The official library has no equivalent for the others and ignores them too. */
static bool known_feature(uint32_t f) {
    if (f == WGPUFeatureName_Subgroups || f == WGPUFeatureName_TextureFormatsTier1 || f == WGPUFeatureName_TextureFormatsTier2) return false;
    return (f >= 1 && f <= WGPUFeatureName_PrimitiveIndex) || (f >= WGPUNativeFeature_Immediates && f <= WGPUNativeFeature_MemoryDecorationVolatile);
}

static WGPUDevice device_new(WGPUAdapter a, const WGPUDeviceDescriptor *desc, char **why) {
    BgnFeatures want = {0};
    WGPULimits limits = {0};
    WGPUNativeLimits native = default_native;
    default_limits(&a->limits, &limits);
    if (desc) {
        for (size_t k = 0; k < desc->requiredFeatureCount; k++) {
            uint32_t f = desc->requiredFeatures[k];
            if (f == WGPUFeatureName_CoreFeaturesAndLimits) continue;
            if (!known_feature(f)) { bgn_log(WGPULogLevel_Warn, "wgpuAdapterRequestDevice: feature 0x%x is not known here and is ignored", f); continue; }
            if (!bgn_has(&a->features, f)) { *why = bgn_format_text("Unsupported features were requested: 0x%x", f); return NULL; }
            add(&want, f);
        }
        const WGPULimits *l = desc->requiredLimits;
        if (l) {
#define X(f, x, y, s) \
            if (l->f != (__typeof__(l->f))~0ull) limits.f = l->f; \
            if ((s) ? limits.f < a->limits.f : limits.f > a->limits.f) { *why = bgn_format_text("Limit '" #f "' value %llu is better than allowed %llu", (unsigned long long)limits.f, (unsigned long long)a->limits.f); return NULL; }
            LIMITS(X)
#undef X
            const WGPUNativeLimits *n = (const void *)bgn_chain(l->nextInChain, WGPUSType_NativeLimits);
            if (n) {
#define X(f) \
                if (n->f != WGPU_LIMIT_U32_UNDEFINED) native.f = n->f; \
                if (native.f > a->native.f) { *why = bgn_format_text("Limit '" #f "' value %u is better than allowed %u", native.f, a->native.f); return NULL; }
                NATIVE_LIMITS(X)
#undef X
            }
        }
    }
    WGPUDevice d = bgn_calloc(1, sizeof *d);
    @autoreleasepool {
        d->mtl = a->mtl;
        d->mq = [a->mtl newCommandQueueWithMaxCommandBufferCount:4096];
        if (!d->mq) { free(d); *why = bgn_format_text("Metal could not create a command queue"); return NULL; }
        d->samplers = [NSMutableDictionary new];
        d->depth_states = [NSMutableDictionary new];
        d->libraries = [NSMutableDictionary new];
        d->no_depth = [d->mtl newDepthStencilStateWithDescriptor:[MTLDepthStencilDescriptor new]];
        if (desc) d->label = bgn_sv_dup(desc->label);
        if (desc && bgn_sv_len(desc->defaultQueue.label)) d->mq.label = [[NSString alloc] initWithBytes:desc->defaultQueue.label.data length:bgn_sv_len(desc->defaultQueue.label) encoding:NSUTF8StringEncoding];
    }
    atomic_store(&d->refs, 1);
    atomic_store(&d->inner, 1);
    atomic_fetch_add(&bgn_live[BGN_DEVICE], 1);
    atomic_fetch_add(&bgn_live[BGN_QUEUE], 1);
    d->features = want;
    d->limits = limits;
    d->native = native;
    d->err_lock = d->life = d->cache_lock = OS_UNFAIR_LOCK_INIT;
    pthread_mutex_init(&d->qlock, NULL);
    pthread_mutex_init(&d->done_lock, NULL);
    pthread_cond_init(&d->done_cond, NULL);
    d->oldest = 1;
    d->running_tail = &d->running;
    d->queue.obj.kind = BGN_QUEUE;
    d->queue.obj.device = d;
    if (desc) {
        d->lost_cb = desc->deviceLostCallbackInfo;
        d->error_cb = desc->uncapturedErrorCallbackInfo;
        d->has_error_cb = desc->uncapturedErrorCallbackInfo.callback != NULL;
    } else {
        d->abort_on_lost = true;
    }
    d->instance = a->instance;
    wgpuInstanceAddRef(d->instance);
    os_unfair_lock_lock(&d->instance->lock);
    d->next_in_instance = d->instance->devices;
    d->instance->devices = d;
    os_unfair_lock_unlock(&d->instance->lock);
    return d;
}

WGPUFuture wgpuAdapterRequestDevice(WGPUAdapter a, WGPUDeviceDescriptor const *desc, WGPURequestDeviceCallbackInfo cb) {
    NEED(a, "adapter");
    if (!cb.callback) bgn_panic("wgpuAdapterRequestDevice: invalid callback");
    char *why = NULL;
    WGPUDevice d = device_new(a, desc, &why);
    cb.callback(d ? WGPURequestDeviceStatus_Success : WGPURequestDeviceStatus_Error, d, bgn_sv(why ? why : ""), cb.userdata1, cb.userdata2);
    free(why);
    return (WGPUFuture){0};
}

void wgpuDeviceAddRef(WGPUDevice d) { if (!d) bgn_panic("wgpuDeviceAddRef: NULL object"); atomic_fetch_add(&d->refs, 1); }

void wgpuDeviceRelease(WGPUDevice d) {
    if (!d) bgn_panic("wgpuDeviceRelease: NULL object");
    if (atomic_fetch_sub(&d->refs, 1) != 1) return;
    bgn_wait_for(d, atomic_load(&d->submitted));
    bgn_deliver(d);
    bgn_device_unref_inner(d);
}

void bgn_device_unref_inner(WGPUDevice d) {
    if (atomic_fetch_sub(&d->inner, 1) != 1) return;
    WGPUInstance i = d->instance;
    os_unfair_lock_lock(&i->lock);
    for (WGPUDevice *p = &i->devices; *p; p = &(*p)->next_in_instance)
        if (*p == d) { *p = d->next_in_instance; break; }
    os_unfair_lock_unlock(&i->lock);
    @autoreleasepool {
        bgn_queue_free(d);
        d->samplers = d->depth_states = d->libraries = nil;
        d->no_depth = nil;
        d->check = d->unwritten = nil;
        d->zeros = d->scratch = nil;
        d->mq = nil;
        d->mtl = nil;
    }
    for (uint32_t k = 0; k < d->nscopes; k++) free(d->scopes[k].message);
    free(d->scopes);
    free(d->graves);
    free(d->epochs);
    free(d->label);
    pthread_mutex_destroy(&d->qlock);
    pthread_mutex_destroy(&d->done_lock);
    pthread_cond_destroy(&d->done_cond);
    atomic_fetch_sub(&bgn_live[BGN_DEVICE], 1);
    atomic_fetch_sub(&bgn_live[BGN_QUEUE], 1);
    free(d);
    bgn_instance_unref(i);
}

/* As in the official library the lost callback is for failures only, not for this. */
void wgpuDeviceDestroy(WGPUDevice d) { NEED(d, "device"); atomic_store(&d->lost, true); }

void wgpuDeviceGetFeatures(WGPUDevice d, WGPUSupportedFeatures *f) { NEED(d, "device"); list_features(__func__, &d->features, f); }
WGPUBool wgpuDeviceHasFeature(WGPUDevice d, WGPUFeatureName f) { NEED(d, "device"); return bgn_has(&d->features, f); }
WGPUStatus wgpuDeviceGetLimits(WGPUDevice d, WGPULimits *l) { NEED(d, "device"); return get_limits(__func__, &d->limits, &d->native, l); }
void *wgpuDeviceGetNativeMetalDevice(WGPUDevice d) { NEED(d, "device"); return (__bridge void *)d->mtl; }

WGPUQueue wgpuDeviceGetQueue(WGPUDevice d) {
    NEED(d, "device");
    wgpuQueueAddRef(&d->queue);
    return &d->queue;
}
void wgpuQueueAddRef(WGPUQueue q) { /* every queue reference keeps the device's internals alive */
    if (!q) bgn_panic("wgpuQueueAddRef: NULL object");
    atomic_fetch_add(&q->obj.refs, 1);
    atomic_fetch_add(&q->obj.device->inner, 1);
}
void wgpuQueueRelease(WGPUQueue q) {
    if (!q) bgn_panic("wgpuQueueRelease: NULL object");
    atomic_fetch_sub(&q->obj.refs, 1);
    bgn_device_unref_inner(q->obj.device);
}
void *wgpuQueueGetNativeMetalCommandQueue(WGPUQueue q) { NEED(q, "queue"); return (__bridge void *)q->obj.device->mq; }
float wgpuQueueGetTimestampPeriod(WGPUQueue q) { NEED(q, "queue"); (void)q; return 1.0f; }

WGPUBool wgpuDeviceStartGraphicsDebuggerCapture(WGPUDevice d) {
    NEED(d, "device");
    @autoreleasepool {
        MTLCaptureManager *m = [MTLCaptureManager sharedCaptureManager];
        MTLCaptureDescriptor *c = [MTLCaptureDescriptor new];
        c.captureObject = d->mtl;
        NSError *e = nil;
        if ([m startCaptureWithDescriptor:c error:&e]) return true;
        bgn_log(WGPULogLevel_Error, "Failed to start capture: %s", e.localizedDescription.UTF8String);
        return false;
    }
}
void wgpuDeviceStopGraphicsDebuggerCapture(WGPUDevice d) {
    NEED(d, "device");
    (void)d;
    @autoreleasepool { [[MTLCaptureManager sharedCaptureManager] stopCapture]; }
}
