/* Setting Metal argument slots only when they change. `stage` is always a constant, so each call
 * compiles down to the one message it needs. */
#ifndef BGN_SLOTS_H
#define BGN_SLOTS_H
#include "bgn_internal.h"
#define BGN_INLINE static inline __attribute__((always_inline))

BGN_INLINE void bgn_put_buffer(id enc, int stage, BgnSlots *s, uint32_t slot, __unsafe_unretained id<MTLBuffer> b, uint64_t offset) {
    const void *p = (__bridge const void *)b;
    if (s->buf[slot] == p) {
        if (s->off[slot] == offset) return;
        s->off[slot] = offset;
        if (stage == BGN_STAGE_VERTEX) [(id<MTLRenderCommandEncoder>)enc setVertexBufferOffset:offset atIndex:slot];
        else if (stage == BGN_STAGE_FRAGMENT) [(id<MTLRenderCommandEncoder>)enc setFragmentBufferOffset:offset atIndex:slot];
        else [(id<MTLComputeCommandEncoder>)enc setBufferOffset:offset atIndex:slot];
        return;
    }
    s->buf[slot] = p;
    s->off[slot] = offset;
    if (slot == s->sizes_slot) s->nsizes = 0;
    if (stage == BGN_STAGE_VERTEX) [(id<MTLRenderCommandEncoder>)enc setVertexBuffer:b offset:offset atIndex:slot];
    else if (stage == BGN_STAGE_FRAGMENT) [(id<MTLRenderCommandEncoder>)enc setFragmentBuffer:b offset:offset atIndex:slot];
    else [(id<MTLComputeCommandEncoder>)enc setBuffer:b offset:offset atIndex:slot];
}

BGN_INLINE void bgn_put_bytes(id enc, int stage, BgnSlots *s, uint32_t slot, const void *data, size_t n) {
    s->buf[slot] = NULL;
    if (slot == s->sizes_slot) s->nsizes = 0;
    if (stage == BGN_STAGE_VERTEX) [(id<MTLRenderCommandEncoder>)enc setVertexBytes:data length:n atIndex:slot];
    else if (stage == BGN_STAGE_FRAGMENT) [(id<MTLRenderCommandEncoder>)enc setFragmentBytes:data length:n atIndex:slot];
    else [(id<MTLComputeCommandEncoder>)enc setBytes:data length:n atIndex:slot];
}

/* Bind group `i`. With `dyn_only`, everything but the dynamic offsets is known to be in place. */
BGN_INLINE void bgn_put_group(id enc, int stage, BgnSlots *s, WGPUPipelineLayout l, uint32_t i, WGPUBindGroup g, const uint32_t *dyn, bool dyn_only) {
    WGPUBindGroupLayout gl = g->layout;
    uint32_t base = l->buf[i][stage];
    for (uint32_t k = 0; k < gl->nbuf[stage]; k++) {
        const BgnBufBind *b = &g->bufs[stage][k];
        if (b->dyn != BGN_NONE) bgn_put_buffer(enc, stage, s, base + k, b->mtl, b->offset + dyn[b->dyn]);
        else if (!dyn_only) bgn_put_buffer(enc, stage, s, base + k, b->mtl, b->offset);
    }
    if (dyn_only) return;
    uint32_t n = gl->ntex[stage], lo = n, hi = 0;
    base = l->tex[i][stage];
    for (uint32_t k = 0; k < n; k++) {
        const void *t = (__bridge const void *)g->texs[stage][k];
        if (s->tex[base + k] == t) continue;
        s->tex[base + k] = t;
        lo = MIN2(lo, k);
        hi = k + 1;
    }
    if (lo < hi) {
        const __unsafe_unretained id<MTLTexture> *t = &g->texs[stage][lo];
        NSRange r = NSMakeRange(base + lo, hi - lo);
        if (stage == BGN_STAGE_VERTEX) [(id<MTLRenderCommandEncoder>)enc setVertexTextures:t withRange:r];
        else if (stage == BGN_STAGE_FRAGMENT) [(id<MTLRenderCommandEncoder>)enc setFragmentTextures:t withRange:r];
        else [(id<MTLComputeCommandEncoder>)enc setTextures:t withRange:r];
    }
    n = gl->nsmp[stage];
    lo = n;
    hi = 0;
    base = l->smp[i][stage];
    for (uint32_t k = 0; k < n; k++) {
        const void *t = (__bridge const void *)g->smps[stage][k];
        if (s->smp[base + k] == t) continue;
        s->smp[base + k] = t;
        lo = MIN2(lo, k);
        hi = k + 1;
    }
    if (lo < hi) {
        const __unsafe_unretained id<MTLSamplerState> *t = &g->smps[stage][lo];
        NSRange r = NSMakeRange(base + lo, hi - lo);
        if (stage == BGN_STAGE_VERTEX) [(id<MTLRenderCommandEncoder>)enc setVertexSamplerStates:t withRange:r];
        else if (stage == BGN_STAGE_FRAGMENT) [(id<MTLRenderCommandEncoder>)enc setFragmentSamplerStates:t withRange:r];
        else [(id<MTLComputeCommandEncoder>)enc setSamplerStates:t withRange:r];
    }
}

/* Byte sizes of the bound buffers, for arrayLength(), bounds checks and vertex fetches. */
BGN_INLINE void bgn_put_sizes(id enc, int stage, BgnSlots *s, const BgnStageInfo *info, const BgnBindings *b, const BgnVertexBinding *vb, const BgnVertexLayout *vl) {
    uint32_t v[BGN_BUFFER_SLOTS], n = info->nsizes;
    if (!n) return;
    for (uint32_t k = 0; k < n; k++) {
        BgnSizeRef x = info->sizes[k];
        uint64_t size = 0;
        if (stage == BGN_STAGE_VERTEX && x.group == BGN_VERTEX_BUFFER) {
            /* The shader divides by the stride. The last vertex needs no more than its attributes. */
            size = vb[x.entry].size;
            if (vl[x.entry].stride) size += vl[x.entry].stride - vl[x.entry].last_end;
        } else if (x.group != BGN_NO_GROUP) size = b->bg[x.group]->sizes[x.entry];
        v[k] = (uint32_t)MIN2(size, 0xffffffffull);
    }
    if (s->nsizes >= n && s->sizes_slot == info->sizes_slot && !memcmp(s->sizes, v, n * 4)) return;
    bgn_put_bytes(enc, stage, s, info->sizes_slot, v, n * 4);
    memcpy(s->sizes, v, n * 4);
    s->nsizes = n;
    s->sizes_slot = info->sizes_slot;
}
#endif
