/* Surfaces made from a CAMetalLayer. */
#include "bgn_internal.h"
#include <objc/message.h>

static const WGPUTextureFormat formats[] = {WGPUTextureFormat_BGRA8UnormSrgb, WGPUTextureFormat_BGRA8Unorm, WGPUTextureFormat_RGBA16Float, WGPUTextureFormat_RGB10A2Unorm};
static const WGPUPresentMode modes[] = {WGPUPresentMode_Fifo, WGPUPresentMode_Immediate};
static const WGPUCompositeAlphaMode alphas[] = {WGPUCompositeAlphaMode_Opaque, WGPUCompositeAlphaMode_Unpremultiplied};
#define REPORTED (WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc) /* what the official library lists */
#define USAGES (REPORTED | WGPUTextureUsage_CopyDst | WGPUTextureUsage_TextureBinding | WGPUTextureUsage_StorageBinding)

WGPUSurface wgpuInstanceCreateSurface(WGPUInstance i, WGPUSurfaceDescriptor const *desc) {
    NEED(i, "instance");
    (void)i;
    if (!desc) bgn_panic("wgpuInstanceCreateSurface: invalid descriptor");
    const WGPUSurfaceSourceMetalLayer *m = (const void *)bgn_chain(desc->nextInChain, WGPUSType_SurfaceSourceMetalLayer);
    if (!m) bgn_panic("wgpuInstanceCreateSurface: only WGPUSurfaceSourceMetalLayer is supported on macOS");
    id layer = (__bridge id)m->layer;
    if (![layer isKindOfClass:[CAMetalLayer class]]) bgn_panic("wgpuInstanceCreateSurface: the layer is not a CAMetalLayer");
    WGPUSurface s = bgn_new(sizeof *s, BGN_SURFACE, NULL, desc->label);
    s->layer = layer;
    pthread_mutex_init(&s->lock, NULL);
    return s;
}

/* The image goes back to the layer without being shown. */
static void drop_current(WGPUSurface s) {
    WGPUTexture t = s->current;
    if (!t) return;
    s->current = NULL;
    atomic_store(&t->obj.destroyed, true);
    t->drawable = nil;
    bgn_unref(t);
}

static void unconfigure(WGPUSurface s) {
    drop_current(s);
    WGPUDevice d = s->device;
    s->device = NULL;
    if (d) bgn_device_unref_inner(d);
}

void bgn_surface_free(WGPUSurface s) {
    unconfigure(s);
    s->layer = nil;
    pthread_mutex_destroy(&s->lock);
    free(s);
}

void wgpuSurfaceUnconfigure(WGPUSurface s) {
    NEED(s, "surface");
    pthread_mutex_lock(&s->lock);
    unconfigure(s);
    pthread_mutex_unlock(&s->lock);
}

WGPUStatus wgpuSurfaceGetCapabilities(WGPUSurface s, WGPUAdapter a, WGPUSurfaceCapabilities *c) {
    if (!s || !a || !c) bgn_panic("wgpuSurfaceGetCapabilities: invalid argument");
    WGPUTextureFormat *f = bgn_calloc(COUNT_OF(formats), sizeof *f);
    WGPUPresentMode *m = bgn_calloc(COUNT_OF(modes), sizeof *m);
    WGPUCompositeAlphaMode *x = bgn_calloc(COUNT_OF(alphas), sizeof *x);
    memcpy(f, formats, sizeof formats);
    memcpy(m, modes, sizeof modes);
    memcpy(x, alphas, sizeof alphas);
    c->usages = REPORTED;
    c->formats = f;
    c->formatCount = COUNT_OF(formats);
    c->presentModes = m;
    c->presentModeCount = COUNT_OF(modes);
    c->alphaModes = x;
    c->alphaModeCount = COUNT_OF(alphas);
    return WGPUStatus_Success;
}
void wgpuSurfaceCapabilitiesFreeMembers(WGPUSurfaceCapabilities c) {
    free((void *)c.formats);
    free((void *)c.presentModes);
    free((void *)c.alphaModes);
}

static char *config_problem(WGPUSurface s, const WGPUSurfaceConfiguration *c) {
    const WGPULimits *l = &c->device->limits;
    bool ok = false;
    if (s->current && atomic_load(&s->current->obj.refs) > 1) return bgn_format_text("`SurfaceOutput` must be dropped before a new `Surface` is made");
    if (!c->width || !c->height) return bgn_format_text("Both `Surface` width and height must be non-zero. Wait to recreate the `Surface` until the window has non-zero area.");
    if (c->width > l->maxTextureDimension2D || c->height > l->maxTextureDimension2D) return bgn_format_text("`Surface` width and height must be within the maximum supported texture size. Requested was (%u, %u), maximum extent for either dimension is %u.", c->width, c->height, l->maxTextureDimension2D);
    for (uint32_t i = 0; i < COUNT_OF(formats); i++) ok |= c->format == formats[i];
    if (!ok) return bgn_format_text("Requested format %s is not in list of supported formats: Bgra8UnormSrgb, Bgra8Unorm, Rgba16Float, Rgb10a2Unorm", bgn_format_name(c->format));
    if (c->usage & ~USAGES || !c->usage) return bgn_format_text("Requested usage 0x%llx is not in the list of supported usages: 0x%llx", (unsigned long long)c->usage, (unsigned long long)USAGES);
    if (c->presentMode != WGPUPresentMode_Undefined && c->presentMode != WGPUPresentMode_Fifo && c->presentMode != WGPUPresentMode_Immediate) return bgn_format_text("Requested present mode %u is not in the list of supported present modes: Fifo, Immediate", (unsigned)c->presentMode);
    if (c->alphaMode != WGPUCompositeAlphaMode_Auto && c->alphaMode != WGPUCompositeAlphaMode_Opaque && c->alphaMode != WGPUCompositeAlphaMode_Unpremultiplied) return bgn_format_text("Requested alpha mode %u is not in the list of supported alpha modes: Opaque, PostMultiplied", (unsigned)c->alphaMode);
    for (size_t i = 0; i < c->viewFormatCount; i++)
        if (c->viewFormats[i] != c->format && c->viewFormats[i] != bgn_format_srgb_flip(c->format)) return bgn_format_text("The view format %s is not compatible with texture format %s, only changing srgb-ness is allowed.", bgn_format_name(c->viewFormats[i]), bgn_format_name(c->format));
    if (c->viewFormatCount > COUNT_OF(s->view_formats)) return bgn_format_text("Too many view formats: %zu", c->viewFormatCount);
    if (c->usage & WGPUTextureUsage_StorageBinding && !(bgn_format_flags(c->device, c->format) & (FMT_ST_R | FMT_ST_W | FMT_ST_RW))) return bgn_format_text("Format %s does not support storage usage", bgn_format_name(c->format));
    return NULL;
}

void wgpuSurfaceConfigure(WGPUSurface s, WGPUSurfaceConfiguration const *c) {
    const char *fn = "wgpuSurfaceConfigure";
    if (!s) bgn_panic("%s: invalid surface", fn);
    if (!c) bgn_panic("%s: invalid config", fn);
    if (!c->device) bgn_panic("%s: invalid device for surface configuration", fn);
    WGPUDevice d = c->device;
    if (!bgn_alive(d, fn, bgn_label(s))) return;
    pthread_mutex_lock(&s->lock);
    char *why = config_problem(s, c);
    if (why) {
        pthread_mutex_unlock(&s->lock);
        bgn_error(d, fn, bgn_label(s), "%s", why);
        free(why);
        return;
    }
    atomic_fetch_add(&d->inner, 1);
    unconfigure(s);
    s->device = d;
    s->config = *c;
    s->nview_formats = (uint32_t)c->viewFormatCount;
    if (c->viewFormatCount) memcpy(s->view_formats, c->viewFormats, c->viewFormatCount * sizeof *c->viewFormats);
    const WGPUSurfaceConfigurationExtras *x = (const void *)bgn_chain(c->nextInChain, WGPUSType_SurfaceConfigurationExtras);
    uint32_t latency = x && x->desiredMaximumFrameLatency ? x->desiredMaximumFrameLatency : 2;
    CAMetalLayer *l = s->layer;
    if (c->alphaMode != WGPUCompositeAlphaMode_Unpremultiplied) l.opaque = YES; else l.opaque = NO;
    l.device = d->mtl;
    l.pixelFormat = bgn_format(c->format)->mtl;
    l.framebufferOnly = c->usage == WGPUTextureUsage_RenderAttachment;
    bool hdr = c->format == WGPUTextureFormat_RGBA16Float;
    if (l.wantsExtendedDynamicRangeContent != hdr) l.wantsExtendedDynamicRangeContent = hdr;
    l.maximumDrawableCount = MIN2(MAX2(latency, 1), 2) + 1; /* the layer allows 2 or 3 images */
    l.drawableSize = CGSizeMake(c->width, c->height);
    l.allowsNextDrawableTimeout = NO;
    l.displaySyncEnabled = c->presentMode != WGPUPresentMode_Immediate;
    pthread_mutex_unlock(&s->lock);
}

/* An image of a hidden window would block for a second; NSWindow is reached without linking AppKit. */
static bool occluded(CAMetalLayer *layer) {
    for (CALayer *l = layer; l; l = l.superlayer) {
        id view = l.delegate;
        if (!view) continue;
        SEL window = sel_registerName("window"), state = sel_registerName("occlusionState");
        id w = [view respondsToSelector:window] ? ((id(*)(id, SEL))objc_msgSend)(view, window) : nil;
        return w && [w respondsToSelector:state] && !(((NSUInteger(*)(id, SEL))objc_msgSend)(w, state) & 2 /* NSWindowOcclusionStateVisible */);
    }
    return false;
}

static WGPUSurfaceGetCurrentTextureStatus acquire(WGPUSurface s, WGPUTexture *out, const char **why) {
    WGPUDevice d = s->device;
    if (!d) return WGPUSurfaceGetCurrentTextureStatus_Error;
    if (atomic_load(&d->lost)) return WGPUSurfaceGetCurrentTextureStatus_Lost;
    if (s->current && atomic_load(&s->current->obj.refs) > 1) { *why = "Surface image is already acquired"; return WGPUSurfaceGetCurrentTextureStatus_Error; }
    drop_current(s); /* released by the application without being presented */
    @autoreleasepool {
        if (occluded(s->layer)) return (WGPUSurfaceGetCurrentTextureStatus)WGPUSurfaceGetCurrentTextureStatus_Occluded;
        id<CAMetalDrawable> dr = [s->layer nextDrawable];
        if (!dr) return WGPUSurfaceGetCurrentTextureStatus_Timeout;
        WGPUTexture t = bgn_new(sizeof *t, BGN_TEXTURE, d, (WGPUStringView){0});
        t->mtl = dr.texture;
        t->drawable = dr;
        t->surface = s;
        t->usage = s->config.usage;
        t->dim = WGPUTextureDimension_2D;
        t->format = s->config.format;
        t->fmt = bgn_format(t->format);
        t->size = (WGPUExtent3D){s->config.width, s->config.height, 1};
        t->mips = t->samples = 1;
        t->nview_formats = s->nview_formats;
        if (s->nview_formats) {
            t->view_formats = bgn_calloc(s->nview_formats, sizeof *t->view_formats);
            memcpy(t->view_formats, s->view_formats, s->nview_formats * sizeof *t->view_formats);
        }
        t->init = bgn_calloc(1, 1);
        atomic_store(&t->uninit, 1);
        s->current = t;
        bgn_ref(t);
        *out = t;
    }
    return WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal;
}

void wgpuSurfaceGetCurrentTexture(WGPUSurface s, WGPUSurfaceTexture *out) {
    const char *fn = "wgpuSurfaceGetCurrentTexture", *why = NULL;
    if (!s) bgn_panic("%s: invalid surface", fn);
    if (!out) bgn_panic("%s: invalid return pointer \"surface_texture\"", fn);
    out->texture = NULL;
    pthread_mutex_lock(&s->lock);
    WGPUDevice d = s->device;
    out->status = acquire(s, &out->texture, &why);
    pthread_mutex_unlock(&s->lock);
    if (!d) bgn_log(WGPULogLevel_Error, "%s: Surface is not configured for presentation", fn);
    else if (why) bgn_error(d, fn, bgn_label(s), "%s", why);
}

WGPUStatus wgpuSurfacePresent(WGPUSurface s) {
    if (!s) bgn_panic("wgpuSurfacePresent: invalid surface");
    pthread_mutex_lock(&s->lock);
    WGPUTexture t = s->current;
    WGPUDevice d = s->device;
    if (!t || !d) {
        pthread_mutex_unlock(&s->lock);
        bgn_log(WGPULogLevel_Warn, "Presentation error: %s", d ? "no surface image is acquired" : "Surface is not configured for presentation");
        return WGPUStatus_Error;
    }
    s->current = NULL;
    pthread_mutex_lock(&d->qlock);
    if (!t->obj.destroyed) bgn_apply_init(d, &(BgnInit){t, 0, 1, 0, 1, INIT_NEEDED, ASPECT_COLOR});
    bgn_flush_pending(d); /* uploads to the image */
    @autoreleasepool {
        id<CAMetalDrawable> dr = t->drawable;
        id<MTLCommandBuffer> cb = [d->mq commandBuffer];
        cb.label = @"present";
        bool with_transaction = s->layer.presentsWithTransaction;
        if (!with_transaction) [cb presentDrawable:dr];
        [cb commit];
        if (with_transaction) { [cb waitUntilScheduled]; [dr present]; }
        t->drawable = nil;
    }
    atomic_store(&t->obj.destroyed, true);
    pthread_mutex_unlock(&d->qlock);
    pthread_mutex_unlock(&s->lock);
    bgn_unref(t);
    return WGPUStatus_Success;
}
