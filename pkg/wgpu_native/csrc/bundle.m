/* Render bundles: commands are checked by a render pass without a Metal encoder and replayed later. */
#include "bgn_internal.h"

enum { OP_PIPELINE, OP_GROUP, OP_IMMEDIATES, OP_VERTEX, OP_INDEX, OP_DRAW, OP_DRAW_INDEXED, OP_DRAW_INDIRECT, OP_DRAW_INDEXED_INDIRECT };
struct BgnCmd {
    uint32_t op, a, b, c, d, e;
    void *obj;
    uint64_t offset, size;
};

WGPURenderBundleEncoder wgpuDeviceCreateRenderBundleEncoder(WGPUDevice d, WGPURenderBundleEncoderDescriptor const *desc) {
    NEED(d, "device");
    const char *fn = "wgpuDeviceCreateRenderBundleEncoder";
    if (!desc) bgn_panic("%s: invalid descriptor", fn);
    static _Atomic uint64_t next = 1;
    WGPURenderBundleEncoder e = bgn_new(sizeof *e, BGN_BUNDLE_ENCODER, d, desc->label);
    const char *label = bgn_label(e);
    e->obj.error = true;
    e->rec.device = d;
    e->rec.serial = 1ull << 63 | atomic_fetch_add(&next, 1); /* never equal to a real recording's */
    if (!bgn_alive(d, fn, label)) return e;
    if (desc->colorFormatCount > d->limits.maxColorAttachments || desc->colorFormatCount > BGN_MAX_COLOR) { bgn_error(d, fn, label, "The number of color attachments %zu exceeds the limit %u", desc->colorFormatCount, d->limits.maxColorAttachments); return e; }
    uint32_t count = desc->sampleCount;
    if (!count || count > 32 || count & (count - 1) || ![d->mtl supportsTextureSampleCount:count]) { bgn_error(d, fn, label, "Invalid sample count %u", count); return e; }
    WGPURenderPassEncoder p = e->state = bgn_new(sizeof *p, BGN_RENDER_PASS, d, desc->label);
    bgn_render_state_init(p);
    p->targets.ncolor = (uint32_t)desc->colorFormatCount;
    p->targets.samples = count;
    for (uint32_t i = 0; i < p->targets.ncolor; i++) {
        WGPUTextureFormat f = p->targets.color[i] = desc->colorFormats[i];
        if (f && !(bgn_format_flags(d, f) & FMT_RENDER && bgn_format(f)->aspects & ASPECT_COLOR)) { bgn_error(d, fn, label, "Format %s of color attachment %u is not renderable", bgn_format_name(f), i); return e; }
    }
    p->targets.depth = desc->depthStencilFormat;
    p->depth_ro = p->stencil_ro = true;
    if (desc->depthStencilFormat) {
        const BgnFormat *f = bgn_format(desc->depthStencilFormat);
        if (!f || f->aspects & ASPECT_COLOR) { bgn_error(d, fn, label, "Format %s is not a depth-stencil format", bgn_format_name(desc->depthStencilFormat)); return e; }
        p->depth_ro = !(f->aspects & ASPECT_DEPTH) || desc->depthReadOnly;
        p->stencil_ro = !(f->aspects & ASPECT_STENCIL) || desc->stencilReadOnly;
    }
    e->depth_ro = p->depth_ro;
    e->stencil_ro = p->stencil_ro;
    p->rec = &e->rec;
    p->blend_set = true; /* bundles use the constant of the pass */
    e->obj.error = false;
    return e;
}

/* ---- Recording ----------------------------------------------------------------------------------------------- */
static bool begin(WGPURenderBundleEncoder e, const char *fn) {
    if (unlikely(!e)) bgn_panic("%s: invalid render bundle encoder (NULL)", fn);
    if (e->finished) bgn_error(e->obj.device, fn, bgn_label(e), "Render bundle encoder is already finished");
    return !e->finished && !e->obj.error && !e->rec.err;
}

/* After the check of a command: keeps what it used alive and remembers it. */
static BgnCmd *record(WGPURenderBundleEncoder e, uint32_t op, void *obj) {
    static _Thread_local BgnCmd nowhere;
    for (; e->nref < e->rec.nused; e->nref++) bgn_ref(e->rec.used[e->nref]);
    if (e->rec.err) return &nowhere;
    BGN_GROW(e->cmds, e->ncmds, e->ccmds);
    BgnCmd *c = &e->cmds[e->ncmds++];
    memset(c, 0, sizeof *c);
    c->op = op;
    c->obj = obj;
    return c;
}

static uint32_t store(WGPURenderBundleEncoder e, const void *data, size_t size) {
    uint32_t at = e->ndata;
    if (size > e->cdata - e->ndata) {
        e->cdata = (uint32_t)MAX2(e->cdata * 2, e->ndata + size + 256);
        e->data = bgn_realloc(e->data, e->cdata);
    }
    if (size) memcpy(e->data + at, data, size);
    e->ndata += ALIGN_UP((uint32_t)size, 4);
    return at;
}

void wgpuRenderBundleEncoderSetPipeline(WGPURenderBundleEncoder e, WGPURenderPipeline q) {
    if (!begin(e, "wgpuRenderBundleEncoderSetPipeline")) return;
    wgpuRenderPassEncoderSetPipeline(e->state, q);
    record(e, OP_PIPELINE, q);
}
void wgpuRenderBundleEncoderSetBindGroup(WGPURenderBundleEncoder e, uint32_t index, WGPUBindGroup g, size_t n, uint32_t const *offsets) {
    if (!begin(e, "wgpuRenderBundleEncoderSetBindGroup")) return;
    wgpuRenderPassEncoderSetBindGroup(e->state, index, g, n, offsets);
    BgnCmd *c = record(e, OP_GROUP, g);
    c->a = index;
    c->b = (uint32_t)n;
    c->c = store(e, offsets, n * 4);
}
void wgpuRenderBundleEncoderSetImmediates(WGPURenderBundleEncoder e, uint32_t offset, void const *data, size_t size) {
    if (!begin(e, "wgpuRenderBundleEncoderSetImmediates")) return;
    wgpuRenderPassEncoderSetImmediates(e->state, offset, data, size);
    BgnCmd *c = record(e, OP_IMMEDIATES, NULL);
    if (e->rec.err) return;
    c->a = offset;
    c->b = (uint32_t)size;
    c->c = store(e, data, size);
}
void wgpuRenderBundleEncoderSetVertexBuffer(WGPURenderBundleEncoder e, uint32_t slot, WGPUBuffer b, uint64_t offset, uint64_t size) {
    if (!begin(e, "wgpuRenderBundleEncoderSetVertexBuffer")) return;
    wgpuRenderPassEncoderSetVertexBuffer(e->state, slot, b, offset, size);
    BgnCmd *c = record(e, OP_VERTEX, b);
    c->a = slot;
    c->offset = offset;
    c->size = size;
}
void wgpuRenderBundleEncoderSetIndexBuffer(WGPURenderBundleEncoder e, WGPUBuffer b, WGPUIndexFormat format, uint64_t offset, uint64_t size) {
    if (!begin(e, "wgpuRenderBundleEncoderSetIndexBuffer")) return;
    wgpuRenderPassEncoderSetIndexBuffer(e->state, b, format, offset, size);
    BgnCmd *c = record(e, OP_INDEX, b);
    c->a = format;
    c->offset = offset;
    c->size = size;
}
void wgpuRenderBundleEncoderDraw(WGPURenderBundleEncoder e, uint32_t n, uint32_t instances, uint32_t first, uint32_t first_instance) {
    if (!begin(e, "wgpuRenderBundleEncoderDraw")) return;
    wgpuRenderPassEncoderDraw(e->state, n, instances, first, first_instance);
    BgnCmd *c = record(e, OP_DRAW, NULL);
    c->a = n; c->b = instances; c->c = first; c->d = first_instance;
}
void wgpuRenderBundleEncoderDrawIndexed(WGPURenderBundleEncoder e, uint32_t n, uint32_t instances, uint32_t first, int32_t base, uint32_t first_instance) {
    if (!begin(e, "wgpuRenderBundleEncoderDrawIndexed")) return;
    wgpuRenderPassEncoderDrawIndexed(e->state, n, instances, first, base, first_instance);
    BgnCmd *c = record(e, OP_DRAW_INDEXED, NULL);
    c->a = n; c->b = instances; c->c = first; c->d = (uint32_t)base; c->e = first_instance;
}
void wgpuRenderBundleEncoderDrawIndirect(WGPURenderBundleEncoder e, WGPUBuffer b, uint64_t offset) {
    if (!begin(e, "wgpuRenderBundleEncoderDrawIndirect")) return;
    wgpuRenderPassEncoderDrawIndirect(e->state, b, offset);
    record(e, OP_DRAW_INDIRECT, b)->offset = offset;
}
void wgpuRenderBundleEncoderDrawIndexedIndirect(WGPURenderBundleEncoder e, WGPUBuffer b, uint64_t offset) {
    if (!begin(e, "wgpuRenderBundleEncoderDrawIndexedIndirect")) return;
    wgpuRenderPassEncoderDrawIndexedIndirect(e->state, b, offset);
    record(e, OP_DRAW_INDEXED_INDIRECT, b)->offset = offset;
}

/* Markers in bundles are ignored, as in the official library. */
void wgpuRenderBundleEncoderInsertDebugMarker(WGPURenderBundleEncoder e, WGPUStringView label) { NEED(e, "render bundle encoder"); (void)e, (void)label; }
void wgpuRenderBundleEncoderPushDebugGroup(WGPURenderBundleEncoder e, WGPUStringView label) { NEED(e, "render bundle encoder"); (void)e, (void)label; }
void wgpuRenderBundleEncoderPopDebugGroup(WGPURenderBundleEncoder e) { NEED(e, "render bundle encoder"); (void)e; }

WGPURenderBundle wgpuRenderBundleEncoderFinish(WGPURenderBundleEncoder e, WGPURenderBundleDescriptor const *desc) {
    NEED(e, "render bundle encoder");
    const char *fn = "wgpuRenderBundleEncoderFinish";
    WGPUDevice d = e->obj.device;
    WGPURenderBundle b = bgn_new(sizeof *b, BGN_RENDER_BUNDLE, d, desc ? desc->label : (WGPUStringView){0});
    b->obj.error = true;
    if (e->finished || e->obj.error) {
        bgn_error(d, fn, bgn_label(e), e->finished ? "Render bundle encoder is already finished" : "Render bundle encoder is invalid");
        return b;
    }
    e->finished = true;
    if (e->rec.err) { bgn_error(d, fn, bgn_label(e), "%s", e->rec.err); return b; }
    b->targets = e->state->targets;
    b->depth_ro = e->depth_ro;
    b->stencil_ro = e->stencil_ro;
    b->cmds = e->cmds;
    b->ncmds = e->ncmds;
    b->data = e->data;
    b->used = e->rec.used;
    b->nused = e->rec.nused;
    e->cmds = NULL;
    e->data = NULL;
    e->rec.used = NULL;
    e->rec.nused = 0;
    b->obj.error = false;
    return b;
}

void bgn_bundle_encoder_free(WGPURenderBundleEncoder e) {
    for (uint32_t i = 0; i < e->rec.nused; i++) bgn_unref(e->rec.used[i]);
    free(e->rec.used);
    free(e->rec.inits);
    free(e->rec.err);
    free(e->cmds);
    free(e->data);
    if (e->state) { e->state->rec = NULL; bgn_unref(e->state); }
    free(e);
}

void bgn_bundle_free(WGPURenderBundle b) {
    for (uint32_t i = 0; i < b->nused; i++) bgn_unref(b->used[i]);
    free(b->used);
    free(b->cmds);
    free(b->data);
    free(b);
}

/* ---- Replay ---------------------------------------------------------------------------------------------------------- */
static void replay(WGPURenderPassEncoder p, WGPURenderBundle b) {
    for (const BgnCmd *c = b->cmds, *end = c + b->ncmds; c < end; c++) switch (c->op) {
        case OP_PIPELINE: wgpuRenderPassEncoderSetPipeline(p, c->obj); break;
        case OP_GROUP: wgpuRenderPassEncoderSetBindGroup(p, c->a, c->obj, c->b, (const uint32_t *)(b->data + c->c)); break;
        case OP_IMMEDIATES: wgpuRenderPassEncoderSetImmediates(p, c->a, b->data + c->c, c->b); break;
        case OP_VERTEX: wgpuRenderPassEncoderSetVertexBuffer(p, c->a, c->obj, c->offset, c->size); break;
        case OP_INDEX: wgpuRenderPassEncoderSetIndexBuffer(p, c->obj, (WGPUIndexFormat)c->a, c->offset, c->size); break;
        case OP_DRAW: wgpuRenderPassEncoderDraw(p, c->a, c->b, c->c, c->d); break;
        case OP_DRAW_INDEXED: wgpuRenderPassEncoderDrawIndexed(p, c->a, c->b, c->c, (int32_t)c->d, c->e); break;
        case OP_DRAW_INDIRECT: wgpuRenderPassEncoderDrawIndirect(p, c->obj, c->offset); break;
        case OP_DRAW_INDEXED_INDIRECT: wgpuRenderPassEncoderDrawIndexedIndirect(p, c->obj, c->offset); break;
    }
}

/* Bundles neither see nor leave pipelines, bind groups and buffers of the pass. */
static void reset(WGPURenderPassEncoder p) {
    p->pipe = NULL;
    memset(p->b.bg, 0, sizeof p->b.bg);
    memset(p->vb, 0, sizeof p->vb);
    p->ib = NULL;
    p->b.dirty |= DIRTY_GROUPS | DIRTY_PIPE | DIRTY_VB;
}

void wgpuRenderPassEncoderExecuteBundles(WGPURenderPassEncoder p, size_t n, WGPURenderBundle const *list) {
    NEED(p, "render pass encoder");
    const char *fn = "wgpuRenderPassEncoderExecuteBundles";
    BgnRec *r = p->rec;
    if (!r) {
        if (!p->obj.error) bgn_error(p->obj.device, fn, bgn_label(p), "The render pass has already ended");
        return;
    }
    reset(p);
    bool blend_set = p->blend_set;
    p->blend_set = true;
    for (size_t i = 0; i < n && !r->err; i++) {
        WGPURenderBundle b = list[i];
        if (!bgn_check(r, fn, b)) return;
        const BgnTargets *x = &p->targets, *y = &b->targets;
        if (memcmp(x->color, y->color, sizeof x->color) || x->depth != y->depth || x->samples != y->samples) { bgn_rec_error(r, fn, NULL, "Render bundle targets of RenderBundle with '%s' label (depth format %s, %u samples) are incompatible with the render pass (depth format %s, %u samples)", bgn_label(b), bgn_format_name(y->depth), y->samples, bgn_format_name(x->depth), x->samples); return; }
        if (p->depth_ro && !b->depth_ro) { bgn_rec_error(r, fn, NULL, "Render bundle has incompatible read-only depth flag: bundle has flag false, while the pass has flag true. Read-only renderpasses are only compatible with read-only bundles for that aspect."); return; }
        if (p->stencil_ro && !b->stencil_ro) { bgn_rec_error(r, fn, NULL, "Render bundle has incompatible read-only stencil flag: bundle has flag false, while the pass has flag true. Read-only renderpasses are only compatible with read-only bundles for that aspect."); return; }
        bgn_rec_use(r, b);
        replay(p, b);
        reset(p);
    }
    p->blend_set = blend_set;
}
