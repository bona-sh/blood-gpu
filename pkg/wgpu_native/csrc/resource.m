/* Buffers, textures, views, samplers and query sets. */
#include "bgn_internal.h"

static NSString *ns_label(const char *l) { return [NSString stringWithUTF8String:l]; }

/* ---- Buffers ----------------------------------------------------------------------------------- */
#define BUFFER_USAGES ((WGPUBufferUsage)0x3ff)

WGPUBuffer wgpuDeviceCreateBuffer(WGPUDevice d, WGPUBufferDescriptor const *desc) {
    NEED(d, "device");
    if (!desc) bgn_panic("wgpuDeviceCreateBuffer: invalid descriptor");
    const char *fn = "wgpuDeviceCreateBuffer";
    WGPUBuffer b = bgn_new(sizeof *b, BGN_BUFFER, d, desc->label);
    b->usage = desc->usage;
    b->size = desc->size;
    const char *label = bgn_label(b);
    b->obj.error = true;
    if (!bgn_alive(d, fn, label)) return b;
    WGPUBufferUsage map = desc->usage & (WGPUBufferUsage_MapRead | WGPUBufferUsage_MapWrite), other = desc->usage & ~map;
    if (!desc->usage || desc->usage & ~BUFFER_USAGES) {
        bgn_error(d, fn, label, "Invalid usage flags 0x%llx", (unsigned long long)desc->usage);
        return b;
    }
    if (desc->size > d->limits.maxBufferSize) {
        bgn_error(d, fn, label, "Buffer size %llu is greater than the maximum buffer size (%llu)", desc->size, d->limits.maxBufferSize);
        return b;
    }
    if (map && !bgn_feature(d, WGPUNativeFeature_MappablePrimaryBuffers) &&
        !((map == WGPUBufferUsage_MapRead && !(other & ~WGPUBufferUsage_CopyDst)) || (map == WGPUBufferUsage_MapWrite && !(other & ~WGPUBufferUsage_CopySrc)))) {
        bgn_error(d, fn, label, "Usage flags 0x%llx of a mappable buffer are not allowed: `MAP` usage can only be combined with the opposite `COPY`", (unsigned long long)desc->usage);
        return b;
    }
    if (desc->mappedAtCreation && desc->size % 4) {
        bgn_error(d, fn, label, "Buffers cannot be mapped at creation with a size (%llu) that is not a multiple of 4", desc->size);
        return b;
    }
    @autoreleasepool {
        /* Room behind the end: a zero-sized binding at offset == size must still be valid. */
        uint64_t length = MAX2(ALIGN_UP(desc->size, 4), 4) + (desc->usage & (WGPUBufferUsage_Vertex | WGPUBufferUsage_Index) ? 4 : 0);
        length = MIN2(length, d->mtl.maxBufferLength);
        MTLResourceOptions opt = map ? MTLResourceStorageModeShared : MTLResourceStorageModePrivate;
        if (map == WGPUBufferUsage_MapWrite) opt |= MTLResourceCPUCacheModeWriteCombined;
        b->mtl = [d->mtl newBufferWithLength:length options:opt];
        if (b->mtl && desc->mappedAtCreation && !map) b->map_staging = [d->mtl newBufferWithLength:MAX2(desc->size, 4) options:MTLResourceStorageModeShared];
        if (!b->mtl || (desc->mappedAtCreation && !map && !b->map_staging)) {
            b->mtl = nil;
            bgn_error_typed(d, WGPUErrorType_OutOfMemory, fn, label, "Not enough memory left for a buffer of %llu bytes", desc->size);
            return b;
        }
        if (*label) b->mtl.label = ns_label(label);
        if (desc->mappedAtCreation) {
            b->map_state = MAP_ACTIVE;
            b->map_mode = WGPUMapMode_Write;
            b->map_size = desc->size;
            b->map_ptr = (map ? b->mtl : b->map_staging).contents;
        }
    }
    b->obj.error = false;
    return b;
}

void bgn_buffer_free(WGPUBuffer b) {
    b->mtl = nil;
    b->map_staging = nil;
    free(b);
}

uint64_t wgpuBufferGetSize(WGPUBuffer b) { NEED(b, "buffer"); return b->size; }
WGPUBufferUsage wgpuBufferGetUsage(WGPUBuffer b) { NEED(b, "buffer"); return b->usage; }

/* qlock held. Moves a pending map of `b` to the list of finished ones as aborted. */
static void abort_map(WGPUDevice d, WGPUBuffer b, const char *why) {
    for (uint32_t i = 0; i < d->nmaps; i++)
        if (d->maps[i].buffer == b && !d->maps[i].status) {
            d->maps[i].status = WGPUMapAsyncStatus_Aborted;
            d->maps[i].message = why;
        }
}

void wgpuBufferAddRef(WGPUBuffer b) { if (!b) bgn_panic("wgpuBufferAddRef: NULL object"); bgn_ref(b); }
void wgpuBufferRelease(WGPUBuffer b) {
    if (!b) bgn_panic("wgpuBufferRelease: NULL object");
    if (!(b->usage & (WGPUBufferUsage_MapRead | WGPUBufferUsage_MapWrite))) { bgn_unref(b); return; }
    WGPUDevice d = b->obj.device;
    atomic_fetch_add(&d->inner, 1);
    pthread_mutex_lock(&d->qlock); /* so that `b` can't be freed, and its address reused, before abort_map looks for it */
    uint32_t refs = atomic_fetch_sub_explicit(&b->obj.refs, 1, memory_order_acq_rel);
    if (refs == 2) abort_map(d, b, "The buffer was released before the mapping finished"); /* the last one may be a pending map's */
    pthread_mutex_unlock(&d->qlock);
    if (refs == 1) bgn_retire(d, b);
    else if (refs == 2) bgn_deliver(d);
    bgn_device_unref_inner(d);
}

WGPUFuture wgpuBufferMapAsync(WGPUBuffer b, WGPUMapMode mode, size_t offset, size_t size, WGPUBufferMapCallbackInfo cb) {
    NEED(b, "buffer");
    const char *fn = "wgpuBufferMapAsync";
    WGPUDevice d = b->obj.device;
    if (mode != WGPUMapMode_Read && mode != WGPUMapMode_Write) bgn_panic("invalid map mode: 0x%llx", (unsigned long long)mode);
    uint64_t len = size == WGPU_WHOLE_MAP_SIZE ? (offset <= b->size ? b->size - offset : 0) : size;
    char *why = NULL;
    bool queued = false;
    pthread_mutex_lock(&d->qlock);
    WGPUBufferUsage need = mode == WGPUMapMode_Read ? WGPUBufferUsage_MapRead : WGPUBufferUsage_MapWrite;
    if (atomic_load(&d->lost)) why = bgn_format_text("Parent device is lost");
    else if (b->obj.error) why = bgn_format_text("Buffer with '%s' label is invalid", bgn_label(b));
    else if (b->obj.destroyed) why = bgn_format_text("Buffer with '%s' label has been destroyed", bgn_label(b));
    else if (offset % 8) why = bgn_format_text("Buffer offset %zu is not a multiple of 8", offset);
    else if (len % 4) why = bgn_format_text("Buffer range size %llu is not a multiple of 4", len);
    else if (!(b->usage & need)) why = bgn_format_text("Usage flags 0x%llx of Buffer with '%s' label do not contain required usage flags 0x%llx", (unsigned long long)b->usage, bgn_label(b), (unsigned long long)need);
    else if (offset > b->size || len > b->size - offset) why = bgn_format_text("Buffer access out of bounds: offset %zu + size %llu > buffer size %llu", offset, len, b->size);
    else if (b->map_state == MAP_ACTIVE) why = bgn_format_text("Buffer with '%s' label is already mapped", bgn_label(b));
    else if (b->map_state == MAP_PENDING) why = bgn_format_text("Buffer with '%s' label already has a map pending", bgn_label(b));
    if (!why) {
        if (atomic_load(&b->pending_write)) bgn_flush_pending(d);
        b->map_state = MAP_PENDING;
        b->map_mode = mode;
        b->map_offset = offset;
        b->map_size = len;
        bgn_ref(b);
        BGN_GROW(d->maps, d->nmaps, d->cmaps);
        d->maps[d->nmaps++] = (BgnMap){.buffer = b, .mode = mode, .offset = offset, .size = len, .submit = atomic_load(&b->last_submit), .cb = cb};
        queued = true;
    }
    pthread_mutex_unlock(&d->qlock);
    if (!queued) {
        if (cb.callback) cb.callback(WGPUMapAsyncStatus_Error, bgn_sv(why), cb.userdata1, cb.userdata2);
        bgn_error(d, fn, bgn_label(b), "%s", why);
        free(why);
    }
    return (WGPUFuture){0};
}

static void *mapped_range(WGPUBuffer b, const char *fn, size_t offset, size_t size) {
    if (!b) bgn_panic("%s: invalid buffer (NULL)", fn);
    WGPUDevice d = b->obj.device;
    pthread_mutex_lock(&d->qlock);
    uint64_t len = size != WGPU_WHOLE_MAP_SIZE ? size : offset <= b->size ? b->size - offset : 0;
    void *p = NULL;
    if (b->obj.error) bgn_log(WGPULogLevel_Error, "%s: Buffer with '%s' label is invalid", fn, bgn_label(b));
    else if (b->map_state != MAP_ACTIVE) bgn_log(WGPULogLevel_Error, "%s: Buffer with '%s' label is not mapped", fn, bgn_label(b));
    else if (offset % 8 || len % 4) bgn_log(WGPULogLevel_Error, "%s: offset %zu must be a multiple of 8 and size %llu a multiple of 4", fn, offset, len);
    else if (offset < b->map_offset || offset > b->map_offset + b->map_size || len > b->map_offset + b->map_size - offset)
        bgn_log(WGPULogLevel_Error, "%s: range %zu+%llu is outside the mapped range %llu+%llu", fn, offset, len, b->map_offset, b->map_size);
    else p = b->map_ptr + offset;
    pthread_mutex_unlock(&d->qlock);
    return p;
}
void const *wgpuBufferGetConstMappedRange(WGPUBuffer b, size_t offset, size_t size) { return mapped_range(b, "wgpuBufferGetConstMappedRange", offset, size); }
void *wgpuBufferGetMappedRange(WGPUBuffer b, size_t offset, size_t size) { return mapped_range(b, "wgpuBufferGetMappedRange", offset, size); }

/* qlock held */
static void unmap(WGPUDevice d, WGPUBuffer b) {
    if (b->map_state == MAP_PENDING) abort_map(d, b, "The buffer was unmapped before the mapping finished");
    if (b->map_staging) {
        if (!b->obj.destroyed && b->map_size) {
            BgnRec *r = bgn_pending(d);
            [bgn_rec_blit(r) copyFromBuffer:b->map_staging sourceOffset:0 toBuffer:b->mtl destinationOffset:0 size:b->map_size];
            atomic_store(&b->pending_write, true);
            bgn_rec_use(r, b);
        }
        bgn_retire_id(d, b->map_staging);
        b->map_staging = nil;
    }
    b->map_state = MAP_NONE;
    b->map_ptr = NULL;
}

void wgpuBufferUnmap(WGPUBuffer b) {
    NEED(b, "buffer");
    WGPUDevice d = b->obj.device;
    if (b->obj.error) { bgn_error(d, "wgpuBufferUnmap", bgn_label(b), "Buffer with '%s' label is invalid", bgn_label(b)); return; }
    pthread_mutex_lock(&d->qlock);
    bool mapped = b->map_state != MAP_NONE, dead = b->obj.destroyed;
    if (mapped) unmap(d, b);
    pthread_mutex_unlock(&d->qlock);
    if (dead) bgn_error(d, "wgpuBufferUnmap", bgn_label(b), "Buffer with '%s' label has been destroyed", bgn_label(b));
    else if (!mapped) bgn_error(d, "wgpuBufferUnmap", bgn_label(b), "Buffer with '%s' label is not mapped", bgn_label(b));
    else bgn_deliver(d);
}

void wgpuBufferDestroy(WGPUBuffer b) {
    NEED(b, "buffer");
    WGPUDevice d = b->obj.device;
    pthread_mutex_lock(&d->qlock);
    if (!atomic_exchange(&b->obj.destroyed, true)) {
        if (b->map_state != MAP_NONE) unmap(d, b);
        bgn_retire_mtl(b);
    }
    pthread_mutex_unlock(&d->qlock);
    bgn_deliver(d);
}

/* ---- Textures ---------------------------------------------------------------------------------- */
static uint32_t max_mips(const WGPUTextureDescriptor *t) {
    if (t->dimension == WGPUTextureDimension_1D) return 1;
    uint32_t m = MAX2(t->size.width, t->size.height), n = 0;
    if (t->dimension == WGPUTextureDimension_3D) m = MAX2(m, t->size.depthOrArrayLayers);
    while (m) { n++; m >>= 1; }
    return MIN2(n, 16);
}

static bool format_enabled(WGPUDevice d, const char *fn, const char *label, WGPUTextureFormat f) {
    const BgnFormat *t = bgn_format(f);
    if (!t) {
        if (f == WGPUTextureFormat_Undefined) bgn_panic("%s: invalid texture format: Undefined", fn);
        bgn_error(d, fn, label, "Texture format 0x%x is not supported", (unsigned)f);
        return false;
    }
    if (t->feature && !bgn_feature(d, t->feature)) {
        bgn_error(d, fn, label, "Texture format %s can't be used due to missing features: 0x%x", t->name, t->feature);
        return false;
    }
    return true;
}

/* NULL when the descriptor is fine. */
static char *texture_problem(WGPUDevice d, const WGPUTextureDescriptor *t) {
    const BgnFormat *f = bgn_format(t->format);
    const WGPULimits *l = &d->limits;
    uint32_t w = t->size.width, h = t->size.height, z = t->size.depthOrArrayLayers;
    bool is1 = t->dimension == WGPUTextureDimension_1D, is3 = t->dimension == WGPUTextureDimension_3D;
    uint32_t mw = is1 ? l->maxTextureDimension1D : is3 ? l->maxTextureDimension3D : l->maxTextureDimension2D;
    uint32_t mh = is1 ? 1 : mw, mz = is1 ? 1 : is3 ? mw : l->maxTextureArrayLayers;
    if (!t->usage || t->usage & ~(WGPUTextureUsage)0x3f) return bgn_format_text("Invalid usage flags 0x%llx", (unsigned long long)t->usage);
    if (!w || !h || !z) return bgn_format_text("Dimension %s is zero", !w ? "X" : !h ? "Y" : "Z");
    if (w > mw) return bgn_format_text("Dimension X value %u exceeds the limit of %u", w, mw);
    if (h > mh) return bgn_format_text("Dimension Y value %u exceeds the limit of %u", h, mh);
    if (z > mz) return bgn_format_text("Dimension Z value %u exceeds the limit of %u", z, mz);
    if (!t->sampleCount || t->sampleCount > (t->dimension == WGPUTextureDimension_2D ? 32 : 1) || t->sampleCount & (t->sampleCount - 1))
        return bgn_format_text("Sample count %u is invalid", t->sampleCount);
    if (t->dimension != WGPUTextureDimension_2D && !(f->aspects & ASPECT_COLOR)) return bgn_format_text("Depth texture (%s) can't be created as anything but 2D", f->name);
    if (is1 && bgn_format_compressed(f)) return bgn_format_text("Compressed texture (%s) can't be created as 1D", f->name);
    if (is1 && t->usage & WGPUTextureUsage_RenderAttachment) return bgn_format_text("Texture usage RENDER_ATTACHMENT is not allowed on a texture of type D1");
    if (w % f->bw) return bgn_format_text("Width %u is not a multiple of %s's block width (%u)", w, f->name, f->bw);
    if (h % f->bh) return bgn_format_text("Height %u is not a multiple of %s's block height (%u)", h, f->name, f->bh);
    if (is3 && bgn_format_compressed(f)) {
        uint32_t need = f->feature == WGPUFeatureName_TextureCompressionBC ? WGPUFeatureName_TextureCompressionBCSliced3D
                      : f->feature == WGPUFeatureName_TextureCompressionASTC ? WGPUFeatureName_TextureCompressionASTCSliced3D : 0;
        if (!need || !bgn_feature(d, need)) return bgn_format_text("Texture format %s can't be used for a 3D texture", f->name);
    }
    uint32_t mm = max_mips(t);
    if (!t->mipLevelCount || t->mipLevelCount > mm) return bgn_format_text("Texture descriptor mip level count %u is invalid, maximum allowed is %u", t->mipLevelCount, mm);
    if (t->usage & WGPUTextureUsage_TransientAttachment && t->usage != (WGPUTextureUsage_TransientAttachment | WGPUTextureUsage_RenderAttachment))
        return bgn_format_text("TRANSIENT textures must have the usages TRANSIENT and RENDER_ATTACHMENT only, not 0x%llx", (unsigned long long)t->usage);
    uint32_t fl = bgn_format_flags(d, t->format);
    if (t->sampleCount > 1) {
        if (t->mipLevelCount != 1) return bgn_format_text("Texture descriptor mip level count %u is invalid, maximum allowed is 1 for a multisampled texture", t->mipLevelCount);
        if (z != 1) return bgn_format_text("Multisampled texture depth or array layers must be 1, got %u", z);
        if (t->usage & WGPUTextureUsage_StorageBinding) return bgn_format_text("Multisampled textures can't have STORAGE_BINDING usage");
        if (!(t->usage & WGPUTextureUsage_RenderAttachment)) return bgn_format_text("Multisampled textures must have RENDER_ATTACHMENT usage");
        if (!(fl & FMT_MSAA)) return bgn_format_text("Format %s does not support multisampling", f->name);
        if (!bgn_samples_ok(d, t->sampleCount)) return bgn_format_text("Sample count %u is not supported by format %s on this device", t->sampleCount, f->name);
    }
    if (t->usage & WGPUTextureUsage_RenderAttachment && !(fl & FMT_RENDER)) return bgn_format_text("Texture usages RENDER_ATTACHMENT are not allowed on a texture of type %s", f->name);
    if (t->usage & WGPUTextureUsage_StorageBinding && !(fl & (FMT_ST_R | FMT_ST_W | FMT_ST_RW))) return bgn_format_text("Texture usages STORAGE_BINDING are not allowed on a texture of type %s", f->name);
    for (size_t i = 0; i < t->viewFormatCount; i++)
        if (t->viewFormats[i] != t->format && t->viewFormats[i] != bgn_format_srgb_flip(t->format))
            return bgn_format_text("The view format %s is not compatible with texture format %s, only changing srgb-ness is allowed.", bgn_format_name(t->viewFormats[i]), f->name);
    return NULL;
}

static MTLTextureUsage metal_usage(WGPUDevice d, const WGPUTextureDescriptor *t, const BgnFormat *f) {
    WGPUTextureUsage u = t->usage;
    bool d2 = t->dimension == WGPUTextureDimension_2D;
    MTLTextureUsage m = 0;
    if (u & WGPUTextureUsage_RenderAttachment) m |= MTLTextureUsageRenderTarget;
    if (u & WGPUTextureUsage_TextureBinding) m |= MTLTextureUsageShaderRead;
    if (u & WGPUTextureUsage_StorageBinding) m |= MTLTextureUsageShaderRead | ((f->flags | f->extra) & FMT_ST_W ? MTLTextureUsageShaderWrite : 0);
    if (!(f->aspects & ASPECT_COLOR)) {
        if (d2) m |= MTLTextureUsageRenderTarget; /* cleared with a render pass */
        if (f->aspects == (ASPECT_DEPTH | ASPECT_STENCIL)) m |= MTLTextureUsagePixelFormatView;
    } else if (d2 && !(u & WGPUTextureUsage_CopyDst) && bgn_format_flags(d, t->format) & FMT_RENDER) {
        /* wgpu asks for this to be able to clear the texture. It isn't only that: the GPU works up to twice as
         * fast on a storage texture that is a render target too. */
        m |= MTLTextureUsageRenderTarget;
    }
    return m;
}

WGPUTexture wgpuDeviceCreateTexture(WGPUDevice d, WGPUTextureDescriptor const *desc) {
    NEED(d, "device");
    if (!desc) bgn_panic("wgpuDeviceCreateTexture: invalid descriptor");
    const char *fn = "wgpuDeviceCreateTexture";
    WGPUTextureDescriptor t = *desc;
    if (t.dimension == WGPUTextureDimension_Undefined) t.dimension = WGPUTextureDimension_2D;
    if (t.dimension > WGPUTextureDimension_3D) bgn_panic("%s: invalid texture dimension: %u", fn, (unsigned)t.dimension);
    WGPUTexture x = bgn_new(sizeof *x, BGN_TEXTURE, d, t.label);
    x->usage = t.usage;
    x->dim = t.dimension;
    x->format = t.format;
    x->size = t.size;
    x->mips = t.mipLevelCount;
    x->samples = t.sampleCount;
    x->fmt = bgn_format(t.format);
    x->obj.error = true;
    const char *label = bgn_label(x);
    if (!bgn_alive(d, fn, label) || !format_enabled(d, fn, label, t.format)) return x;
    char *why = texture_problem(d, &t);
    if (why) {
        bgn_error(d, fn, label, "%s", why);
        free(why);
        return x;
    }
    @autoreleasepool {
        MTLTextureDescriptor *m = [MTLTextureDescriptor new];
        bool d2 = t.dimension == WGPUTextureDimension_2D;
        if (d2) {
            m.textureType = t.sampleCount > 1 ? MTLTextureType2DMultisample : t.size.depthOrArrayLayers > 1 ? MTLTextureType2DArray : MTLTextureType2D;
            m.arrayLength = t.size.depthOrArrayLayers;
            m.sampleCount = t.sampleCount;
        } else {
            m.textureType = t.dimension == WGPUTextureDimension_1D ? MTLTextureType1D : MTLTextureType3D;
            m.depth = t.size.depthOrArrayLayers;
        }
        m.width = t.size.width;
        m.height = t.size.height;
        m.mipmapLevelCount = t.mipLevelCount;
        m.pixelFormat = x->fmt->mtl;
        m.usage = metal_usage(d, &t, x->fmt);
        m.storageMode = t.usage & WGPUTextureUsage_TransientAttachment ? MTLStorageModeMemoryless : MTLStorageModePrivate;
        x->mtl = [d->mtl newTextureWithDescriptor:m];
        if (!x->mtl) {
            bgn_error_typed(d, WGPUErrorType_OutOfMemory, fn, label, "Not enough memory left for the texture");
            return x;
        }
        if (*label) x->mtl.label = ns_label(label);
    }
    if (t.viewFormatCount) {
        x->nview_formats = (uint32_t)t.viewFormatCount;
        x->view_formats = bgn_calloc(t.viewFormatCount, sizeof *x->view_formats);
        memcpy(x->view_formats, t.viewFormats, t.viewFormatCount * sizeof *x->view_formats);
    }
    if (!(t.usage & WGPUTextureUsage_TransientAttachment)) {
        uint32_t n = x->mips * bgn_layers(x);
        x->init = bgn_calloc(n, 1);
        atomic_store(&x->uninit, n);
    }
    x->obj.error = false;
    return x;
}

void bgn_texture_free(WGPUTexture t) {
    t->mtl = nil;
    t->drawable = nil;
    free(t->view_formats);
    free(t->init);
    free(t);
}

void wgpuTextureDestroy(WGPUTexture t) {
    NEED(t, "texture");
    WGPUDevice d = t->obj.device;
    pthread_mutex_lock(&d->qlock);
    if (!atomic_exchange(&t->obj.destroyed, true)) {
        bgn_retire_mtl(t);
    }
    pthread_mutex_unlock(&d->qlock);
}

uint32_t wgpuTextureGetWidth(WGPUTexture t) { NEED(t, "texture"); return t->size.width; }
uint32_t wgpuTextureGetHeight(WGPUTexture t) { NEED(t, "texture"); return t->size.height; }
uint32_t wgpuTextureGetDepthOrArrayLayers(WGPUTexture t) { NEED(t, "texture"); return t->size.depthOrArrayLayers; }
WGPUTextureDimension wgpuTextureGetDimension(WGPUTexture t) { NEED(t, "texture"); return t->dim; }
WGPUTextureFormat wgpuTextureGetFormat(WGPUTexture t) { NEED(t, "texture"); return t->format; }
uint32_t wgpuTextureGetMipLevelCount(WGPUTexture t) { NEED(t, "texture"); return t->mips; }
uint32_t wgpuTextureGetSampleCount(WGPUTexture t) { NEED(t, "texture"); return t->samples; }
WGPUTextureUsage wgpuTextureGetUsage(WGPUTexture t) { NEED(t, "texture"); return t->usage; }
void *wgpuTextureGetNativeMetalTexture(WGPUTexture t) { NEED(t, "texture"); return t->obj.destroyed ? NULL : (__bridge void *)t->mtl; }

/* ---- Views -------------------------------------------------------------------------------------- */
static WGPUTextureFormat aspect_format(WGPUTextureFormat f, uint32_t aspects) {
    if (f == WGPUTextureFormat_Depth24PlusStencil8) return aspects == ASPECT_DEPTH ? WGPUTextureFormat_Depth24Plus : aspects == ASPECT_STENCIL ? WGPUTextureFormat_Stencil8 : f;
    if (f == WGPUTextureFormat_Depth32FloatStencil8) return aspects == ASPECT_DEPTH ? WGPUTextureFormat_Depth32Float : aspects == ASPECT_STENCIL ? WGPUTextureFormat_Stencil8 : f;
    return f;
}

static const char *dim_name(WGPUTextureViewDimension d) {
    static const char *const n[] = {"Undefined", "D1", "D2", "D2Array", "Cube", "CubeArray", "D3"};
    return d < COUNT_OF(n) ? n[d] : "?";
}

static char *view_problem(WGPUTexture t, const WGPUTextureViewDescriptor *desc, WGPUTextureView v) {
    WGPUDevice d = t->obj.device;
    if (t->obj.error) return bgn_format_text("Texture with '%s' label is invalid", bgn_label(t));
    if (t->obj.destroyed) return bgn_format_text("Texture with '%s' label has been destroyed", bgn_label(t));
    if (desc->usage & ~t->usage) return bgn_format_text("Texture view usage 0x%llx is not a subset of the texture's usage 0x%llx", (unsigned long long)desc->usage, (unsigned long long)t->usage);
    const BgnFormat *vf = bgn_format(v->format);
    if (!vf) return bgn_format_text("Texture view format 0x%x is not supported", (unsigned)v->format);
    if (vf->feature && !bgn_feature(d, vf->feature)) return bgn_format_text("Texture format %s can't be used due to missing features: 0x%x", vf->name, vf->feature);
    uint32_t fl = bgn_format_flags(d, v->format);
    if (v->usage & WGPUTextureUsage_RenderAttachment && !(fl & FMT_RENDER)) return bgn_format_text("The texture view format %s is not renderable", vf->name);
    if (v->usage & WGPUTextureUsage_StorageBinding && !(fl & (FMT_ST_R | FMT_ST_W | FMT_ST_RW))) return bgn_format_text("The texture view format %s is not storage bindable", vf->name);
    if (!v->aspects) return bgn_format_text("Requested aspect is not in the source texture format %s", t->fmt->name);
    bool ok = v->format == t->format;
    if (desc->aspect == WGPUTextureAspect_All || desc->aspect == WGPUTextureAspect_Undefined) {
        for (uint32_t i = 0; i < t->nview_formats; i++) ok |= t->view_formats[i] == v->format;
    } else ok = v->format == aspect_format(t->format, v->aspects);
    if (!ok) return bgn_format_text("Trying to create a view of format %s of a texture with format %s, but this view format is not present in the texture's viewFormat array", vf->name, t->fmt->name);
    if (t->samples > 1 && v->dim != WGPUTextureViewDimension_2D) return bgn_format_text("Texture view dimension `%s` cannot be used with multisampled textures", dim_name(v->dim));
    WGPUTextureDimension base = v->dim == WGPUTextureViewDimension_1D ? WGPUTextureDimension_1D : v->dim == WGPUTextureViewDimension_3D ? WGPUTextureDimension_3D : WGPUTextureDimension_2D;
    if (base != t->dim) return bgn_format_text("Invalid texture view dimension `%s` with texture of dimension %u", dim_name(v->dim), (unsigned)t->dim);
    if ((v->dim == WGPUTextureViewDimension_1D || v->dim == WGPUTextureViewDimension_2D || v->dim == WGPUTextureViewDimension_3D) && v->layers != 1)
        return bgn_format_text("Invalid texture view array layer count: %u for dimension %s", v->layers, dim_name(v->dim));
    if (v->dim == WGPUTextureViewDimension_Cube && v->layers != 6) return bgn_format_text("Invalid texture depth `%u` for texture view of dimension `Cubemap`. Cubemap views must use images of size 6.", v->layers);
    if (v->dim == WGPUTextureViewDimension_CubeArray && v->layers % 6) return bgn_format_text("Invalid texture depth `%u` for texture view of dimension `CubemapArray`. Cubemap views must use images with sizes which are a multiple of 6.", v->layers);
    if ((v->dim == WGPUTextureViewDimension_Cube || v->dim == WGPUTextureViewDimension_CubeArray) && t->size.width != t->size.height) return bgn_format_text("Source texture width and height must be equal for a texture view of dimension `Cube`/`CubeArray`");
    if (!v->mips) return bgn_format_text("Mip level count is 0");
    if (v->mip >= t->mips || v->mips > t->mips - v->mip) return bgn_format_text("TextureView mip level count + base mip level %u + %u must be <= Texture mip level count %u", v->mip, v->mips, t->mips);
    if (!v->layers) return bgn_format_text("Array layer count is 0");
    if (v->layer >= bgn_layers(t) || v->layers > bgn_layers(t) - v->layer) return bgn_format_text("TextureView array layer count + base array layer %u + %u must be <= Texture depth/array layer count %u", v->layer, v->layers, bgn_layers(t));
    return NULL;
}

WGPUTextureView wgpuTextureCreateView(WGPUTexture t, WGPUTextureViewDescriptor const *desc) {
    NEED(t, "texture");
    static const WGPUTextureViewDescriptor whole = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
    const char *fn = "wgpuTextureCreateView";
    if (!desc) desc = &whole;
    if (!desc->mipLevelCount) bgn_panic("%s: invalid mipLevelCount", fn);
    if (!desc->arrayLayerCount) bgn_panic("%s: invalid arrayLayerCount", fn);
    WGPUDevice d = t->obj.device;
    WGPUTextureView v = bgn_new(sizeof *v, BGN_TEXTURE_VIEW, d, desc->label);
    bgn_ref(t);
    v->tex = t;
    v->obj.error = true;
    if (!bgn_alive(d, fn, bgn_label(v))) return v;
    v->aspects = t->fmt ? bgn_aspect_mask(t->fmt, desc->aspect) : 0;
    v->format = desc->format != WGPUTextureFormat_Undefined ? desc->format : aspect_format(t->format, v->aspects);
    v->dim = desc->dimension != WGPUTextureViewDimension_Undefined ? desc->dimension
           : t->dim == WGPUTextureDimension_1D ? WGPUTextureViewDimension_1D
           : t->dim == WGPUTextureDimension_3D ? WGPUTextureViewDimension_3D
           : t->size.depthOrArrayLayers == 1 ? WGPUTextureViewDimension_2D : WGPUTextureViewDimension_2DArray;
    v->mip = desc->baseMipLevel;
    v->mips = desc->mipLevelCount != WGPU_MIP_LEVEL_COUNT_UNDEFINED ? desc->mipLevelCount : t->mips > v->mip ? t->mips - v->mip : 0;
    v->layer = desc->baseArrayLayer;
    bool many = v->dim == WGPUTextureViewDimension_2DArray || v->dim == WGPUTextureViewDimension_CubeArray;
    v->layers = desc->arrayLayerCount != WGPU_ARRAY_LAYER_COUNT_UNDEFINED ? desc->arrayLayerCount
              : v->dim == WGPUTextureViewDimension_Cube ? 6 : !many ? 1 : bgn_layers(t) > v->layer ? bgn_layers(t) - v->layer : 0;
    /* wgpu-native drops the storage bit, which leaves such a view all usages of its texture. Programs depend on it. */
    v->usage = desc->usage & ~(WGPUTextureUsage)WGPUTextureUsage_StorageBinding ? desc->usage : t->usage;
    char *why = view_problem(t, desc, v);
    if (why) {
        bgn_error(d, fn, bgn_label(v), "%s", why);
        free(why);
        return v;
    }
    /* Attachments use the texture itself with a level and slice, unless the format differs. */
    bool bound = v->usage & (WGPUTextureUsage_TextureBinding | WGPUTextureUsage_StorageBinding);
    if (bound || v->format != aspect_format(t->format, v->aspects)) @autoreleasepool {
        static const MTLTextureType types[] = {MTLTextureType2D, MTLTextureType1D, MTLTextureType2D, MTLTextureType2DArray, MTLTextureTypeCube, MTLTextureTypeCubeArray, MTLTextureType3D};
        os_unfair_lock_lock(&d->life); /* another thread may be destroying the texture */
        id<MTLTexture> base = t->mtl;
        os_unfair_lock_unlock(&d->life);
        if (!base) { bgn_error(d, fn, bgn_label(v), "Texture with '%s' label has been destroyed", bgn_label(t)); return v; }
        MTLTextureType type = t->samples > 1 ? MTLTextureType2DMultisample : types[v->dim];
        MTLPixelFormat pf = bgn_format(v->format)->mtl;
        if (t->fmt->aspects == (ASPECT_DEPTH | ASPECT_STENCIL)) pf = v->aspects == ASPECT_STENCIL ? MTLPixelFormatX32_Stencil8 : t->fmt->mtl;
        if (pf == t->fmt->mtl && type == base.textureType && v->mips == t->mips && v->layers == bgn_layers(t)) v->mtl = base;
        else v->mtl = [base newTextureViewWithPixelFormat:pf textureType:type levels:NSMakeRange(v->mip, v->mips) slices:NSMakeRange(v->layer, v->layers)];
        if (!v->mtl) { bgn_error_typed(d, WGPUErrorType_OutOfMemory, fn, bgn_label(v), "Metal could not create the texture view"); return v; }
        if (v->obj.label && v->mtl != base) v->mtl.label = ns_label(v->obj.label);
    }
    v->obj.error = false;
    return v;
}

void bgn_view_free(WGPUTextureView v) {
    v->mtl = nil;
    WGPUTexture t = v->tex;
    free(v);
    bgn_unref(t);
}

/* ---- Samplers ------------------------------------------------------------------------------------ */
typedef struct { uint32_t u, v, w, mag, min, mip, compare, aniso, border; float lo, hi; } SamplerKey;

static MTLSamplerAddressMode address(uint32_t m, uint32_t border) {
    switch (m) {
    case 0: case WGPUAddressMode_ClampToEdge: return MTLSamplerAddressModeClampToEdge;
    case WGPUAddressMode_Repeat: return MTLSamplerAddressModeRepeat;
    case WGPUAddressMode_MirrorRepeat: return MTLSamplerAddressModeMirrorRepeat;
    case WGPUNativeAddressMode_ClampToBorder: return border == WGPUSamplerBorderColor_Zero ? MTLSamplerAddressModeClampToZero : MTLSamplerAddressModeClampToBorderColor;
    default: bgn_panic("invalid address mode for sampler descriptor: %u", m);
    }
}

WGPUSampler wgpuDeviceCreateSampler(WGPUDevice d, WGPUSamplerDescriptor const *desc) {
    NEED(d, "device");
    static const WGPUSamplerDescriptor plain = WGPU_SAMPLER_DESCRIPTOR_INIT;
    const char *fn = "wgpuDeviceCreateSampler";
    if (!desc) desc = &plain;
    WGPUSampler s = bgn_new(sizeof *s, BGN_SAMPLER, d, desc->label);
    const char *label = bgn_label(s);
    s->obj.error = true;
    if (!bgn_alive(d, fn, label)) return s;
    const WGPUSamplerDescriptorExtras *ex = (const void *)bgn_chain(desc->nextInChain, WGPUSType_SamplerDescriptorExtras);
    SamplerKey k = {desc->addressModeU, desc->addressModeV, desc->addressModeW, desc->magFilter == WGPUFilterMode_Linear, desc->minFilter == WGPUFilterMode_Linear,
                    desc->mipmapFilter == WGPUMipmapFilterMode_Linear, desc->compare, desc->maxAnisotropy, ex ? ex->samplerBorderColor : 0, desc->lodMinClamp, desc->lodMaxClamp};
    if (k.compare > WGPUCompareFunction_Always) bgn_panic("%s: invalid compare function: %u", fn, k.compare);
    uint32_t border_mode = WGPUNativeAddressMode_ClampToBorder;
    if ((k.u == border_mode || k.v == border_mode || k.w == border_mode) && !bgn_feature(d, WGPUNativeFeature_AddressModeClampToBorder)) {
        bgn_error(d, fn, label, "Features ADDRESS_MODE_CLAMP_TO_BORDER are required but not enabled on the device");
        return s;
    }
    if (k.border == WGPUSamplerBorderColor_Zero && !bgn_feature(d, WGPUNativeFeature_AddressModeClampToZero)) {
        bgn_error(d, fn, label, "Features ADDRESS_MODE_CLAMP_TO_ZERO are required but not enabled on the device");
        return s;
    }
    if (k.lo < 0) { bgn_error(d, fn, label, "Invalid lod_min_clamp: %g. Must be greater or equal to 0.0", k.lo); return s; }
    if (k.hi < k.lo) { bgn_error(d, fn, label, "Invalid lod_max_clamp: %g. Must be greater or equal to lod_min_clamp (which is %g).", k.hi, k.lo); return s; }
    if (k.aniso < 1) { bgn_error(d, fn, label, "Invalid anisotropic clamp: %u. Must be at least 1.", k.aniso); return s; }
    if (k.aniso != 1 && !(k.mag && k.min && k.mip)) {
        bgn_error(d, fn, label, "Invalid filter mode for %s: Nearest. When anisotropic clamp is not 1 (it is %u), all filter modes must be linear.", !k.min ? "minFilter" : !k.mag ? "magFilter" : "mipmapFilter", k.aniso);
        return s;
    }
    k.aniso = MIN2(k.aniso, 16);
    s->filtering = k.mag || k.min || k.mip;
    s->comparison = k.compare != 0;
    @autoreleasepool {
        NSData *key = [NSData dataWithBytes:&k length:sizeof k];
        os_unfair_lock_lock(&d->cache_lock);
        s->mtl = d->samplers[key];
        os_unfair_lock_unlock(&d->cache_lock);
        if (!s->mtl) {
            MTLSamplerDescriptor *m = [MTLSamplerDescriptor new];
            m.sAddressMode = address(k.u, k.border);
            m.tAddressMode = address(k.v, k.border);
            m.rAddressMode = address(k.w, k.border);
            m.magFilter = k.mag ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
            m.minFilter = k.min ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
            m.mipFilter = k.mip ? MTLSamplerMipFilterLinear : k.lo == 0 && k.hi == 0 ? MTLSamplerMipFilterNotMipmapped : MTLSamplerMipFilterNearest;
            m.maxAnisotropy = k.aniso;
            m.lodMinClamp = k.lo;
            m.lodMaxClamp = k.hi;
            if (k.compare) m.compareFunction = (MTLCompareFunction)(k.compare - 1);
            m.borderColor = k.border == WGPUSamplerBorderColor_OpaqueBlack ? MTLSamplerBorderColorOpaqueBlack
                          : k.border == WGPUSamplerBorderColor_OpaqueWhite ? MTLSamplerBorderColorOpaqueWhite : MTLSamplerBorderColorTransparentBlack;
            m.supportArgumentBuffers = bgn_feature(d, WGPUNativeFeature_TextureBindingArray);
            s->mtl = [d->mtl newSamplerStateWithDescriptor:m];
            if (!s->mtl) { bgn_error_typed(d, WGPUErrorType_OutOfMemory, fn, label, "Metal could not create the sampler"); return s; }
            os_unfair_lock_lock(&d->cache_lock);
            id<MTLSamplerState> other = d->samplers[key];
            if (other) s->mtl = other; else d->samplers[key] = s->mtl;
            os_unfair_lock_unlock(&d->cache_lock);
        }
    }
    s->obj.error = false;
    return s;
}

void bgn_sampler_free(WGPUSampler s) {
    s->mtl = nil;
    free(s);
}

/* ---- Query sets ----------------------------------------------------------------------------------- */
#define MAX_QUERIES 4096

WGPUQuerySet wgpuDeviceCreateQuerySet(WGPUDevice d, WGPUQuerySetDescriptor const *desc) {
    NEED(d, "device");
    if (!desc) bgn_panic("wgpuDeviceCreateQuerySet: invalid descriptor");
    const char *fn = "wgpuDeviceCreateQuerySet";
    uint32_t type = desc->type;
    if (type != WGPUQueryType_Occlusion && type != WGPUQueryType_Timestamp && type != WGPUNativeQueryType_PipelineStatistics) bgn_panic("%s: invalid query type: 0x%x", fn, type);
    WGPUQuerySet q = bgn_new(sizeof *q, BGN_QUERY_SET, d, desc->label);
    const char *label = bgn_label(q);
    q->type = desc->type;
    q->count = desc->count;
    q->obj.error = true;
    if (!bgn_alive(d, fn, label)) return q;
    if (type == WGPUNativeQueryType_PipelineStatistics) { bgn_error(d, fn, label, "Features PIPELINE_STATISTICS_QUERY are required but not enabled on the device"); return q; }
    if (type == WGPUQueryType_Timestamp && !bgn_feature(d, WGPUFeatureName_TimestampQuery)) { bgn_error(d, fn, label, "Features TIMESTAMP_QUERY are required but not enabled on the device"); return q; }
    if (!q->count) { bgn_error(d, fn, label, "QuerySets cannot be made with zero queries"); return q; }
    if (q->count > MAX_QUERIES) { bgn_error(d, fn, label, "%u is too many queries for a single QuerySet. QuerySets cannot be made more than %u queries.", q->count, MAX_QUERIES); return q; }
    @autoreleasepool {
        if (type == WGPUQueryType_Occlusion) {
            q->buf = [d->mtl newBufferWithLength:q->count * 8 options:MTLResourceStorageModePrivate];
        } else {
            MTLCounterSampleBufferDescriptor *m = [MTLCounterSampleBufferDescriptor new];
            for (id<MTLCounterSet> s in d->mtl.counterSets)
                if ([s.name isEqualToString:MTLCommonCounterSetTimestamp]) m.counterSet = s;
            m.sampleCount = q->count;
            m.storageMode = MTLStorageModeShared;
            if (*label) m.label = ns_label(label);
            NSError *e = nil;
            q->samples = [d->mtl newCounterSampleBufferWithDescriptor:m error:&e];
            q->written = bgn_calloc(q->count, sizeof *q->written);
        }
        if (!q->buf && !q->samples) { bgn_error_typed(d, WGPUErrorType_OutOfMemory, fn, label, "Metal could not create the query set"); return q; }
    }
    q->obj.error = false;
    return q;
}

void bgn_query_set_free(WGPUQuerySet q) {
    q->buf = nil;
    q->samples = nil;
    free(q->written);
    free(q);
}

void wgpuQuerySetDestroy(WGPUQuerySet q) { NEED(q, "query set"); atomic_store(&q->obj.destroyed, true); }
uint32_t wgpuQuerySetGetCount(WGPUQuerySet q) { NEED(q, "query set"); return q->count; }
WGPUQueryType wgpuQuerySetGetType(WGPUQuerySet q) { NEED(q, "query set"); return q->type; }
