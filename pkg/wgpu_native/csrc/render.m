/* Render passes. */
#include "bgn_slots.h"
#include <math.h>

/* ---- Beginning a pass ------------------------------------------------------------------------------------- */
typedef struct { __unsafe_unretained id<MTLTexture> tex; uint32_t level, slice, plane; } Target;

/* What Metal draws into for a view: the texture itself, or the view when it changes the format. */
static Target target(WGPUTextureView v, uint32_t depth_slice) {
    if (v->mtl && v->mtl.pixelFormat != v->tex->fmt->mtl && !(v->tex->fmt->aspects & (ASPECT_DEPTH | ASPECT_STENCIL))) return (Target){v->mtl, 0, 0, depth_slice};
    return (Target){v->tex->mtl, v->mip, v->layer, depth_slice};
}

/* Discards recorded for this attachment and not yet cleared; they are forgotten. */
static uint32_t take_discard(BgnRec *r, WGPUTextureView v) {
    uint32_t mask = 0;
    for (uint32_t i = 0; i < r->ndiscards;) {
        BgnInit *x = &r->discards[i];
        if (x->tex == v->tex && x->mip == v->mip && x->layer == v->layer) {
            mask |= x->aspects;
            *x = r->discards[--r->ndiscards];
        } else i++;
    }
    return mask;
}

typedef struct { const char *fn; BgnRec *r; WGPURenderPassEncoder p; uint32_t samples; bool sized; } Begin;

static bool attachment_view(Begin *b, WGPUTextureView v, const char *what, uint32_t slice, bool resolve) {
    BgnRec *r = b->r;
    if (!bgn_check(r, b->fn, v) || !bgn_check(r, b->fn, v->tex)) return false;
    if (!(v->usage & WGPUTextureUsage_RenderAttachment)) { bgn_rec_error(r, b->fn, NULL, "Usage flags 0x%llx of the %s attachment's view do not contain required usage flags RENDER_ATTACHMENT", (unsigned long long)v->usage, what); return false; }
    bool d3 = v->dim == WGPUTextureViewDimension_3D;
    if ((v->dim != WGPUTextureViewDimension_2D && v->dim != WGPUTextureViewDimension_2DArray && !d3) || v->mips != 1 || v->layers != 1 || v->aspects != v->tex->fmt->aspects) {
        bgn_rec_error(r, b->fn, NULL, "The %s attachment's view is not renderable: it must show one mip level and one layer with all aspects of a 2D or 3D texture (mips %u, layers %u)", what, v->mips, v->layers);
        return false;
    }
    uint32_t w = bgn_mip(v->tex->size.width, v->mip), h = bgn_mip(v->tex->size.height, v->mip);
    if (!resolve) {
        if (d3 && slice == WGPU_DEPTH_SLICE_UNDEFINED) { bgn_rec_error(r, b->fn, NULL, "Color attachment's view is 3D and requires depth slice to be provided"); return false; }
        if (!d3 && slice != WGPU_DEPTH_SLICE_UNDEFINED) { bgn_rec_error(r, b->fn, NULL, "Depth slice was provided but the color attachment's view is not 3D"); return false; }
        if (d3 && slice >= bgn_mip(v->tex->size.depthOrArrayLayers, v->mip)) { bgn_rec_error(r, b->fn, NULL, "Depth slice %u is out of range for the color attachment", slice); return false; }
        if (b->sized && v->tex->samples != b->samples) { bgn_rec_error(r, b->fn, NULL, "Attachments have differing sample counts: the %s attachment has count %u but is followed by an attachment with %u", what, b->samples, v->tex->samples); return false; }
        b->samples = v->tex->samples;
    } else if (d3) { bgn_rec_error(r, b->fn, NULL, "Resolve targets cannot be 3D"); return false; }
    if (b->sized && (w != b->p->width || h != b->p->height)) { bgn_rec_error(r, b->fn, NULL, "Attachments have differing sizes: the %s attachment has extent %ux%u, others have %ux%u", what, w, h, b->p->width, b->p->height); return false; }
    b->sized = true;
    b->p->width = w;
    b->p->height = h;
    bgn_rec_use(r, v->tex);
    return true;
}

/* Tracks overlap, zero-initialisation and discards of one attachment. */
static bool attach(Begin *b, WGPUTextureView v, uint32_t slice, uint32_t aspects, uint32_t load, bool discard, bool ro) {
    WGPURenderPassEncoder p = b->p;
    bool d3 = v->dim == WGPUTextureViewDimension_3D;
    for (uint32_t i = 0; i < p->natt; i++)
        if (p->att[i].view->tex == v->tex && p->att[i].view->mip == v->mip && p->att[i].view->layer == v->layer && p->att[i].slice == slice && p->att[i].aspects & aspects) {
            bgn_rec_error(b->r, b->fn, NULL, "Texture with '%s' label is attached twice to the same pass", bgn_label(v->tex));
            return false;
        }
    p->att[p->natt].view = v;
    p->att[p->natt].slice = slice;
    p->att[p->natt].aspects = aspects;
    p->att[p->natt++].discard = discard;
    bool all = !d3 || v->tex->size.depthOrArrayLayers >> v->mip <= 1;
    bgn_rec_init(b->r, v->tex, aspects, v->mip, 1, v->layer, 1, load == WGPULoadOp_Clear && all ? INIT_WRITTEN : INIT_NEEDED);
    return bgn_scope_texture(&p->scope, b->r, b->fn, v->tex, aspects, v->mip, 1, v->layer, 1, ro ? USE_ATTACH_RO : USE_ATTACH);
}

static bool check_ops(Begin *b, const char *what, uint32_t load, uint32_t store) {
    if ((load == WGPULoadOp_Load || load == WGPULoadOp_Clear) && (store == WGPUStoreOp_Store || store == WGPUStoreOp_Discard)) return true;
    bgn_rec_error(b->r, b->fn, NULL, "The %s attachment needs a load and a store operation (load %u, store %u)", what, load, store);
    return false;
}

static bool no_ops(Begin *b, const char *what, uint32_t load, uint32_t store) {
    if (!load && !store) return true;
    bgn_rec_error(b->r, b->fn, NULL, "The read-only %s attachment can't have load and store operations (load %u, store %u)", what, load, store);
    return false;
}

static bool begin_color(Begin *b, MTLRenderPassDescriptor *m, uint32_t i, const WGPURenderPassColorAttachment *a, uint32_t *bytes) {
    WGPUTextureView v = a->view;
    BgnRec *r = b->r;
    if (!attachment_view(b, v, "color", a->depthSlice, false) || !check_ops(b, "color", a->loadOp, a->storeOp)) return false;
    const BgnFormat *f = bgn_format(v->format);
    if (!(f->aspects & ASPECT_COLOR)) { bgn_rec_error(r, b->fn, NULL, "Attachment format %s is not a color format", f->name); return false; }
    *bytes = ALIGN_UP(*bytes, f->align) + f->cost;
    b->p->targets.color[i] = v->format;
    bool clear = a->loadOp == WGPULoadOp_Clear, zero = take_discard(r, v) && !clear;
    Target t = target(v, a->depthSlice == WGPU_DEPTH_SLICE_UNDEFINED ? 0 : a->depthSlice);
    MTLRenderPassColorAttachmentDescriptor *c = m.colorAttachments[i];
    c.texture = t.tex;
    c.level = t.level;
    c.slice = t.slice;
    c.depthPlane = t.plane;
    c.loadAction = clear || zero ? MTLLoadActionClear : MTLLoadActionLoad;
    c.clearColor = clear ? MTLClearColorMake(a->clearValue.r, a->clearValue.g, a->clearValue.b, a->clearValue.a) : MTLClearColorMake(0, 0, 0, 0);
    bool discard = a->storeOp == WGPUStoreOp_Discard;
    c.storeAction = discard ? MTLStoreActionDontCare : MTLStoreActionStore;
    if (!attach(b, v, a->depthSlice, ASPECT_COLOR, clear || zero ? WGPULoadOp_Clear : WGPULoadOp_Load, discard, false)) return false;
    WGPUTextureView o = a->resolveTarget;
    if (!o) return true;
    if (!attachment_view(b, o, "resolve", 0, true)) return false;
    if (v->tex->samples == 1) { bgn_rec_error(r, b->fn, NULL, "Resolve source must be multisampled"); return false; }
    if (o->tex->samples != 1) { bgn_rec_error(r, b->fn, NULL, "Resolve destination must not be multisampled"); return false; }
    if (o->format != v->format) { bgn_rec_error(r, b->fn, NULL, "Resource source format %s must match resolve destination format %s", f->name, bgn_format_name(o->format)); return false; }
    if (!(bgn_format_flags(o->obj.device, o->format) & FMT_RESOLVE)) { bgn_rec_error(r, b->fn, NULL, "Resolve format %s is unsupported", f->name); return false; }
    take_discard(r, o);
    t = target(o, 0);
    c.resolveTexture = t.tex;
    c.resolveLevel = t.level;
    c.resolveSlice = t.slice;
    c.storeAction = discard ? MTLStoreActionMultisampleResolve : MTLStoreActionStoreAndMultisampleResolve;
    return attach(b, o, WGPU_DEPTH_SLICE_UNDEFINED, ASPECT_COLOR, WGPULoadOp_Clear, false, false);
}

static bool begin_depth(Begin *b, MTLRenderPassDescriptor *m, const WGPURenderPassDepthStencilAttachment *a) {
    WGPUTextureView v = a->view;
    WGPURenderPassEncoder p = b->p;
    BgnRec *r = b->r;
    if (!v) bgn_panic("%s: invalid texture view for depth stencil attachment", b->fn);
    if (!attachment_view(b, v, "depth-stencil", WGPU_DEPTH_SLICE_UNDEFINED, false)) return false;
    const BgnFormat *f = v->tex->fmt;
    bool depth = f->aspects & ASPECT_DEPTH, stencil = f->aspects & ASPECT_STENCIL;
    if (!depth && !stencil) { bgn_rec_error(r, b->fn, NULL, "Attachment format %s is not a depth-stencil format", f->name); return false; }
    p->targets.depth = v->tex->format;
    p->depth_ro = !depth || a->depthReadOnly;
    p->stencil_ro = !stencil || a->stencilReadOnly;
    if (depth && p->depth_ro && !no_ops(b, "depth", a->depthLoadOp, a->depthStoreOp)) return false;
    if (stencil && p->stencil_ro && !no_ops(b, "stencil", a->stencilLoadOp, a->stencilStoreOp)) return false;
    if (depth && !p->depth_ro) {
        if (!check_ops(b, "depth", a->depthLoadOp, a->depthStoreOp)) return false;
        if (a->depthLoadOp == WGPULoadOp_Clear && !(a->depthClearValue >= 0 && a->depthClearValue <= 1)) { bgn_rec_error(r, b->fn, NULL, "Depth clear value %g must be between 0.0 and 1.0", a->depthClearValue); return false; }
    }
    if (stencil && !p->stencil_ro && !check_ops(b, "stencil", a->stencilLoadOp, a->stencilStoreOp)) return false;
    uint32_t dropped = take_discard(r, v);
    if (depth) {
        MTLRenderPassDepthAttachmentDescriptor *c = m.depthAttachment;
        bool clear = !p->depth_ro && a->depthLoadOp == WGPULoadOp_Clear, zero = !clear && dropped & ASPECT_DEPTH, discard = !p->depth_ro && a->depthStoreOp == WGPUStoreOp_Discard;
        c.texture = v->tex->mtl;
        c.level = v->mip;
        c.slice = v->layer;
        c.loadAction = clear || zero ? MTLLoadActionClear : MTLLoadActionLoad;
        c.clearDepth = clear ? a->depthClearValue : 0;
        c.storeAction = discard ? MTLStoreActionDontCare : MTLStoreActionStore;
        if (!attach(b, v, 0, ASPECT_DEPTH, clear || zero ? WGPULoadOp_Clear : WGPULoadOp_Load, discard, p->depth_ro)) return false;
    }
    if (stencil) {
        MTLRenderPassStencilAttachmentDescriptor *c = m.stencilAttachment;
        bool clear = !p->stencil_ro && a->stencilLoadOp == WGPULoadOp_Clear, zero = !clear && dropped & ASPECT_STENCIL, discard = !p->stencil_ro && a->stencilStoreOp == WGPUStoreOp_Discard;
        c.texture = v->tex->mtl;
        c.level = v->mip;
        c.slice = v->layer;
        c.loadAction = clear || zero ? MTLLoadActionClear : MTLLoadActionLoad;
        c.clearStencil = clear ? a->stencilClearValue & 0xff : 0;
        c.storeAction = discard ? MTLStoreActionDontCare : MTLStoreActionStore;
        if (!attach(b, v, 0, ASPECT_STENCIL, clear || zero ? WGPULoadOp_Clear : WGPULoadOp_Load, discard, p->stencil_ro)) return false;
    }
    return true;
}

void bgn_render_state_init(WGPURenderPassEncoder p) {
    bgn_scope_begin(&p->scope);
    p->query = BGN_NONE;
    p->s[0].sizes_slot = p->s[1].sizes_slot = 0xff;
}

static bool begin_pass(Begin *b, MTLRenderPassDescriptor *m, const WGPURenderPassDescriptor *desc) {
    WGPURenderPassEncoder p = b->p;
    WGPUDevice d = p->obj.device;
    BgnRec *r = b->r;
    uint32_t bytes = 0;
    if (desc->colorAttachmentCount > d->limits.maxColorAttachments) { bgn_rec_error(r, b->fn, NULL, "The number of color attachments %zu exceeds the limit %u", desc->colorAttachmentCount, d->limits.maxColorAttachments); return false; }
    p->targets.ncolor = (uint32_t)desc->colorAttachmentCount;
    for (uint32_t i = 0; i < p->targets.ncolor; i++)
        if (desc->colorAttachments[i].view && !begin_color(b, m, i, &desc->colorAttachments[i], &bytes)) return false;
    if (bytes > d->limits.maxColorAttachmentBytesPerSample) { bgn_rec_error(r, b->fn, NULL, "The total number of bytes per sample in color attachments %u exceeds the limit %u", bytes, d->limits.maxColorAttachmentBytesPerSample); return false; }
    if (desc->depthStencilAttachment && !begin_depth(b, m, desc->depthStencilAttachment)) return false;
    if (!b->sized) { bgn_rec_error(r, b->fn, NULL, "The render pass has no attachments"); return false; }
    p->targets.samples = b->samples;
    WGPUQuerySet q = desc->occlusionQuerySet;
    if (q) {
        if (!bgn_check(r, b->fn, q)) return false;
        if (q->type != WGPUQueryType_Occlusion) { bgn_rec_error(r, b->fn, NULL, "QuerySet with '%s' label is not an occlusion query set", bgn_label(q)); return false; }
        bgn_rec_use(r, q);
        p->occlusion = q;
        p->query_used = bgn_calloc(q->count, 1);
        m.visibilityResultBuffer = q->buf;
    }
    const WGPUPassTimestampWrites *ts = desc->timestampWrites;
    if (ts) {
        if (!bgn_check_timestamps(r, b->fn, d, ts)) return false;
        MTLRenderPassSampleBufferAttachmentDescriptor *a = m.sampleBufferAttachments[0];
        a.sampleBuffer = ts->querySet->samples;
        a.startOfVertexSampleIndex = ts->beginningOfPassWriteIndex == BGN_NONE ? MTLCounterDontSample : ts->beginningOfPassWriteIndex;
        a.endOfVertexSampleIndex = MTLCounterDontSample;
        a.startOfFragmentSampleIndex = MTLCounterDontSample;
        a.endOfFragmentSampleIndex = ts->endOfPassWriteIndex == BGN_NONE ? MTLCounterDontSample : ts->endOfPassWriteIndex;
    }
    return true;
}

WGPURenderPassEncoder wgpuCommandEncoderBeginRenderPass(WGPUCommandEncoder e, WGPURenderPassDescriptor const *desc) {
    NEED(e, "command encoder");
    const char *fn = "wgpuCommandEncoderBeginRenderPass";
    if (!desc) bgn_panic("%s: invalid descriptor", fn);
    WGPURenderPassEncoder p = bgn_new(sizeof *p, BGN_RENDER_PASS, e->obj.device, desc->label);
    BgnRec *r = bgn_encoder_rec(e, fn);
    p->obj.error = true;
    if (!r) { p->end_error = e->finished || e->open; return p; }
    if (r->ndiscards) bgn_flush_discards(r);
    @autoreleasepool {
        MTLRenderPassDescriptor *m = [MTLRenderPassDescriptor new];
        Begin b = {.fn = fn, .r = r, .p = p};
        bgn_render_state_init(p);
        if (!begin_pass(&b, m, desc)) return p;
        bgn_rec_close(r);
        if (r->wrote_indirect && e->obj.device->instance->check_indirect) bgn_rec_split(r);
        p->enc = [r->cb renderCommandEncoderWithDescriptor:m];
        if (p->obj.label) p->enc.label = [NSString stringWithUTF8String:p->obj.label];
    }
    p->obj.error = false;
    p->rec = r;
    p->parent = e;
    bgn_ref(e);
    e->open = &p->obj;
    return p;
}

/* ---- Ending ------------------------------------------------------------------------------------------------------ */
static void close_pass(WGPURenderPassEncoder p) {
    BgnRec *r = p->rec;
    @autoreleasepool {
        while (p->debug_depth) { [p->enc popDebugGroup]; p->debug_depth--; }
        [p->enc endEncoding];
        p->enc = nil;
        if (p->occlusion && !r->err) /* Metal leaves the result of a query without draws alone */
            for (uint32_t i = 0; i < p->occlusion->count; i++)
                if (p->query_used[i] == 1) [bgn_rec_blit(r) fillBuffer:p->occlusion->buf range:NSMakeRange((NSUInteger)i * 8, 8) value:0];
    }
    for (uint32_t i = 0; i < p->natt; i++) {
        if (!p->att[i].discard) continue;
        WGPUTextureView v = p->att[i].view;
        if (!v->tex->init) continue;
        if (v->dim == WGPUTextureViewDimension_3D) { /* contents are tracked per mip, not per slice: zero this one now */
            if (!r->err) bgn_clear_plane(r, v->tex, v->mip, p->att[i].slice);
            continue;
        }
        BGN_GROW(r->discards, r->ndiscards, r->cdiscards);
        r->discards[r->ndiscards++] = (BgnInit){v->tex, v->mip, 1, v->layer, 1, INIT_DISCARDED, (uint8_t)p->att[i].aspects};
    }
    bgn_scope_end(&p->scope);
    p->rec = NULL;
    p->parent->open = NULL;
}

void wgpuRenderPassEncoderEnd(WGPURenderPassEncoder p) {
    NEED(p, "render pass encoder");
    const char *fn = "wgpuRenderPassEncoderEnd";
    bool again = p->end_error;
    p->end_error = true;
    if (!p->rec) {
        if (again) bgn_error(p->obj.device, fn, bgn_label(p), "The render pass has already ended, or its encoder could not begin it");
        return;
    }
    if (p->parent->finished) bgn_error(p->obj.device, fn, bgn_label(p), "The command encoder was finished before the render pass ended");
    if (p->debug_depth) bgn_rec_error(p->rec, fn, NULL, "A debug group was not popped before the pass ended");
    if (p->query != BGN_NONE) bgn_rec_error(p->rec, fn, NULL, "An occlusion query was not ended before the pass ended");
    close_pass(p);
}

void bgn_render_pass_free(WGPURenderPassEncoder p) {
    if (p->rec && p->parent) {
        bgn_rec_error(p->rec, "wgpuRenderPassEncoderRelease", NULL, "The render pass was released without being ended");
        close_pass(p);
    }
    bgn_unref(p->parent);
    p->enc = nil;
    bgn_scope_free(&p->scope);
    free(p->query_used);
    free(p);
}

/* ---- State ----------------------------------------------------------------------------------------------------------- */
static inline BgnRec *begin(WGPURenderPassEncoder p, const char *fn) {
    if (unlikely(!p)) bgn_panic("%s: invalid render pass encoder (NULL)", fn);
    BgnRec *r = p->rec;
    if (unlikely(!r)) {
        if (!p->obj.error) bgn_error(p->obj.device, fn, bgn_label(p), "The render pass has already ended");
        return NULL;
    }
    return likely(!r->err) ? r : NULL;
}

static bool compatible(WGPURenderPassEncoder p, BgnRec *r, const char *fn, WGPURenderPipeline q) {
    const BgnTargets *t = &p->targets;
    for (uint32_t i = 0; i < BGN_MAX_COLOR; i++)
        if (t->color[i] != q->color[i]) {
            bgn_rec_error(r, fn, NULL, "Render pipeline targets are incompatible with render pass: color attachment %u has format %s in the pass and %s in the RenderPipeline with '%s' label", i, bgn_format_name(t->color[i]), bgn_format_name(q->color[i]), bgn_label(q));
            return false;
        }
    if (t->depth != q->depth) { bgn_rec_error(r, fn, NULL, "Render pipeline targets are incompatible with render pass: the depth-stencil attachment has format %s in the pass and %s in the RenderPipeline with '%s' label", bgn_format_name(t->depth), bgn_format_name(q->depth), bgn_label(q)); return false; }
    if (t->samples != q->samples) { bgn_rec_error(r, fn, NULL, "Render pipeline targets are incompatible with render pass: the pass has %u samples and the RenderPipeline with '%s' label %u", t->samples, bgn_label(q), q->samples); return false; }
    if (q->writes_depth && p->depth_ro) { bgn_rec_error(r, fn, NULL, "The RenderPipeline with '%s' label writes to depth, while the pass has read-only depth access", bgn_label(q)); return false; }
    if (q->writes_stencil && p->stencil_ro) { bgn_rec_error(r, fn, NULL, "The RenderPipeline with '%s' label writes to stencil, while the pass has read-only stencil access", bgn_label(q)); return false; }
    return true;
}

void wgpuRenderPassEncoderSetPipeline(WGPURenderPassEncoder p, WGPURenderPipeline q) {
    const char *fn = "wgpuRenderPassEncoderSetPipeline";
    BgnRec *r = begin(p, fn);
    NEED(q, "render pipeline");
    if (!r || p->pipe == q || !bgn_check(r, fn, q) || !compatible(p, r, fn, q)) return;
    bgn_rec_use(r, q);
    p->pipe = q;
    id<MTLRenderCommandEncoder> e = p->enc;
    if (likely(e != nil)) {
        if (p->m_pso != q->pso) { p->m_pso = q->pso; [e setRenderPipelineState:q->pso]; }
        if (p->m_ds != q->ds) { p->m_ds = q->ds; [e setDepthStencilState:q->ds]; }
        if (p->m_cull != q->cull) { p->m_cull = (uint8_t)q->cull; [e setCullMode:q->cull]; }
        if (p->m_wind != q->winding) { p->m_wind = (uint8_t)q->winding; [e setFrontFacingWinding:q->winding]; }
        if (p->m_fill != q->fill) { p->m_fill = (uint8_t)q->fill; [e setTriangleFillMode:q->fill]; }
        if (p->m_clip != q->clip) { p->m_clip = (uint8_t)q->clip; [e setDepthClipMode:q->clip]; }
        if (p->m_bias[0] != q->bias || p->m_bias[1] != q->bias_slope || p->m_bias[2] != q->bias_clamp) {
            p->m_bias[0] = q->bias;
            p->m_bias[1] = q->bias_slope;
            p->m_bias[2] = q->bias_clamp;
            [e setDepthBias:q->bias slopeScale:q->bias_slope clamp:q->bias_clamp];
        }
    }
    bgn_layout_changed(&p->b, q->layout);
    p->b.dirty |= DIRTY_PIPE | DIRTY_VB | (q->layout->immediates ? DIRTY_IMM : 0);
}

void wgpuRenderPassEncoderSetBindGroup(WGPURenderPassEncoder p, uint32_t index, WGPUBindGroup g, size_t n, uint32_t const *offsets) {
    const char *fn = "wgpuRenderPassEncoderSetBindGroup";
    BgnRec *r = begin(p, fn);
    if (!r || !bgn_set_group(&p->b, r, fn, index, g, n, offsets)) return;
    if (!g || atomic_load_explicit(&g->obj.scope, memory_order_relaxed) == p->scope.id) return;
    atomic_store_explicit(&g->obj.scope, p->scope.id, memory_order_relaxed);
    bgn_scope_group(&p->scope, r, fn, g);
}

void wgpuRenderPassEncoderSetImmediates(WGPURenderPassEncoder p, uint32_t offset, void const *data, size_t size) {
    const char *fn = "wgpuRenderPassEncoderSetImmediates";
    BgnRec *r = begin(p, fn);
    if (r) bgn_set_immediates(&p->b, r, fn, p->pipe ? p->pipe->layout : NULL, offset, data, size);
}

void wgpuRenderPassEncoderSetVertexBuffer(WGPURenderPassEncoder p, uint32_t slot, WGPUBuffer b, uint64_t offset, uint64_t size) {
    const char *fn = "wgpuRenderPassEncoderSetVertexBuffer";
    BgnRec *r = begin(p, fn);
    if (!r) return;
    if (!size && b) bgn_panic("%s: invalid size", fn);
    if (slot >= p->obj.device->limits.maxVertexBuffers || slot >= BGN_MAX_VBUFS) { bgn_rec_error(r, fn, NULL, "Vertex buffer slot %u is greater than the device's limit %u", slot, p->obj.device->limits.maxVertexBuffers); return; }
    if (!b) { p->vb[slot].b = NULL; p->b.dirty |= DIRTY_VB; return; }
    if (!bgn_use_buffer(r, fn, b, WGPUBufferUsage_Vertex, "VERTEX") || !bgn_scope_buffer(&p->scope, r, fn, b, USE_FIXED)) return;
    if (offset % 4) { bgn_rec_error(r, fn, NULL, "Vertex buffer offset %llu is not aligned to `VERTEX_ALIGNMENT` (4)", offset); return; }
    if (offset > b->size || (size != WGPU_WHOLE_SIZE && size > b->size - offset)) { bgn_rec_error(r, fn, NULL, "The bound range at offset %llu with size %lld of Buffer with '%s' label overflows its size (%llu)", offset, (long long)size, bgn_label(b), b->size); return; }
    if (size == WGPU_WHOLE_SIZE) size = b->size - offset;
    if (p->vb[slot].b == b && p->vb[slot].offset == offset && p->vb[slot].size == size) return;
    p->vb[slot].b = b;
    p->vb[slot].mtl = b->mtl;
    p->vb[slot].offset = offset;
    p->vb[slot].size = size;
    p->b.dirty |= DIRTY_VB;
}

void wgpuRenderPassEncoderSetIndexBuffer(WGPURenderPassEncoder p, WGPUBuffer b, WGPUIndexFormat format, uint64_t offset, uint64_t size) {
    const char *fn = "wgpuRenderPassEncoderSetIndexBuffer";
    BgnRec *r = begin(p, fn);
    if (!r) return;
    if (!size) bgn_panic("%s: invalid size", fn);
    if (format != WGPUIndexFormat_Uint16 && format != WGPUIndexFormat_Uint32) bgn_panic("%s: invalid index format: %u", fn, (unsigned)format);
    if (!bgn_use_buffer(r, fn, b, WGPUBufferUsage_Index, "INDEX") || !bgn_scope_buffer(&p->scope, r, fn, b, USE_FIXED)) return;
    uint32_t bytes = format == WGPUIndexFormat_Uint16 ? 2 : 4;
    if (offset % bytes) { bgn_rec_error(r, fn, NULL, "Index buffer offset %llu is not a multiple of the index size %u", offset, bytes); return; }
    if (offset > b->size || (size != WGPU_WHOLE_SIZE && size > b->size - offset)) { bgn_rec_error(r, fn, NULL, "The bound range at offset %llu with size %lld of Buffer with '%s' label overflows its size (%llu)", offset, (long long)size, bgn_label(b), b->size); return; }
    p->ib = b;
    p->ib_mtl = b->mtl;
    p->ib_format = format;
    p->ib_offset = offset;
    p->ib_size = size == WGPU_WHOLE_SIZE ? b->size - offset : size;
    p->index_limit = p->ib_size / bytes;
}

void wgpuRenderPassEncoderSetBlendConstant(WGPURenderPassEncoder p, WGPUColor const *c) {
    if (!c) bgn_panic("wgpuRenderPassEncoderSetBlendConstant: invalid color");
    if (!begin(p, "wgpuRenderPassEncoderSetBlendConstant")) return;
    [p->enc setBlendColorRed:(float)c->r green:(float)c->g blue:(float)c->b alpha:(float)c->a];
}

void wgpuRenderPassEncoderSetStencilReference(WGPURenderPassEncoder p, uint32_t v) {
    if (!begin(p, "wgpuRenderPassEncoderSetStencilReference") || p->m_stencil == (v &= 0xff)) return; /* Metal would compare the bits a stencil can't have */
    p->m_stencil = v;
    [p->enc setStencilReferenceValue:v];
}

void wgpuRenderPassEncoderSetViewport(WGPURenderPassEncoder p, float x, float y, float w, float h, float lo, float hi) {
    const char *fn = "wgpuRenderPassEncoderSetViewport";
    BgnRec *r = begin(p, fn);
    if (!r) return;
    float max = (float)p->obj.device->limits.maxTextureDimension2D;
    if (w < 0 || h < 0 || w > max || h > max) { bgn_rec_error(r, fn, NULL, "Viewport size {w: %g, h: %g} greater than device's requested `max_texture_dimension_2d` limit %g, or less than zero", w, h, max); return; }
    if (x < -2 * max || y < -2 * max || x + w > 2 * max - 1 || y + h > 2 * max - 1) { bgn_rec_error(r, fn, NULL, "Viewport has invalid rect {x: %g, y: %g, w: %g, h: %g} for device's requested limits", x, y, w, h); return; }
    if (!(lo >= 0 && lo <= 1) || !(hi >= 0 && hi <= 1) || lo > hi) { bgn_rec_error(r, fn, NULL, "Viewport minDepth %g and/or maxDepth %g are not in [0, 1]", lo, hi); return; }
    if (isnan(x + y + w + h)) return; /* wgpu-core has no error for it, and Metal doesn't take it */
    [p->enc setViewport:(MTLViewport){x, y, w, h, lo, hi}];
}

void wgpuRenderPassEncoderSetScissorRect(WGPURenderPassEncoder p, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    const char *fn = "wgpuRenderPassEncoderSetScissorRect";
    BgnRec *r = begin(p, fn);
    if (!r) return;
    if (x > p->width || w > p->width - x || y > p->height || h > p->height - y) { bgn_rec_error(r, fn, NULL, "Scissor Rect { x: %u, y: %u, w: %u, h: %u } is not contained in the render target %ux%u", x, y, w, h, p->width, p->height); return; }
    [p->enc setScissorRect:(MTLScissorRect){x, y, w, h}];
}

/* ---- Drawing -------------------------------------------------------------------------------------------------------------- */
static void use_arrays(id<MTLRenderCommandEncoder> enc, WGPUBindGroup g) {
    for (uint32_t i = 0; i < g->ntex_uses; i++) {
        uint8_t u = g->tex_uses[i].use;
        [enc useResource:g->tex_uses[i].view->mtl usage:u == USE_SAMPLED || u == USE_STORAGE_READ ? MTLResourceUsageRead : MTLResourceUsageRead | MTLResourceUsageWrite stages:MTLRenderStageVertex | MTLRenderStageFragment];
    }
}

/* Vertex and instance counts the bound buffers can serve. */
static bool vertex_limits(WGPURenderPassEncoder p, BgnRec *r, const char *fn, WGPURenderPipeline q) {
    p->vertex_limit = p->instance_limit = UINT64_MAX;
    for (uint32_t i = 0; i < q->nvb; i++) {
        if (!(q->vb_needed >> i & 1)) continue;
        if (unlikely(!p->vb[i].b)) { bgn_rec_error(r, fn, NULL, "The current render pipeline requires vertex buffer %u to be set", i); return false; }
        const BgnVertexLayout *v = &q->vb[i];
        uint64_t size = p->vb[i].size, n = size < v->last_end ? 0 : v->stride ? (size - v->last_end) / v->stride + 1 : UINT64_MAX;
        if (v->instance) { if (n < p->instance_limit) { p->instance_limit = n; p->instance_slot = i; } }
        else if (n < p->vertex_limit) { p->vertex_limit = n; p->vertex_slot = i; }
        if (likely(p->enc != nil)) bgn_put_buffer(p->enc, BGN_STAGE_VERTEX, &p->s[0], 30 - i, p->vb[i].mtl, p->vb[i].offset);
    }
    return true;
}

static __attribute__((noinline)) bool prepare(WGPURenderPassEncoder p, BgnRec *r, const char *fn) {
    WGPURenderPipeline q = p->pipe;
    if (unlikely(!q)) { bgn_rec_error(r, fn, NULL, "Render pipeline must be set"); return false; }
    BgnBindings *b = &p->b;
    WGPUPipelineLayout l = q->layout;
    uint32_t dirty = b->dirty;
    if (dirty & (DIRTY_GROUPS | DIRTY_PIPE) && !bgn_check_groups(b, r, fn, l, q->late, q->nlate)) return false;
    id<MTLRenderCommandEncoder> e = p->enc;
    if (likely(e != nil)) {
        for (uint32_t i = 0; i < l->ngroups; i++) {
            WGPUBindGroup g = b->bg[i];
            if (!(dirty >> i & 1) || !l->groups[i] || !g) continue;
            bool same = b->applied[i] == g;
            bgn_put_group(e, BGN_STAGE_VERTEX, &p->s[0], l, i, g, b->dyn[i], same);
            bgn_put_group(e, BGN_STAGE_FRAGMENT, &p->s[1], l, i, g, b->dyn[i], same);
            if (!same && unlikely(g->has_arrays)) use_arrays(e, g);
            b->applied[i] = g;
        }
        if (dirty & (DIRTY_GROUPS | DIRTY_PIPE)) bgn_put_sizes(e, BGN_STAGE_FRAGMENT, &p->s[1], &q->fs, b, NULL, NULL);
        if (dirty & DIRTY_IMM && l->immediates) {
            if (q->vs.uses_immediates) bgn_put_bytes(e, BGN_STAGE_VERTEX, &p->s[0], 0, b->imm, l->immediates);
            if (q->fs.uses_immediates) bgn_put_bytes(e, BGN_STAGE_FRAGMENT, &p->s[1], 0, b->imm, l->immediates);
        }
    }
    if (dirty & DIRTY_VB && !vertex_limits(p, r, fn, q)) return false;
    if (likely(e != nil)) bgn_put_sizes(e, BGN_STAGE_VERTEX, &p->s[0], &q->vs, b, p->vb, q->vb);
    b->dirty = 0;
    return true;
}
static inline bool ready(WGPURenderPassEncoder p, BgnRec *r, const char *fn) {
    if (unlikely(p->query != BGN_NONE)) p->query_used[p->query] = 2;
    return likely(!p->b.dirty && p->pipe) || prepare(p, r, fn);
}

static bool index_ready(WGPURenderPassEncoder p, BgnRec *r, const char *fn) {
    if (unlikely(!p->ib)) { bgn_rec_error(r, fn, NULL, "Index buffer must be set"); return false; }
    if (unlikely(p->pipe->strip && p->pipe->strip_format != p->ib_format)) {
        bgn_rec_error(r, fn, NULL, "The RenderPipeline with '%s' label uses a strip topology with strip index format %u, but the index buffer has format %u", bgn_label(p->pipe), (unsigned)p->pipe->strip_format, (unsigned)p->ib_format);
        return false;
    }
    return true;
}

static __attribute__((noinline, cold)) void beyond(BgnRec *r, const char *fn, const char *what, uint64_t first, uint32_t n, uint64_t limit, const char *why, uint32_t slot) {
    bgn_rec_error(r, fn, NULL, "%s %llu extends beyond limit %llu%s%u. Did you bind the correct %s?", what, first + n, limit, why, slot, what);
}

void wgpuRenderPassEncoderDraw(WGPURenderPassEncoder p, uint32_t n, uint32_t instances, uint32_t first, uint32_t first_instance) {
    const char *fn = "wgpuRenderPassEncoderDraw";
    BgnRec *r = begin(p, fn);
    if (!r || !ready(p, r, fn)) return;
    if (unlikely((uint64_t)first + n > p->vertex_limit)) { beyond(r, fn, "Vertex", first, n, p->vertex_limit, " imposed by the buffer in slot ", p->vertex_slot); return; }
    if (unlikely((uint64_t)first_instance + instances > p->instance_limit)) { beyond(r, fn, "Instance", first_instance, instances, p->instance_limit, " imposed by the buffer in slot ", p->instance_slot); return; }
    if (n && instances) [p->enc drawPrimitives:p->pipe->prim vertexStart:first vertexCount:n instanceCount:instances baseInstance:first_instance];
}

void wgpuRenderPassEncoderDrawIndexed(WGPURenderPassEncoder p, uint32_t n, uint32_t instances, uint32_t first, int32_t base, uint32_t first_instance) {
    const char *fn = "wgpuRenderPassEncoderDrawIndexed";
    BgnRec *r = begin(p, fn);
    if (!r || !ready(p, r, fn) || !index_ready(p, r, fn)) return;
    if (unlikely((uint64_t)first + n > p->index_limit)) { beyond(r, fn, "Index", first, n, p->index_limit, " of the index buffer, index size log2 ", p->ib_format); return; }
    if (unlikely((uint64_t)first_instance + instances > p->instance_limit)) { beyond(r, fn, "Instance", first_instance, instances, p->instance_limit, " imposed by the buffer in slot ", p->instance_slot); return; }
    if (!n || !instances) return;
    bool wide = p->ib_format == WGPUIndexFormat_Uint32;
    [p->enc drawIndexedPrimitives:p->pipe->prim indexCount:n indexType:wide ? MTLIndexTypeUInt32 : MTLIndexTypeUInt16 indexBuffer:p->ib_mtl indexBufferOffset:p->ib_offset + ((uint64_t)first << (wide ? 2 : 1))
                    instanceCount:instances baseVertex:base baseInstance:first_instance];
}

static void indirect(WGPURenderPassEncoder p, const char *fn, WGPUBuffer b, uint64_t offset, uint32_t count, bool indexed) {
    BgnRec *r = begin(p, fn);
    if (!r || !ready(p, r, fn) || (indexed && !index_ready(p, r, fn))) return;
    if (!bgn_use_buffer(r, fn, b, WGPUBufferUsage_Indirect, "INDIRECT") || !bgn_scope_buffer(&p->scope, r, fn, b, USE_FIXED)) return;
    uint32_t stride = indexed ? 20 : 16;
    if (offset % 4) { bgn_rec_error(r, fn, NULL, "Indirect draw offset %llu is not a multiple of 4", offset); return; }
    if (offset > b->size || (uint64_t)stride * count > b->size - offset) { bgn_rec_error(r, fn, NULL, "Indirect buffer uses bytes %llu..%llu using count %u which overruns indirect buffer of size %llu", offset, offset + (uint64_t)stride * count, count, b->size); return; }
    if (!p->enc) return;
    bool check = r->device->instance->check_indirect;
    for (uint32_t i = 0; i < count; i++, offset += stride) {
        uint64_t at = check ? bgn_args_draw(r, b, offset, indexed, indexed ? p->index_limit : p->vertex_limit, p->instance_limit) : offset;
        id<MTLBuffer> args = check ? r->args : b->mtl;
        if (indexed) [p->enc drawIndexedPrimitives:p->pipe->prim indexType:p->ib_format == WGPUIndexFormat_Uint32 ? MTLIndexTypeUInt32 : MTLIndexTypeUInt16 indexBuffer:p->ib_mtl indexBufferOffset:p->ib_offset indirectBuffer:args indirectBufferOffset:at];
        else [p->enc drawPrimitives:p->pipe->prim indirectBuffer:args indirectBufferOffset:at];
    }
}
void wgpuRenderPassEncoderDrawIndirect(WGPURenderPassEncoder p, WGPUBuffer b, uint64_t o) { indirect(p, "wgpuRenderPassEncoderDrawIndirect", b, o, 1, false); }
void wgpuRenderPassEncoderDrawIndexedIndirect(WGPURenderPassEncoder p, WGPUBuffer b, uint64_t o) { indirect(p, "wgpuRenderPassEncoderDrawIndexedIndirect", b, o, 1, true); }
void wgpuRenderPassEncoderMultiDrawIndirect(WGPURenderPassEncoder p, WGPUBuffer b, uint64_t o, uint32_t n) { indirect(p, "wgpuRenderPassEncoderMultiDrawIndirect", b, o, n, false); }
void wgpuRenderPassEncoderMultiDrawIndexedIndirect(WGPURenderPassEncoder p, WGPUBuffer b, uint64_t o, uint32_t n) { indirect(p, "wgpuRenderPassEncoderMultiDrawIndexedIndirect", b, o, n, true); }

static void missing(WGPURenderPassEncoder p, const char *fn, const char *feature) {
    BgnRec *r = begin(p, fn);
    if (r) bgn_rec_error(r, fn, NULL, "Features %s are required but not enabled on the device", feature);
}
/* Metal has no draws with a count in a buffer; the official library refuses them there too. */
void wgpuRenderPassEncoderMultiDrawIndirectCount(WGPURenderPassEncoder p, WGPUBuffer b, uint64_t o, WGPUBuffer c, uint64_t co, uint32_t n) {
    (void)b, (void)o, (void)c, (void)co, (void)n;
    missing(p, "wgpuRenderPassEncoderMultiDrawIndirectCount", "MULTI_DRAW_INDIRECT_COUNT");
}
void wgpuRenderPassEncoderMultiDrawIndexedIndirectCount(WGPURenderPassEncoder p, WGPUBuffer b, uint64_t o, WGPUBuffer c, uint64_t co, uint32_t n) {
    (void)b, (void)o, (void)c, (void)co, (void)n;
    missing(p, "wgpuRenderPassEncoderMultiDrawIndexedIndirectCount", "MULTI_DRAW_INDIRECT_COUNT");
}
void wgpuRenderPassEncoderWriteTimestamp(WGPURenderPassEncoder p, WGPUQuerySet q, uint32_t i) { (void)q, (void)i; missing(p, "wgpuRenderPassEncoderWriteTimestamp", "TIMESTAMP_QUERY_INSIDE_PASSES"); }
void wgpuRenderPassEncoderBeginPipelineStatisticsQuery(WGPURenderPassEncoder p, WGPUQuerySet q, uint32_t i) { (void)q, (void)i; missing(p, "wgpuRenderPassEncoderBeginPipelineStatisticsQuery", "PIPELINE_STATISTICS_QUERY"); }
void wgpuRenderPassEncoderEndPipelineStatisticsQuery(WGPURenderPassEncoder p) { missing(p, "wgpuRenderPassEncoderEndPipelineStatisticsQuery", "PIPELINE_STATISTICS_QUERY"); }

/* ---- Occlusion queries and debug groups --------------------------------------------------------------------------------------- */
void wgpuRenderPassEncoderBeginOcclusionQuery(WGPURenderPassEncoder p, uint32_t i) {
    const char *fn = "wgpuRenderPassEncoderBeginOcclusionQuery";
    BgnRec *r = begin(p, fn);
    if (!r) return;
    if (!p->occlusion) { bgn_rec_error(r, fn, NULL, "The render pass has no occlusion query set"); return; }
    if (i >= p->occlusion->count) { bgn_rec_error(r, fn, NULL, "Query %u is out of range for a query set of size %u", i, p->occlusion->count); return; }
    if (p->query != BGN_NONE) { bgn_rec_error(r, fn, NULL, "A query is already active: %u", p->query); return; }
    if (p->query_used[i]) { bgn_rec_error(r, fn, NULL, "Query %u has already been used within the same renderpass", i); return; }
    p->query_used[i] = 1; /* 2 once something was drawn */
    p->query = i;
    [p->enc setVisibilityResultMode:MTLVisibilityResultModeBoolean offset:(NSUInteger)i * 8];
}
void wgpuRenderPassEncoderEndOcclusionQuery(WGPURenderPassEncoder p) {
    const char *fn = "wgpuRenderPassEncoderEndOcclusionQuery";
    BgnRec *r = begin(p, fn);
    if (!r) return;
    if (p->query == BGN_NONE) { bgn_rec_error(r, fn, NULL, "No occlusion query is active"); return; }
    [p->enc setVisibilityResultMode:MTLVisibilityResultModeDisabled offset:0];
    p->query = BGN_NONE;
}

static NSString *text(WGPUStringView s) {
    NSString *t = [[NSString alloc] initWithBytes:s.data ? s.data : "" length:bgn_sv_len(s) encoding:NSUTF8StringEncoding];
    return t ? t : @"";
}
void wgpuRenderPassEncoderInsertDebugMarker(WGPURenderPassEncoder p, WGPUStringView label) {
    if (begin(p, "wgpuRenderPassEncoderInsertDebugMarker")) @autoreleasepool { [p->enc insertDebugSignpost:text(label)]; }
}
void wgpuRenderPassEncoderPushDebugGroup(WGPURenderPassEncoder p, WGPUStringView label) {
    if (!begin(p, "wgpuRenderPassEncoderPushDebugGroup")) return;
    p->debug_depth++;
    @autoreleasepool { [p->enc pushDebugGroup:text(label)]; }
}
void wgpuRenderPassEncoderPopDebugGroup(WGPURenderPassEncoder p) {
    const char *fn = "wgpuRenderPassEncoderPopDebugGroup";
    BgnRec *r = begin(p, fn);
    if (!r) return;
    if (!p->debug_depth) { bgn_rec_error(r, fn, NULL, "Cannot pop debug group, because number of pushed debug groups is zero"); return; }
    p->debug_depth--;
    [p->enc popDebugGroup];
}
