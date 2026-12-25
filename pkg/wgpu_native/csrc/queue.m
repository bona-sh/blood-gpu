/* The queue: uploads, submission, completion, callbacks, texture zero-initialisation. */
#include "bgn_internal.h"
#include <stdio.h>

#define CHUNK_SIZE (4ull << 20)
#define IDLE_CHUNK_BYTES (128ull << 20)
#define PENDING_LIMIT (256ull << 20)
#define ZERO_SIZE (4ull << 20)
#define IN_USE UINT64_MAX

/* ---- Completion ------------------------------------------------------------------------------------ */
static void submission_done(WGPUDevice d, BgnSubmission *s) {
    if (atomic_fetch_sub(&s->remaining, 1) != 1) return;
    BgnSubmission *finished = NULL, **tail = &finished;
    uint64_t upto = 0;
    os_unfair_lock_lock(&d->life);
    while (d->running && !atomic_load(&d->running->remaining)) {
        BgnSubmission *x = d->running;
        d->running = x->next;
        if (!d->running) d->running_tail = &d->running;
        x->next = NULL;
        *tail = x;
        tail = &x->next;
        upto = x->index;
    }
    os_unfair_lock_unlock(&d->life);
    if (!upto) return;
    for (BgnSubmission *x = finished; x; x = x->next)
        for (BgnHeld *h; (h = x->held); free(h)) {
            x->held = h->next;
            [h->cb commit];
        }
    /* First the release of what they used, so that waiting for the GPU also waits for that. */
    for (BgnSubmission *x = finished; x; x = x->next)
        while (x->recs) {
            BgnRec *r = x->recs;
            x->recs = r->next;
            bgn_rec_recycle(d, r);
        }
    pthread_mutex_lock(&d->done_lock);
    /* Two handlers can get here in either order. */
    if (upto > atomic_load(&d->completed)) atomic_store(&d->completed, upto);
    pthread_cond_broadcast(&d->done_cond);
    pthread_mutex_unlock(&d->done_lock);
    while (finished) {
        BgnSubmission *x = finished;
        finished = x->next;
        free(x);
        bgn_device_unref_inner(d);
    }
}

static void command_buffer_done(WGPUDevice d, BgnSubmission *s, id<MTLCommandBuffer> cb) {
    if (cb.status == MTLCommandBufferStatusError) {
        char *text = bgn_format_text("GPU command buffer '%s' failed: %s", cb.label ? cb.label.UTF8String : "", cb.error.description.UTF8String);
        fprintf(stderr, "blood-gpu: %s\n", text);
        char *none = NULL;
        if (atomic_load(&d->gpu_failed) || !atomic_compare_exchange_strong(&d->gpu_error, &none, text)) free(text);
        atomic_store(&d->gpu_failed, true);
    }
    submission_done(d, s);
}

void bgn_wait_for(WGPUDevice d, uint64_t submission) {
    if (atomic_load(&d->completed) >= submission) return;
    pthread_mutex_lock(&d->done_lock);
    while (atomic_load(&d->completed) < submission) pthread_cond_wait(&d->done_cond, &d->done_lock);
    pthread_mutex_unlock(&d->done_lock);
}

/* Commits once submission `after` has finished. What is committed meanwhile stays behind it. */
static void commit_after(WGPUDevice d, uint64_t after, id<MTLCommandBuffer> cb) {
    [cb enqueue];
    os_unfair_lock_lock(&d->life);
    BgnSubmission *s = d->running;
    while (s && s->index != after) s = s->next;
    if (s) {
        BgnHeld *h = bgn_calloc(1, sizeof *h);
        *h = (BgnHeld){cb, s->held};
        s->held = h;
    }
    os_unfair_lock_unlock(&d->life);
    if (!s) [cb commit];
}

/* qlock held. Commits `list` as submission `index`, those in `waiting` after the last one with timestamps. */
static void commit_list(WGPUDevice d, uint64_t index, BgnRec *recs, NSMutableArray<id<MTLCommandBuffer>> *list, NSMutableIndexSet *waiting) {
    BgnSubmission *s = bgn_calloc(1, sizeof *s);
    s->index = index;
    s->recs = recs;
    atomic_store(&s->remaining, (uint32_t)list.count);
    atomic_fetch_add(&d->inner, 1);
    os_unfair_lock_lock(&d->life);
    *d->running_tail = s;
    d->running_tail = &s->next;
    os_unfair_lock_unlock(&d->life);
    atomic_store(&d->submitted, index);
    NSUInteger i = 0;
    for (id<MTLCommandBuffer> cb in list) {
        [cb addCompletedHandler:^(id<MTLCommandBuffer> c) { command_buffer_done(d, s, c); }];
        if ([waiting containsIndex:i++]) commit_after(d, d->timed, cb);
        else [cb commit];
    }
    [list removeAllObjects];
    [waiting removeAllIndexes];
}

/* qlock held. Takes the list of closed recordings and commits them, as one submission or, when some of it reads
 * timestamps written in front of it, as several. */
static uint64_t commit(WGPUDevice d, BgnRec *recs) {
    uint64_t index = atomic_load(&d->submitted) + 1, last = index;
    bool timed = false;
    for (BgnRec *r = recs; r; r = r->next) {
        for (uint32_t i = 0; i < r->nwaits; i++) {
            if (timed || r->waits[i].timed) last++;
            timed = false;
        }
        timed |= r->timed;
    }
    for (BgnRec *r = recs; r; r = r->next)
        for (uint32_t i = 0; i < r->nused; i++) {
            if (r->used[i]->kind != BGN_BUFFER) continue;
            WGPUBuffer b = (WGPUBuffer)r->used[i];
            atomic_store_explicit(&b->last_submit, last, memory_order_relaxed);
            atomic_store_explicit(&b->pending_write, false, memory_order_relaxed);
        }
    for (BgnChunk *c = d->chunks; c; c = c->next)
        if (c->last_submit == IN_USE) c->last_submit = last;
    timed = false;
    @autoreleasepool {
        /* A list of its own, because the recordings may be recycled as soon as the last command buffer is committed. */
        NSMutableArray<id<MTLCommandBuffer>> *list = [NSMutableArray new];
        NSMutableIndexSet *waiting = [NSMutableIndexSet new];
        for (BgnRec *r = recs; r; r = r->next) {
            uint32_t n = (uint32_t)r->before.count, w = 0;
            for (uint32_t i = 0; i <= n; i++) {
                if (w < r->nwaits && r->waits[w].at == i) {
                    if (timed || r->waits[w].timed) {
                        commit_list(d, index, NULL, list, waiting);
                        d->timed = index++;
                    }
                    timed = false;
                    w++;
                    [waiting addIndex:list.count];
                }
                [list addObject:i < n ? r->before[i] : r->cb];
            }
            timed |= r->timed;
        }
        commit_list(d, index, recs, list, waiting);
        if (timed) d->timed = index;
    }
    return index;
}

/* ---- Pending writes ----------------------------------------------------------------------------------- */
BgnRec *bgn_pending(WGPUDevice d) {
    if (!d->pending) d->pending = bgn_rec_new(d);
    return d->pending;
}

static BgnRec *take_pending(WGPUDevice d) {
    BgnRec *r = d->pending;
    if (r) bgn_rec_close(r);
    d->pending = NULL;
    d->pending_bytes = 0;
    return r;
}

void bgn_flush_pending(WGPUDevice d) {
    BgnRec *r = take_pending(d);
    if (r) commit(d, r);
}

/* qlock held: `size` bytes of upload memory, valid until the pending writes have executed. */
static uint8_t *staging(WGPUDevice d, uint64_t size, __strong id<MTLBuffer> *buf, uint64_t *offset) {
    BgnChunk *c = d->chunk;
    if (c && c->size - c->used < size) c = NULL;
    if (!c) {
        uint64_t done = atomic_load(&d->completed), idle = 0;
        for (BgnChunk **p = &d->chunks; *p;) {
            BgnChunk *x = *p;
            if (x->last_submit > done) { p = &x->next; continue; }
            x->used = 0;
            if (x->size >= size && (!c || x->size < c->size)) c = x;
            else if ((idle += x->size) > IDLE_CHUNK_BYTES && x != d->chunk) {
                *p = x->next;
                x->buf = nil;
                free(x);
                continue;
            }
            p = &x->next;
        }
    }
    if (!c) {
        uint64_t n = MAX2(ALIGN_UP(size, 1ull << 16), CHUNK_SIZE);
        id<MTLBuffer> m = [d->mtl newBufferWithLength:n options:MTLResourceStorageModeShared];
        if (!m) return NULL;
        c = bgn_calloc(1, sizeof *c);
        c->buf = m;
        c->ptr = m.contents;
        c->size = n;
        c->next = d->chunks;
        d->chunks = c;
    }
    if (c->size == CHUNK_SIZE) d->chunk = c; /* larger ones hold a single upload */
    c->last_submit = IN_USE;
    *buf = c->buf;
    *offset = c->used;
    uint8_t *p = c->ptr + c->used;
    c->used = MIN2(ALIGN_UP(c->used + size, 16), c->size);
    d->pending_bytes += size;
    return p;
}

void wgpuQueueWriteBuffer(WGPUQueue q, WGPUBuffer b, uint64_t offset, void const *data, size_t size) {
    NEED(q, "queue");
    NEED(b, "buffer");
    const char *fn = "wgpuQueueWriteBuffer";
    WGPUDevice d = q->obj.device;
    char *why = NULL;
    bool oom = false;
    pthread_mutex_lock(&d->qlock);
    if (atomic_load(&d->lost)) why = bgn_format_text("Parent device is lost");
    else if (b->obj.error) why = bgn_format_text("Buffer with '%s' label is invalid", bgn_label(b));
    else if (b->obj.device != d) why = bgn_format_text("Buffer with '%s' label belongs to another device", bgn_label(b));
    else if (b->obj.destroyed) why = bgn_format_text("Buffer with '%s' label has been destroyed", bgn_label(b));
    else if (!(b->usage & WGPUBufferUsage_CopyDst)) why = bgn_format_text("Usage flags 0x%llx of Buffer with '%s' label do not contain required usage flags COPY_DST", (unsigned long long)b->usage, bgn_label(b));
    else if (b->map_state != MAP_NONE) why = bgn_format_text("Buffer with '%s' label is still mapped", bgn_label(b));
    else if (size % 4) why = bgn_format_text("Copy size %zu does not respect COPY_BUFFER_ALIGNMENT (4)", size);
    else if (offset % 4) why = bgn_format_text("Buffer offset %llu is not aligned to COPY_BUFFER_ALIGNMENT (4)", offset);
    else if (offset > b->size || size > b->size - offset) why = bgn_format_text("Copy of %llu..%llu would end up overrunning the bounds of the destination buffer of size %llu", offset, offset + size, b->size);
    else if (size) @autoreleasepool {
        if (d->pending_bytes > PENDING_LIMIT) bgn_flush_pending(d);
        id<MTLBuffer> src;
        uint64_t at;
        uint8_t *p = staging(d, size, &src, &at);
        if (p) {
            memcpy(p, data, size);
            BgnRec *r = bgn_pending(d);
            [bgn_rec_blit(r) copyFromBuffer:src sourceOffset:at toBuffer:b->mtl destinationOffset:offset size:size];
            bgn_rec_use(r, b);
            atomic_store_explicit(&b->pending_write, true, memory_order_relaxed);
        } else oom = true;
    }
    pthread_mutex_unlock(&d->qlock);
    if (why) { bgn_error(d, fn, NULL, "%s", why); free(why); }
    if (oom) bgn_error_typed(d, WGPUErrorType_OutOfMemory, fn, NULL, "Not enough memory left to upload %zu bytes", size);
}

void wgpuQueueWriteTexture(WGPUQueue q, WGPUTexelCopyTextureInfo const *dst, void const *data, size_t dataSize, WGPUTexelCopyBufferLayout const *layout, WGPUExtent3D const *e) {
    NEED(q, "queue");
    NEED(dst, "destination"); NEED(layout, "data layout"); NEED(e, "write size");
    const char *fn = "wgpuQueueWriteTexture";
    WGPUDevice d = q->obj.device;
    WGPUTexture t = dst->texture;
    BgnCopyInfo ci = {0};
    char *why = NULL;
    bool oom = false;
    pthread_mutex_lock(&d->qlock);
    if (atomic_load(&d->lost)) why = bgn_format_text("Parent device is lost");
    else why = bgn_check_linear_copy(d, dst, layout, dataSize, e, true, true, &ci);
    if (!why && e->width && e->height && e->depthOrArrayLayers) @autoreleasepool {
        if (d->pending_bytes > PENDING_LIMIT) bgn_flush_pending(d);
        bool d3 = t->dim == WGPUTextureDimension_3D;
        uint32_t row = ci.blocks_w * bgn_format_copy_bytes(t->format, ci.aspects), images = e->depthOrArrayLayers;
        uint64_t image = (uint64_t)row * ci.blocks_h;
        id<MTLBuffer> src;
        uint64_t at;
        uint8_t *p = staging(d, image * images, &src, &at);
        if (p) {
            const uint8_t *from = (const uint8_t *)data + layout->offset;
            for (uint32_t z = 0; z < images; z++, from += (uint64_t)ci.bytes_per_row * ci.rows) {
                if (ci.bytes_per_row == row) memcpy(p + z * image, from, image);
                else for (uint32_t y = 0; y < ci.blocks_h; y++) memcpy(p + z * image + (uint64_t)y * row, from + (uint64_t)y * ci.bytes_per_row, row);
            }
            uint32_t layer = d3 ? 0 : dst->origin.z, layers = d3 ? 1 : images;
            bool whole = !dst->origin.x && !dst->origin.y && ci.physical.width == bgn_mip(t->size.width, dst->mipLevel) && ci.physical.height == bgn_mip(t->size.height, dst->mipLevel) &&
                         (!d3 || (!dst->origin.z && images == bgn_mip(t->size.depthOrArrayLayers, dst->mipLevel)));
            BgnInit in = {t, dst->mipLevel, 1, layer, layers, whole ? INIT_WRITTEN : INIT_NEEDED, (uint8_t)ci.aspects};
            bgn_apply_init(d, &in);
            BgnRec *r = bgn_pending(d);
            id<MTLBlitCommandEncoder> blit = bgn_rec_blit(r);
            MTLBlitOption opt = bgn_blit_option(t, ci.aspects);
            for (uint32_t z = 0; z < (d3 ? 1 : images); z++)
                [blit copyFromBuffer:src sourceOffset:at + z * image sourceBytesPerRow:row sourceBytesPerImage:d3 ? image : 0
                          sourceSize:MTLSizeMake(ci.physical.width, ci.physical.height, d3 ? images : 1)
                           toTexture:t->mtl destinationSlice:d3 ? 0 : dst->origin.z + z destinationLevel:dst->mipLevel
                   destinationOrigin:MTLOriginMake(dst->origin.x, dst->origin.y, d3 ? dst->origin.z : 0) options:opt];
            bgn_rec_use(r, t);
        } else oom = true;
    }
    pthread_mutex_unlock(&d->qlock);
    if (why) { bgn_error(d, fn, NULL, "%s", why); free(why); }
    if (oom) bgn_error_typed(d, WGPUErrorType_OutOfMemory, fn, NULL, "Not enough memory left to upload the texture data");
}

/* ---- Submit ---------------------------------------------------------------------------------------------- */
static char *submit_problem(WGPUDevice d, size_t n, WGPUCommandBuffer const *list) {
    for (size_t i = 0; i < n; i++) {
        WGPUCommandBuffer c = list[i];
        if (c->obj.device != d) return bgn_format_text("CommandBuffer with '%s' label belongs to another device", bgn_label(c));
        if (c->obj.error || !c->rec) return bgn_format_text("CommandBuffer with '%s' label is invalid", bgn_label(c));
        for (size_t k = 0; k < i; k++)
            if (list[k] == c) return bgn_format_text("CommandBuffer with '%s' label appears twice in one submit", bgn_label(c));
        for (uint32_t k = 0; k < c->rec->nused; k++) {
            BgnObj *o = c->rec->used[k];
            if (atomic_load_explicit(&o->destroyed, memory_order_relaxed)) return bgn_format_text("%s with '%s' label has been destroyed", bgn_kind_name(o->kind), bgn_label(o));
            if (o->kind == BGN_BUFFER && ((WGPUBuffer)o)->map_state != MAP_NONE) return bgn_format_text("Buffer with '%s' label is still mapped", bgn_label(o));
        }
    }
    return NULL;
}

WGPUSubmissionIndex wgpuQueueSubmitForIndex(WGPUQueue q, size_t n, WGPUCommandBuffer const *list) {
    NEED(q, "queue");
    for (size_t i = 0; i < n; i++) NEED(list[i], "command buffer");
    const char *fn = "wgpuQueueSubmit";
    WGPUDevice d = q->obj.device;
    uint64_t index;
    bgn_log(WGPULogLevel_Trace, "%s: %zu command buffers", fn, n);
    pthread_mutex_lock(&d->qlock);
    char *why = atomic_load(&d->lost) ? bgn_format_text("Parent device is lost") : submit_problem(d, n, list);
    if (why) {
        index = atomic_load(&d->submitted);
        BgnRec *drop = NULL;
        for (size_t i = 0; i < n; i++)
            if (list[i]->rec) { list[i]->rec->next = drop; drop = list[i]->rec; list[i]->rec = NULL; }
        pthread_mutex_unlock(&d->qlock);
        while (drop) { BgnRec *r = drop; drop = r->next; bgn_rec_drop(d, r); }
        bgn_error(d, fn, NULL, "%s", why);
        free(why);
        bgn_deliver(d);
        return index;
    }
    BgnRec *first = NULL, **tail = &first;
    for (size_t i = 0; i < n; i++) {
        BgnRec *r = list[i]->rec;
        list[i]->rec = NULL;
        for (uint32_t k = 0; k < r->ninits; k++) bgn_apply_init(d, &r->inits[k]);
        for (uint32_t k = 0; k < r->nused; k++)
            if (r->used[k]->kind == BGN_TEXTURE && ((WGPUTexture)r->used[k])->surface) atomic_store(&((WGPUTexture)r->used[k])->rendered, true);
        BgnRec *p = take_pending(d); /* earlier writes, and clears this command buffer needs */
        if (p) { *tail = p; tail = &p->next; }
        *tail = r;
        tail = &r->next;
    }
    if (!n) {
        BgnRec *p = take_pending(d);
        if (p) { *tail = p; tail = &p->next; }
    }
    *tail = NULL;
    index = first ? commit(d, first) : atomic_load(&d->submitted);
    pthread_mutex_unlock(&d->qlock);
    bgn_deliver(d);
    return index;
}
void wgpuQueueSubmit(WGPUQueue q, size_t n, WGPUCommandBuffer const *list) { wgpuQueueSubmitForIndex(q, n, list); }

/* ---- Callbacks ---------------------------------------------------------------------------------------------- */
WGPUFuture wgpuQueueOnSubmittedWorkDone(WGPUQueue q, WGPUQueueWorkDoneCallbackInfo cb) {
    NEED(q, "queue");
    if (!cb.callback) bgn_panic("wgpuQueueOnSubmittedWorkDone: invalid callback");
    WGPUDevice d = q->obj.device;
    pthread_mutex_lock(&d->qlock);
    bgn_flush_pending(d);
    BGN_GROW(d->dones, d->ndones, d->cdones);
    d->dones[d->ndones++] = (BgnDone){cb, atomic_load(&d->submitted)};
    pthread_mutex_unlock(&d->qlock);
    return (WGPUFuture){0};
}

void bgn_deliver(WGPUDevice d) {
    atomic_fetch_add(&d->inner, 1); /* a callback may release the last reference */
    for (;;) { /* callbacks may start new maps; one at a time keeps the lists consistent */
        BgnMap m = {0};
        BgnDone w = {0};
        pthread_mutex_lock(&d->qlock);
        uint64_t done = atomic_load(&d->completed);
        char *gpu = atomic_exchange(&d->gpu_error, NULL);
        if (gpu) {
            pthread_mutex_unlock(&d->qlock);
            bgn_device_lose(d, WGPUDeviceLostReason_Unknown, gpu);
            if (!d->lost_cb.callback) bgn_error_typed(d, WGPUErrorType_Internal, "wgpuQueueSubmit", NULL, "%s", gpu);
            free(gpu);
            continue;
        }
        for (uint32_t i = 0; i < d->nmaps && !m.buffer; i++)
            if (d->maps[i].status || d->maps[i].submit <= done) {
                m = d->maps[i];
                memmove(&d->maps[i], &d->maps[i + 1], (--d->nmaps - i) * sizeof *d->maps);
            }
        if (m.buffer && !m.status && atomic_load(&d->gpu_failed)) {
            m.buffer->map_state = MAP_NONE;
            m.status = WGPUMapAsyncStatus_Aborted;
            m.message = "The device was lost before the mapping finished";
        } else if (m.buffer && !m.status) {
            WGPUBuffer b = m.buffer;
            b->map_state = MAP_ACTIVE;
            b->map_ptr = b->mtl.contents;
            m.status = WGPUMapAsyncStatus_Success;
        }
        for (uint32_t i = 0; i < d->ndones && !m.buffer && !w.cb.callback; i++)
            if (d->dones[i].submit <= done) {
                w = d->dones[i];
                memmove(&d->dones[i], &d->dones[i + 1], (--d->ndones - i) * sizeof *d->dones);
            }
        pthread_mutex_unlock(&d->qlock);
        if (m.buffer) {
            if (m.cb.callback) m.cb.callback(m.status, bgn_sv(m.message ? m.message : ""), m.cb.userdata1, m.cb.userdata2);
            bgn_unref(m.buffer);
        } else if (w.cb.callback) {
            w.cb.callback(WGPUQueueWorkDoneStatus_Success, bgn_sv(""), w.cb.userdata1, w.cb.userdata2);
        } else break;
    }
    bgn_device_unref_inner(d);
}

WGPUBool wgpuDevicePoll(WGPUDevice d, WGPUBool wait, WGPUSubmissionIndex const *index) {
    NEED(d, "device");
    atomic_fetch_add(&d->inner, 1);
    if (wait) {
        uint64_t last = atomic_load(&d->submitted);
        if (index && *index > last) {
            bgn_error(d, "wgpuDevicePoll", NULL, "Tried to wait using a submission index (%llu) that has not been returned by a successful submission (last successful submission: %llu)", (unsigned long long)*index, last);
            bgn_device_unref_inner(d);
            return false;
        }
        bgn_wait_for(d, index ? *index : last);
    }
    bgn_deliver(d);
    bool idle = atomic_load(&d->completed) >= atomic_load(&d->submitted);
    bgn_device_unref_inner(d);
    return idle;
}

void bgn_queue_free(WGPUDevice d) {
    if (d->pending) bgn_rec_drop(d, take_pending(d));
    for (BgnChunk *c = d->chunks, *n; c; c = n) { n = c->next; c->buf = nil; free(c); }
    for (BgnRec *r = d->free_recs, *n; r; r = n) {
        n = r->next;
        free(r->used);
        free(r->inits);
        free(r->discards);
        free(r->waits);
        r->before = nil;
        r->groups = nil;
        r->args = nil;
        free(r);
    }
    free(d->maps);
    free(d->dones);
    free(atomic_load(&d->gpu_error));
}

/* ---- Zeroing textures ------------------------------------------------------------------------------------------ */
static void clear_with_pass(BgnRec *r, WGPUTexture t, uint32_t aspects, uint32_t mip, uint32_t slice) {
    bool d3 = t->dim == WGPUTextureDimension_3D;
    MTLRenderPassDescriptor *p = [MTLRenderPassDescriptor new];
    if (t->fmt->aspects & ASPECT_COLOR) {
        MTLRenderPassColorAttachmentDescriptor *c = p.colorAttachments[0];
        c.texture = t->mtl;
        c.level = mip;
        if (d3) c.depthPlane = slice; else c.slice = slice;
        c.loadAction = MTLLoadActionClear;
        c.storeAction = MTLStoreActionStore;
        c.clearColor = MTLClearColorMake(0, 0, 0, 0);
    }
    if (t->fmt->aspects & ASPECT_DEPTH) {
        p.depthAttachment.texture = t->mtl;
        p.depthAttachment.level = mip;
        p.depthAttachment.slice = slice;
        p.depthAttachment.loadAction = aspects & ASPECT_DEPTH ? MTLLoadActionClear : MTLLoadActionLoad;
        p.depthAttachment.storeAction = MTLStoreActionStore;
        p.depthAttachment.clearDepth = 0;
    }
    if (t->fmt->aspects & ASPECT_STENCIL) {
        p.stencilAttachment.texture = t->mtl;
        p.stencilAttachment.level = mip;
        p.stencilAttachment.slice = slice;
        p.stencilAttachment.loadAction = aspects & ASPECT_STENCIL ? MTLLoadActionClear : MTLLoadActionLoad;
        p.stencilAttachment.storeAction = MTLStoreActionStore;
        p.stencilAttachment.clearStencil = 0;
    }
    id<MTLRenderCommandEncoder> e = [r->cb renderCommandEncoderWithDescriptor:p];
    [e endEncoding];
}

static id<MTLBuffer> zeros(WGPUDevice d) {
    os_unfair_lock_lock(&d->cache_lock);
    if (!d->zeros) d->zeros = [d->mtl newBufferWithLength:ZERO_SIZE options:MTLResourceStorageModePrivate];
    id<MTLBuffer> z = d->zeros;
    os_unfair_lock_unlock(&d->cache_lock);
    if (!z) bgn_panic("out of memory for the zero buffer");
    return z;
}

void bgn_clear_texture(WGPUDevice d, BgnRec *r, WGPUTexture t, uint32_t aspects, uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers) {
    if (t->obj.destroyed) return;
    @autoreleasepool {
        bool d3 = t->dim == WGPUTextureDimension_3D, pass = t->mtl.usage & MTLTextureUsageRenderTarget;
        if (pass) bgn_rec_close(r);
        for (uint32_t m = mip; m < mip + mips; m++) {
            uint32_t w = bgn_mip(t->size.width, m), h = bgn_mip(t->size.height, m), planes = d3 ? bgn_mip(t->size.depthOrArrayLayers, m) : layers;
            if (pass) {
                for (uint32_t z = 0; z < planes; z++) clear_with_pass(r, t, aspects, m, d3 ? z : layer + z);
                continue;
            }
            /* Only color formats get here: depth and stencil textures are always render targets. */
            uint32_t bw = (w + t->fmt->bw - 1) / t->fmt->bw, bh = (h + t->fmt->bh - 1) / t->fmt->bh, row = bw * t->fmt->bytes;
            uint32_t rows = (uint32_t)MIN2(ZERO_SIZE / row, bh);
            id<MTLBlitCommandEncoder> blit = bgn_rec_blit(r);
            for (uint32_t z = 0; z < planes; z++)
                for (uint32_t y = 0; y < bh; y += rows) {
                    uint32_t n = MIN2(rows, bh - y), top = y * t->fmt->bh;
                    [blit copyFromBuffer:zeros(d) sourceOffset:0 sourceBytesPerRow:row sourceBytesPerImage:0 sourceSize:MTLSizeMake(w, MIN2(n * t->fmt->bh, h - top), 1)
                               toTexture:t->mtl destinationSlice:d3 ? 0 : layer + z destinationLevel:m destinationOrigin:MTLOriginMake(0, top, d3 ? z : 0)];
                }
        }
    }
}

void bgn_apply_init(WGPUDevice d, const BgnInit *i) {
    WGPUTexture t = i->tex;
    if (!t->init || (i->op != INIT_DISCARDED && !atomic_load(&t->uninit))) return;
    uint32_t total = bgn_layers(t), all = t->fmt->aspects;
    for (uint32_t m = i->mip; m < i->mip + i->mips; m++)
        for (uint32_t l = i->layer; l < i->layer + i->layers; l++) {
            uint8_t *s = &t->init[m * total + l], old = *s;
            if (i->op == INIT_DISCARDED) *s = old & ~i->aspects;
            else {
                uint32_t missing = i->aspects & ~old;
                if (missing && i->op == INIT_NEEDED) bgn_clear_texture(d, bgn_pending(d), t, missing, m, 1, l, 1);
                *s = old | i->aspects;
            }
            if (old == all && *s != all) atomic_fetch_add(&t->uninit, 1);
            if (old != all && *s == all) atomic_fetch_sub(&t->uninit, 1);
        }
}

void bgn_clear_plane(BgnRec *r, WGPUTexture t, uint32_t mip, uint32_t plane) {
    if (t->obj.destroyed) return;
    @autoreleasepool {
        bgn_rec_close(r);
        clear_with_pass(r, t, ASPECT_COLOR, mip, plane);
    }
}

void bgn_flush_discards(BgnRec *r) {
    for (uint32_t i = 0; i < r->ndiscards;) {
        BgnInit x = r->discards[i];
        if (!(x.tex->usage & ~(WGPUTextureUsage)(WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TransientAttachment))) { i++; continue; }
        r->discards[i] = r->discards[--r->ndiscards];
        bgn_clear_texture(x.tex->obj.device, r, x.tex, x.aspects, x.mip, x.mips, x.layer, x.layers);
    }
}
