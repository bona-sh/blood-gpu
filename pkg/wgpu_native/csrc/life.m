/* Object creation, reference counts and delayed destruction. */
#include "bgn_internal.h"

_Atomic int64_t bgn_live[BGN_KIND_COUNT];

const char *bgn_kind_name(BgnKind k) {
    static const char *const names[BGN_KIND_COUNT] = {
        "Adapter", "Device", "Queue", "PipelineLayout", "ShaderModule", "BindGroupLayout", "BindGroup",
        "CommandBuffer", "RenderBundle", "RenderPipeline", "ComputePipeline", "QuerySet", "Buffer",
        "Texture", "TextureView", "Sampler", "Surface", "CommandEncoder", "RenderPass", "ComputePass",
        "RenderBundleEncoder"};
    return names[k];
}

void *bgn_new(size_t size, BgnKind kind, WGPUDevice device, WGPUStringView label) {
    BgnObj *o = bgn_calloc(1, size);
    atomic_store_explicit(&o->refs, 1, memory_order_relaxed);
    o->kind = kind;
    o->device = device;
    o->label = bgn_sv_dup(label);
    if (device) atomic_fetch_add_explicit(&device->inner, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&bgn_live[kind], 1, memory_order_relaxed);
    return o;
}

bool bgn_try_ref(BgnObj *o) {
    uint32_t n = atomic_load(&o->refs);
    while (n)
        if (atomic_compare_exchange_weak(&o->refs, &n, n + 1)) return true;
    return false;
}

void bgn_free_object(BgnObj *o) {
    WGPUDevice d = o->device;
    char *label = o->label;
    atomic_fetch_sub_explicit(&bgn_live[o->kind], 1, memory_order_relaxed);
    switch ((BgnKind)o->kind) { /* each frees the object itself */
    case BGN_BUFFER: bgn_buffer_free((WGPUBuffer)o); break;
    case BGN_TEXTURE: bgn_texture_free((WGPUTexture)o); break;
    case BGN_TEXTURE_VIEW: bgn_view_free((WGPUTextureView)o); break;
    case BGN_SAMPLER: bgn_sampler_free((WGPUSampler)o); break;
    case BGN_QUERY_SET: bgn_query_set_free((WGPUQuerySet)o); break;
    case BGN_BIND_GROUP: bgn_bind_group_free((WGPUBindGroup)o); break;
    case BGN_BIND_GROUP_LAYOUT: bgn_bind_group_layout_free((WGPUBindGroupLayout)o); break;
    case BGN_PIPELINE_LAYOUT: bgn_pipeline_layout_free((WGPUPipelineLayout)o); break;
    case BGN_SHADER_MODULE: bgn_shader_module_free((WGPUShaderModule)o); break;
    case BGN_RENDER_PIPELINE: bgn_render_pipeline_free((WGPURenderPipeline)o); break;
    case BGN_COMPUTE_PIPELINE: bgn_compute_pipeline_free((WGPUComputePipeline)o); break;
    case BGN_RENDER_BUNDLE: bgn_bundle_free((WGPURenderBundle)o); break;
    case BGN_BUNDLE_ENCODER: bgn_bundle_encoder_free((WGPURenderBundleEncoder)o); break;
    case BGN_COMMAND_ENCODER: bgn_command_encoder_free((WGPUCommandEncoder)o); break;
    case BGN_COMMAND_BUFFER: bgn_command_buffer_free((WGPUCommandBuffer)o); break;
    case BGN_RENDER_PASS: bgn_render_pass_free((WGPURenderPassEncoder)o); break;
    case BGN_COMPUTE_PASS: bgn_compute_pass_free((WGPUComputePassEncoder)o); break;
    case BGN_SURFACE: bgn_surface_free((WGPUSurface)o); break;
    case BGN_ADAPTER: bgn_adapter_free((WGPUAdapter)o); break;
    case BGN_DEVICE: case BGN_QUEUE: case BGN_KIND_COUNT: bgn_panic("object kind %d is not freed here", o->kind);
    }
    free(label);
    if (d) bgn_device_unref_inner(d);
}

void bgn_unref(void *obj) {
    BgnObj *o = obj;
    if (!o || atomic_fetch_sub_explicit(&o->refs, 1, memory_order_acq_rel) != 1) return;
    switch (o->kind) {
    /* Recorded work can point at these. */
    case BGN_BUFFER: case BGN_TEXTURE: case BGN_TEXTURE_VIEW: case BGN_QUERY_SET: case BGN_BIND_GROUP:
    case BGN_RENDER_PIPELINE: case BGN_COMPUTE_PIPELINE: case BGN_PIPELINE_LAYOUT: case BGN_BIND_GROUP_LAYOUT:
    case BGN_RENDER_BUNDLE:
        bgn_retire(o->device, o);
        return;
    default: bgn_free_object(o);
    }
}

#define REF(T, t) \
    void wgpu##T##AddRef(WGPU##T t) { if (!t) bgn_panic("wgpu" #T "AddRef: NULL object"); bgn_ref(t); } \
    void wgpu##T##Release(WGPU##T t) { if (!t) bgn_panic("wgpu" #T "Release: NULL object"); bgn_unref(t); }
REF(Adapter, o) REF(BindGroup, o) REF(BindGroupLayout, o) REF(CommandBuffer, o)
REF(CommandEncoder, o) REF(ComputePassEncoder, o) REF(ComputePipeline, o) REF(PipelineLayout, o)
REF(QuerySet, o) REF(RenderBundle, o) REF(RenderBundleEncoder, o) REF(RenderPassEncoder, o)
REF(RenderPipeline, o) REF(Sampler, o) REF(ShaderModule, o) REF(Surface, o) REF(Texture, o) REF(TextureView, o)

/* ---- Epochs: serials of encoders that may still run, and objects waiting for them ------------- */
static bool grave_push(WGPUDevice d, void *ptr, int what) {
    os_unfair_lock_lock(&d->life);
    if (d->oldest > d->serial) { /* nothing is recorded or running */
        os_unfair_lock_unlock(&d->life);
        return false;
    }
    if (d->ngraves == d->cgraves) {
        uint32_t cap = d->cgraves ? d->cgraves * 2 : 256;
        BgnGrave *g = bgn_calloc(cap, sizeof *g);
        for (uint32_t i = 0; i < d->ngraves; i++) g[i] = d->graves[(d->grave_head + i) % d->cgraves];
        free(d->graves);
        d->graves = g;
        d->cgraves = cap;
        d->grave_head = 0;
    }
    d->graves[(d->grave_head + d->ngraves++) % d->cgraves] = (BgnGrave){d->serial, ptr, what};
    os_unfair_lock_unlock(&d->life);
    return true;
}

void bgn_retire(WGPUDevice d, void *obj) {
    if (!grave_push(d, obj, GRAVE_OBJECT)) bgn_free_object(obj);
}

void bgn_retire_id(WGPUDevice d, id object) {
    if (!object) return;
    void *p = (__bridge_retained void *)object;
    if (!grave_push(d, p, GRAVE_ID)) CFRelease(p);
}

static void drop_mtl(WGPUDevice d, BgnObj *o) {
    void *m;
    os_unfair_lock_lock(&d->life); /* against wgpuTextureCreateView */
    if (o->kind == BGN_BUFFER) { m = (__bridge_retained void *)((WGPUBuffer)o)->mtl; ((WGPUBuffer)o)->mtl = nil; }
    else { m = (__bridge_retained void *)((WGPUTexture)o)->mtl; ((WGPUTexture)o)->mtl = nil; }
    os_unfair_lock_unlock(&d->life);
    if (m) CFRelease(m);
    bgn_unref(o);
}

void bgn_retire_mtl(void *obj) {
    BgnObj *o = obj;
    bgn_ref(o);
    if (!grave_push(o->device, o, GRAVE_MTL)) drop_mtl(o->device, o);
}

uint64_t bgn_epoch_begin(WGPUDevice d) {
    os_unfair_lock_lock(&d->life);
    uint64_t s = ++d->serial;
    if (s - d->oldest >= d->cepochs) {
        uint32_t cap = d->cepochs ? d->cepochs * 2 : 64;
        uint8_t *e = bgn_calloc(cap, 1);
        for (uint64_t i = d->oldest; i < s; i++) e[i % cap] = d->epochs[i % d->cepochs];
        free(d->epochs);
        d->epochs = e;
        d->cepochs = cap;
    }
    d->epochs[s % d->cepochs] = 0;
    os_unfair_lock_unlock(&d->life);
    return s;
}

void bgn_epoch_end(WGPUDevice d, uint64_t serial) {
    os_unfair_lock_lock(&d->life);
    d->epochs[serial % d->cepochs] = 1;
    while (d->oldest <= d->serial && d->epochs[d->oldest % d->cepochs]) d->oldest++;
    for (;;) {
        BgnGrave batch[64];
        uint32_t n = 0;
        while (n < COUNT_OF(batch) && d->ngraves && d->graves[d->grave_head].tag < d->oldest) {
            batch[n++] = d->graves[d->grave_head];
            d->grave_head = (d->grave_head + 1) % d->cgraves;
            d->ngraves--;
        }
        if (!n) break;
        os_unfair_lock_unlock(&d->life);
        for (uint32_t i = 0; i < n; i++) {
            if (batch[i].what == GRAVE_ID) CFRelease(batch[i].ptr);
            else if (batch[i].what == GRAVE_MTL) drop_mtl(d, batch[i].ptr);
            else bgn_free_object(batch[i].ptr);
        }
        os_unfair_lock_lock(&d->life);
    }
    os_unfair_lock_unlock(&d->life);
}

/* ---- Recordings -------------------------------------------------------------------------------- */
BgnRec *bgn_rec_new(WGPUDevice d) {
    os_unfair_lock_lock(&d->life);
    BgnRec *r = d->free_recs;
    if (r) d->free_recs = r->next;
    os_unfair_lock_unlock(&d->life);
    if (!r) r = bgn_calloc(1, sizeof *r);
    r->next = NULL;
    r->device = d;
    r->serial = bgn_epoch_begin(d);
    @autoreleasepool {
        r->cb = [d->mq commandBufferWithUnretainedReferences];
    }
    if (!r->cb) bgn_panic("Metal did not return a command buffer");
    return r;
}

void bgn_rec_close(BgnRec *r) {
    if (r->blit) { [r->blit endEncoding]; r->blit = nil; }
    if (r->compute) { [r->compute endEncoding]; r->compute = nil; }
}

void bgn_rec_recycle(WGPUDevice d, BgnRec *r) {
    uint64_t serial = r->serial;
    r->cb = nil;
    [r->before removeAllObjects];
    [r->groups removeAllObjects];
    r->nused = r->ninits = r->ndiscards = r->nargs = 0;
    r->wrote_indirect = r->timed = r->waited = false;
    r->nwaits = 0;
    free(r->err);
    r->err = NULL;
    os_unfair_lock_lock(&d->life);
    r->next = d->free_recs;
    d->free_recs = r;
    os_unfair_lock_unlock(&d->life);
    bgn_epoch_end(d, serial);
}

void bgn_rec_drop(WGPUDevice d, BgnRec *r) {
    @autoreleasepool {
        bgn_rec_close(r);
        r->run = 0;
        bgn_args_end(r);
        bgn_rec_recycle(d, r);
    }
}

void bgn_rec_use_slow(BgnRec *r, BgnObj *o) {
    atomic_store_explicit(&o->mark, r->serial, memory_order_relaxed);
    BGN_GROW(r->used, r->nused, r->cused);
    r->used[r->nused++] = o;
}

id<MTLBlitCommandEncoder> bgn_rec_blit(BgnRec *r) {
    if (r->blit) return r->blit;
    bgn_rec_close(r);
    @autoreleasepool {
        r->blit = [r->cb blitCommandEncoder];
    }
    return r->blit;
}

void bgn_rec_init(BgnRec *r, WGPUTexture t, uint32_t aspects, uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers, uint8_t op) {
    /* Nothing to track once everything holds data. Only a discard can change that, also one in an encoder that is recorded
     * later but submitted earlier, so what can be discarded is always tracked. */
    if (op != INIT_DISCARDED && !(t->usage & WGPUTextureUsage_RenderAttachment) && !atomic_load_explicit(&t->uninit, memory_order_acquire)) return;
    if (r->ndiscards && op != INIT_DISCARDED) {
        for (uint32_t i = 0; i < r->ndiscards;) {
            BgnInit *x = &r->discards[i];
            bool hit = x->tex == t && x->aspects & aspects && x->mip >= mip && x->mip < mip + mips && x->layer >= layer && x->layer < layer + layers;
            if (hit) *x = r->discards[--r->ndiscards]; else i++;
        }
    }
    BGN_GROW(r->inits, r->ninits, r->cinits);
    r->inits[r->ninits++] = (BgnInit){t, mip, mips, layer, layers, op, aspects};
}
