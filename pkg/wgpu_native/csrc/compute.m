/* Compute passes. */
#include "bgn_slots.h"

bool bgn_check_timestamps(BgnRec *r, const char *fn, WGPUDevice d, const WGPUPassTimestampWrites *t) {
    WGPUQuerySet q = t->querySet;
    if (!q) bgn_panic("%s: invalid query set in timestamp writes", fn);
    if (!bgn_feature(d, WGPUFeatureName_TimestampQuery)) { bgn_rec_error(r, fn, NULL, "Features TIMESTAMP_QUERY are required but not enabled on the device"); return false; }
    if (!bgn_check(r, fn, q)) return false;
    uint32_t a = t->beginningOfPassWriteIndex, b = t->endOfPassWriteIndex;
    if (q->type != WGPUQueryType_Timestamp) { bgn_rec_error(r, fn, NULL, "QuerySet with '%s' label is not a timestamp query set", bgn_label(q)); return false; }
    if (a == b) { bgn_rec_error(r, fn, NULL, a == BGN_NONE ? "At least one of the beginning and end timestamps must be written" : "The beginning and end of a pass cannot write the same timestamp query"); return false; }
    if ((a != BGN_NONE && a >= q->count) || (b != BGN_NONE && b >= q->count)) { bgn_rec_error(r, fn, NULL, "Timestamp query index is out of range for a query set of size %u", q->count); return false; }
    bgn_rec_use(r, q);
    if (a != BGN_NONE) atomic_store(&q->written[a], 1);
    if (b != BGN_NONE) atomic_store(&q->written[b], 1);
    return true;
}

WGPUComputePassEncoder wgpuCommandEncoderBeginComputePass(WGPUCommandEncoder e, WGPUComputePassDescriptor const *desc) {
    NEED(e, "command encoder");
    const char *fn = "wgpuCommandEncoderBeginComputePass";
    WGPUDevice d = e->obj.device;
    WGPUComputePassEncoder p = bgn_new(sizeof *p, BGN_COMPUTE_PASS, d, desc ? desc->label : (WGPUStringView){0});
    BgnRec *r = bgn_encoder_rec(e, fn);
    p->obj.error = true;
    if (!r) { p->end_error = e->finished || e->open; return p; }
    const WGPUPassTimestampWrites *ts = desc ? desc->timestampWrites : NULL;
    if (ts && !bgn_check_timestamps(r, fn, d, ts)) return p;
    if (r->ndiscards) bgn_flush_discards(r);
    @autoreleasepool {
        if (ts) {
            bgn_rec_close(r);
            MTLComputePassDescriptor *m = [MTLComputePassDescriptor computePassDescriptor];
            MTLComputePassSampleBufferAttachmentDescriptor *a = m.sampleBufferAttachments[0];
            a.sampleBuffer = ts->querySet->samples;
            a.startOfEncoderSampleIndex = ts->beginningOfPassWriteIndex == BGN_NONE ? MTLCounterDontSample : ts->beginningOfPassWriteIndex;
            a.endOfEncoderSampleIndex = ts->endOfPassWriteIndex == BGN_NONE ? MTLCounterDontSample : ts->endOfPassWriteIndex;
            r->compute = [r->cb computeCommandEncoderWithDescriptor:m];
            p->timed = true;
        } else if (!r->compute) { /* dispatches run in order, so consecutive passes share one encoder */
            bgn_rec_close(r);
            r->compute = [r->cb computeCommandEncoder];
        }
        if (p->obj.label) [r->compute pushDebugGroup:[NSString stringWithUTF8String:p->obj.label]];
    }
    p->enc = r->compute;
    p->obj.error = false;
    p->rec = r;
    p->parent = e;
    bgn_ref(e);
    e->open = &p->obj;
    p->s.sizes_slot = 0xff;
    return p;
}

/* NULL when the call must be ignored. */
static inline BgnRec *begin(WGPUComputePassEncoder p, const char *fn) {
    if (unlikely(!p)) bgn_panic("%s: invalid compute pass encoder (NULL)", fn);
    BgnRec *r = p->rec;
    if (unlikely(!r)) {
        if (!p->obj.error) bgn_error(p->obj.device, fn, bgn_label(p), "The compute pass has already ended");
        return NULL;
    }
    return likely(!r->err) ? r : NULL;
}

static void close_pass(WGPUComputePassEncoder p) {
    BgnRec *r = p->rec;
    @autoreleasepool {
        while (p->debug_depth) { [p->enc popDebugGroup]; p->debug_depth--; }
        if (p->obj.label) [p->enc popDebugGroup];
        if (p->timed) bgn_rec_close(r);
    }
    p->enc = nil;
    p->rec = NULL;
    p->parent->open = NULL;
}

void wgpuComputePassEncoderEnd(WGPUComputePassEncoder p) {
    NEED(p, "compute pass encoder");
    const char *fn = "wgpuComputePassEncoderEnd";
    bool again = p->end_error;
    p->end_error = true;
    if (!p->rec) {
        if (again) bgn_error(p->obj.device, fn, bgn_label(p), "The compute pass has already ended, or its encoder could not begin it");
        return;
    }
    if (p->parent->finished) bgn_error(p->obj.device, fn, bgn_label(p), "The command encoder was finished before the compute pass ended");
    if (p->debug_depth) bgn_rec_error(p->rec, fn, NULL, "A debug group was not popped before the pass ended");
    close_pass(p);
}

void bgn_compute_pass_free(WGPUComputePassEncoder p) {
    if (p->rec) {
        bgn_rec_error(p->rec, "wgpuComputePassEncoderRelease", NULL, "The compute pass was released without being ended");
        close_pass(p);
    }
    bgn_unref(p->parent);
    bgn_scope_free(&p->scope);
    free(p);
}

void wgpuComputePassEncoderSetPipeline(WGPUComputePassEncoder p, WGPUComputePipeline pipe) {
    const char *fn = "wgpuComputePassEncoderSetPipeline";
    BgnRec *r = begin(p, fn);
    NEED(pipe, "compute pipeline");
    if (!r || p->pipe == pipe || !bgn_check(r, fn, pipe)) return;
    bgn_rec_use(r, pipe);
    [p->enc setComputePipelineState:pipe->pso];
    for (uint32_t i = 0; i < pipe->cs.ntg; i++) [p->enc setThreadgroupMemoryLength:pipe->cs.tg_sizes[i] atIndex:i];
    p->pipe = pipe;
    bgn_layout_changed(&p->b, pipe->layout);
    p->b.dirty |= DIRTY_PIPE | (pipe->layout->immediates ? DIRTY_IMM : 0);
}

void wgpuComputePassEncoderSetBindGroup(WGPUComputePassEncoder p, uint32_t index, WGPUBindGroup g, size_t n, uint32_t const *offsets) {
    const char *fn = "wgpuComputePassEncoderSetBindGroup";
    BgnRec *r = begin(p, fn);
    if (r) bgn_set_group(&p->b, r, fn, index, g, n, offsets);
}

void wgpuComputePassEncoderSetImmediates(WGPUComputePassEncoder p, uint32_t offset, void const *data, size_t size) {
    const char *fn = "wgpuComputePassEncoderSetImmediates";
    BgnRec *r = begin(p, fn);
    if (r) bgn_set_immediates(&p->b, r, fn, p->pipe ? p->pipe->layout : NULL, offset, data, size);
}

/* Conflicts only matter between the resources of one dispatch. */
static bool check_scope(WGPUComputePassEncoder p, BgnRec *r, const char *fn, WGPUBuffer indirect) {
    WGPUPipelineLayout l = p->pipe->layout;
    bool writes = false;
    for (uint32_t i = 0; i < l->ngroups; i++) writes |= l->groups[i] && p->b.bg[i] && p->b.bg[i]->writes;
    if (!writes) return true;
    bgn_scope_begin(&p->scope);
    bool ok = true;
    for (uint32_t i = 0; i < l->ngroups && ok; i++)
        if (l->groups[i] && p->b.bg[i]) ok = bgn_scope_group(&p->scope, r, fn, p->b.bg[i]);
    if (ok && indirect) ok = bgn_scope_buffer(&p->scope, r, fn, indirect, USE_FIXED);
    bgn_scope_end(&p->scope);
    return ok;
}

static void use_arrays(id<MTLComputeCommandEncoder> enc, WGPUBindGroup g) {
    for (uint32_t i = 0; i < g->ntex_uses; i++) {
        uint8_t u = g->tex_uses[i].use;
        [enc useResource:g->tex_uses[i].view->mtl usage:u == USE_SAMPLED || u == USE_STORAGE_READ ? MTLResourceUsageRead : MTLResourceUsageRead | MTLResourceUsageWrite];
    }
}

static bool prepare(WGPUComputePassEncoder p, BgnRec *r, const char *fn, WGPUBuffer indirect) {
    if (unlikely(!p->pipe)) { bgn_rec_error(r, fn, NULL, "Compute pipeline must be set"); return false; }
    BgnBindings *b = &p->b;
    if (likely(!b->dirty && !indirect)) return true;
    WGPUPipelineLayout l = p->pipe->layout;
    if (!bgn_check_groups(b, r, fn, l, p->pipe->late, p->pipe->nlate) || !check_scope(p, r, fn, indirect)) return false;
    for (uint32_t i = 0; i < l->ngroups; i++) {
        WGPUBindGroup g = b->bg[i];
        if (!(b->dirty >> i & 1) || !l->groups[i] || !g) continue;
        bool same = b->applied[i] == g;
        bgn_put_group(p->enc, BGN_STAGE_COMPUTE, &p->s, l, i, g, b->dyn[i], same);
        if (!same && g->has_arrays) use_arrays(p->enc, g);
        b->applied[i] = g;
    }
    bgn_put_sizes(p->enc, BGN_STAGE_COMPUTE, &p->s, &p->pipe->cs, b, NULL, NULL);
    if (b->dirty & DIRTY_IMM && l->immediates && p->pipe->cs.uses_immediates) bgn_put_bytes(p->enc, BGN_STAGE_COMPUTE, &p->s, 0, b->imm, l->immediates);
    b->dirty = 0;
    return true;
}

void wgpuComputePassEncoderDispatchWorkgroups(WGPUComputePassEncoder p, uint32_t x, uint32_t y, uint32_t z) {
    const char *fn = "wgpuComputePassEncoderDispatchWorkgroups";
    BgnRec *r = begin(p, fn);
    if (!r || !prepare(p, r, fn, NULL)) return;
    uint32_t max = p->obj.device->limits.maxComputeWorkgroupsPerDimension;
    if (unlikely(x > max || y > max || z > max)) { bgn_rec_error(r, fn, NULL, "Each current dispatch group size dimension ([%u, %u, %u]) must be less or equal to %u", x, y, z, max); return; }
    if (x && y && z) [p->enc dispatchThreadgroups:MTLSizeMake(x, y, z) threadsPerThreadgroup:p->pipe->wg];
}

void wgpuComputePassEncoderDispatchWorkgroupsIndirect(WGPUComputePassEncoder p, WGPUBuffer b, uint64_t offset) {
    const char *fn = "wgpuComputePassEncoderDispatchWorkgroupsIndirect";
    BgnRec *r = begin(p, fn);
    if (!r || !bgn_use_buffer(r, fn, b, WGPUBufferUsage_Indirect, "INDIRECT") || !prepare(p, r, fn, b)) return;
    if (offset % 4) { bgn_rec_error(r, fn, NULL, "Indirect buffer offset %llu is not a multiple of 4", offset); return; }
    if (offset > b->size || b->size - offset < 12) { bgn_rec_error(r, fn, NULL, "Indirect buffer uses bytes %llu..%llu which overruns indirect buffer of size %llu", offset, offset + 12, b->size); return; }
    id<MTLBuffer> args = b->mtl;
    if (p->obj.device->instance->check_indirect) {
        offset = bgn_args_dispatch(r, p->enc, b, offset);
        args = r->args;
        [p->enc setComputePipelineState:p->pipe->pso];
        p->s.buf[29] = p->s.buf[30] = NULL;
        if (p->pipe->layout->sizes_slot[BGN_STAGE_COMPUTE] >= 29) { /* the shader's own buffers were there */
            memset(p->b.applied, 0, sizeof p->b.applied);
            p->b.dirty |= DIRTY_GROUPS;
            p->s.nsizes = 0;
            if (!prepare(p, r, fn, b)) return;
        }
    }
    [p->enc dispatchThreadgroupsWithIndirectBuffer:args indirectBufferOffset:offset threadsPerThreadgroup:p->pipe->wg];
}

static NSString *text(WGPUStringView s) {
    NSString *t = [[NSString alloc] initWithBytes:s.data ? s.data : "" length:bgn_sv_len(s) encoding:NSUTF8StringEncoding];
    return t ? t : @"";
}
void wgpuComputePassEncoderInsertDebugMarker(WGPUComputePassEncoder p, WGPUStringView label) {
    if (begin(p, "wgpuComputePassEncoderInsertDebugMarker")) @autoreleasepool { [p->enc insertDebugSignpost:text(label)]; }
}
void wgpuComputePassEncoderPushDebugGroup(WGPUComputePassEncoder p, WGPUStringView label) {
    if (!begin(p, "wgpuComputePassEncoderPushDebugGroup")) return;
    p->debug_depth++;
    @autoreleasepool { [p->enc pushDebugGroup:text(label)]; }
}
void wgpuComputePassEncoderPopDebugGroup(WGPUComputePassEncoder p) {
    const char *fn = "wgpuComputePassEncoderPopDebugGroup";
    BgnRec *r = begin(p, fn);
    if (!r) return;
    if (!p->debug_depth) { bgn_rec_error(r, fn, NULL, "Cannot pop debug group, because number of pushed debug groups is zero"); return; }
    p->debug_depth--;
    [p->enc popDebugGroup];
}

/* Metal on Apple GPUs has neither timestamps inside passes nor pipeline statistics. */
void wgpuComputePassEncoderWriteTimestamp(WGPUComputePassEncoder p, WGPUQuerySet q, uint32_t i) {
    (void)q, (void)i;
    BgnRec *r = begin(p, "wgpuComputePassEncoderWriteTimestamp");
    if (r) bgn_rec_error(r, "wgpuComputePassEncoderWriteTimestamp", NULL, "Features TIMESTAMP_QUERY_INSIDE_PASSES are required but not enabled on the device");
}
void wgpuComputePassEncoderBeginPipelineStatisticsQuery(WGPUComputePassEncoder p, WGPUQuerySet q, uint32_t i) {
    (void)q, (void)i;
    BgnRec *r = begin(p, "wgpuComputePassEncoderBeginPipelineStatisticsQuery");
    if (r) bgn_rec_error(r, "wgpuComputePassEncoderBeginPipelineStatisticsQuery", NULL, "Features PIPELINE_STATISTICS_QUERY are required but not enabled on the device");
}
void wgpuComputePassEncoderEndPipelineStatisticsQuery(WGPUComputePassEncoder p) {
    BgnRec *r = begin(p, "wgpuComputePassEncoderEndPipelineStatisticsQuery");
    if (r) bgn_rec_error(r, "wgpuComputePassEncoderEndPipelineStatisticsQuery", NULL, "No pipeline statistics query is active");
}
