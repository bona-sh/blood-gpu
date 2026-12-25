/* Command encoders: copies, clears, queries, usage tracking shared by the passes. */
#include "bgn_internal.h"
#include <stdarg.h>
#include <stdio.h>

/* ---- Errors ------------------------------------------------------------------------------------------ */
void bgn_rec_error(BgnRec *r, const char *fn, const char *label, const char *fmt, ...) {
    if (r->err) return;
    char *body = NULL;
    va_list ap;
    va_start(ap, fmt);
    if (vasprintf(&body, fmt, ap) < 0) bgn_panic("out of memory");
    va_end(ap);
    bool named = label && *label;
    r->err = bgn_format_text("In %s%s%s%s\n      %s", fn, named ? ", label = '" : "", named ? label : "", named ? "'" : "", body);
    free(body);
}

BgnRec *bgn_encoder_rec(WGPUCommandEncoder e, const char *fn) {
    if (unlikely(!e)) bgn_panic("%s: invalid command encoder (NULL)", fn);
    BgnRec *r = e->finished ? NULL : e->rec;
    if (unlikely(!r)) {
        if (!e->obj.error) bgn_error(e->obj.device, fn, bgn_label(e), "Command encoder is already finished");
        return NULL;
    }
    if (unlikely(e->open != NULL)) {
        bgn_rec_error(r, fn, bgn_label(e), "Encoder is locked by a previously created render/compute pass. Before recording any new commands, the pass must be ended.");
        return NULL;
    }
    return r->err ? NULL : r;
}

bool bgn_check(BgnRec *r, const char *fn, const void *obj) {
    const BgnObj *o = obj;
    if (unlikely(!o)) bgn_panic("%s: an object it needs is NULL", fn);
    if (likely(!o->error && !atomic_load_explicit(&o->destroyed, memory_order_relaxed) && o->device == r->device)) return true;
    bgn_rec_error(r, fn, NULL, "%s with '%s' label %s", bgn_kind_name(o->kind), bgn_label(o), o->error ? "is invalid" : o->device != r->device ? "belongs to another device" : "has been destroyed");
    return false;
}

bool bgn_use_buffer(BgnRec *r, const char *fn, WGPUBuffer b, WGPUBufferUsage need, const char *need_name) {
    if (unlikely(!b)) bgn_panic("%s: invalid buffer (NULL)", fn);
    if (!bgn_check(r, fn, b)) return false;
    if (unlikely(!(b->usage & need))) {
        bgn_rec_error(r, fn, NULL, "Usage flags 0x%llx of Buffer with '%s' label do not contain required usage flags %s", (unsigned long long)b->usage, bgn_label(b), need_name);
        return false;
    }
    bgn_rec_use(r, b);
    return true;
}

/* ---- Usage scopes ---------------------------------------------------------------------------------------- */
/* The object word holds what the last pass to use the object saw. A pass that finds the word of another one, which may
 * have replaced its own, asks its list instead. When no other pass was open as this one began, only later ones may have. */
static _Atomic uint64_t scopes = 1 << 20; /* next id << 20 | how many are open */
void bgn_scope_begin(BgnScopeList *s) {
    uint64_t w = atomic_fetch_add_explicit(&scopes, 1 << 20 | 1, memory_order_acq_rel);
    s->id = w >> 20;
    s->floor = w & 0xfffff ? 1 : s->id;
    s->n = s->hashed = 0;
}
void bgn_scope_end(BgnScopeList *s) {
    if (s->id) atomic_fetch_sub_explicit(&scopes, 1, memory_order_release);
    s->id = 0;
}

/* The place of `o` in the table: the one with its last entry, or a free one. */
static uint32_t *scope_slot(BgnScopeList *s, const void *o) {
    uint32_t i = (uint32_t)(((uintptr_t)o >> 4) * 0x9e3779b97f4a7c15ull >> 32) & (s->nhash - 1);
    while (s->hash[i] && s->t[s->hash[i] - 1].obj != o) i = (i + 1) & (s->nhash - 1);
    return &s->hash[i];
}
static __attribute__((noinline)) uint32_t scope_seen(BgnScopeList *s, const void *o) {
    if (s->n <= 16) {
        for (uint32_t i = s->n; i-- > 0;) if (s->t[i].obj == o) return s->t[i].seen;
        return 0;
    }
    if (!s->hashed || s->n * 2 > s->nhash) {
        if (s->n * 2 > s->nhash) { s->nhash = 64; while (s->nhash < s->n * 4) s->nhash *= 2; }
        s->hash = bgn_realloc(s->hash, s->nhash * sizeof *s->hash);
        memset(s->hash, 0, s->nhash * sizeof *s->hash);
        s->hashed = 0;
    }
    for (; s->hashed < s->n; s->hashed++) *scope_slot(s, s->t[s->hashed].obj) = s->hashed + 1;
    uint32_t at = *scope_slot(s, o);
    return at ? s->t[at - 1].seen : 0;
}
/* Adds a use and gives the ones there were. */
static inline uint32_t scope_add(BgnScopeList *s, BgnObj *o, uint32_t use) {
    uint64_t w = atomic_load_explicit(&o->scope, memory_order_relaxed), id = w >> 8;
    uint32_t seen = id == s->id ? (uint32_t)(w & 0xff) : unlikely(id >= s->floor) ? scope_seen(s, o) : 0;
    if (id != s->id || (seen | use) != seen) atomic_store_explicit(&o->scope, s->id << 8 | seen | use, memory_order_relaxed);
    return seen;
}
static inline bool conflicting(uint32_t uses) { return uses & USE_WRITES && uses & (uses - 1); }

bool bgn_scope_texture(BgnScopeList *s, BgnRec *r, const char *fn, WGPUTexture t, uint32_t aspects, uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers, uint8_t use) {
    uint32_t all = scope_add(s, &t->obj, use) | use;
    if (unlikely(conflicting(all)))
        for (uint32_t i = 0; i < s->n; i++) {
            BgnScopeUse *x = &s->t[i];
            if (x->obj == t && x->aspects & aspects && conflicting(x->use | use) && x->mip < mip + mips && mip < x->mip + x->mips && x->layer < layer + layers && layer < x->layer + x->layers) {
                bgn_rec_error(r, fn, NULL, "Attempted to use Texture with '%s' label (mips %u..%u layers %u..%u) with conflicting usages in one usage scope: 0x%x and 0x%x", bgn_label(t), mip, mip + mips, layer, layer + layers, x->use, use);
                return false;
            }
        }
    BGN_GROW(s->t, s->n, s->cap);
    s->t[s->n++] = (BgnScopeUse){t, mip, mips, layer, layers, aspects, use, (uint8_t)all};
    return true;
}

bool bgn_scope_buffer(BgnScopeList *s, BgnRec *r, const char *fn, WGPUBuffer b, uint8_t use) {
    uint32_t seen = scope_add(s, &b->obj, use), all = seen | use;
    if (likely(seen == all)) return true;
    if (unlikely(conflicting(all))) {
        bgn_rec_error(r, fn, NULL, "Attempted to use Buffer with '%s' label with conflicting usages in one usage scope: 0x%x", bgn_label(b), all);
        return false;
    }
    BGN_GROW(s->t, s->n, s->cap);
    s->t[s->n++] = (BgnScopeUse){.obj = b, .use = use, .seen = (uint8_t)all};
    return true;
}

bool bgn_scope_group(BgnScopeList *s, BgnRec *r, const char *fn, WGPUBindGroup g) {
    for (uint32_t i = 0; i < g->ntex_uses; i++) {
        WGPUTextureView v = g->tex_uses[i].view;
        if (!bgn_scope_texture(s, r, fn, v->tex, v->aspects, v->mip, v->mips, v->layer, v->layers, g->tex_uses[i].use)) return false;
    }
    for (uint32_t i = 0; i < g->nbuf_uses; i++)
        if (!bgn_scope_buffer(s, r, fn, g->buf_uses[i].buffer, g->buf_uses[i].use)) return false;
    return true;
}

/* ---- Bind groups and immediates ------------------------------------------------------------------------------ */
bool bgn_use_group(BgnRec *r, const char *fn, WGPUBindGroup g) {
    if (likely(atomic_load_explicit(&g->obj.mark, memory_order_relaxed) == r->serial)) return true;
    if (!bgn_check(r, fn, g)) return false;
    for (uint32_t i = 0; i < g->ntex_uses; i++) {
        WGPUTextureView v = g->tex_uses[i].view;
        if (!bgn_check(r, fn, v->tex)) return false;
        bgn_rec_use(r, v->tex);
        bgn_rec_init(r, v->tex, v->aspects, v->mip, v->mips, v->layer, v->layers, INIT_NEEDED);
    }
    for (uint32_t i = 0; i < g->nbuf_uses; i++) {
        if (!bgn_check(r, fn, g->buf_uses[i].buffer)) return false;
        bgn_rec_use(r, g->buf_uses[i].buffer);
    }
    bgn_rec_use_slow(r, &g->obj);
    return true;
}

bool bgn_set_group(BgnBindings *b, BgnRec *r, const char *fn, uint32_t index, WGPUBindGroup g, size_t n, const uint32_t *offsets) {
    if (unlikely(index >= BGN_MAX_GROUPS || (g && index >= g->obj.device->limits.maxBindGroups))) {
        bgn_rec_error(r, fn, NULL, "Bind group index %u is greater than the device's configured `max_bind_groups` limit %u", index, g ? g->obj.device->limits.maxBindGroups : BGN_MAX_GROUPS);
        return false;
    }
    if (!g) {
        b->bg[index] = NULL;
        b->dirty |= 1u << index;
        return true;
    }
    if (!bgn_use_group(r, fn, g)) return false;
    if (unlikely(n != g->layout->ndyn)) {
        bgn_rec_error(r, fn, NULL, "Bind group %u expects %u dynamic offset%s. However %zu dynamic offset%s were provided.", index, g->layout->ndyn, g->layout->ndyn == 1 ? "" : "s", n, n == 1 ? "" : "s");
        return false;
    }
    bool changed = b->bg[index] != g;
    for (size_t i = 0; i < n; i++) {
        BgnDyn *y = &g->dyn[i];
        if (unlikely(offsets[i] % y->align)) {
            bgn_rec_error(r, fn, NULL, "Dynamic binding index %zu (targeting bind group %u, binding %u) with value %u, does not respect the device's requested offset alignment, which limits the alignment to %u", i, index, y->binding, offsets[i], y->align);
            return false;
        }
        if (unlikely(offsets[i] > y->limit)) {
            bgn_rec_error(r, fn, NULL, "Dynamic binding offset index %zu with offset %u would overrun the buffer bound to bind group %u -> binding %u. The maximum offset is %llu.", i, offsets[i], index, y->binding, y->limit);
            return false;
        }
        if (b->dyn[index][i] != offsets[i]) { b->dyn[index][i] = offsets[i]; changed = true; }
    }
    r->wrote_indirect |= g->writes_indirect;
    if (changed) {
        b->bg[index] = g;
        b->dirty |= 1u << index;
    }
    return true;
}

bool bgn_set_immediates(BgnBindings *b, BgnRec *r, const char *fn, WGPUPipelineLayout l, uint32_t offset, const void *data, size_t size) {
    if (!l) { bgn_rec_error(r, fn, NULL, "A pipeline must be set before immediate data"); return false; }
    if (offset % 4 || size % 4) { bgn_rec_error(r, fn, NULL, "Immediate data offset %u and size %zu must be multiples of 4", offset, size); return false; }
    if (offset > l->immediates || size > l->immediates - offset) {
        bgn_rec_error(r, fn, NULL, "Provided immediate data range %u..%zu exceeds the pipeline layout's immediate size %u", offset, offset + size, l->immediates);
        return false;
    }
    if (size && memcmp(b->imm + offset, data, size)) {
        memcpy(b->imm + offset, data, size);
        b->dirty |= DIRTY_IMM;
    }
    return true;
}

void bgn_layout_changed(BgnBindings *b, WGPUPipelineLayout l) {
    WGPUPipelineLayout o = b->layout;
    if (o == l) return;
    for (uint32_t i = 0; i < l->ngroups; i++) {
        /* The old layout must have had this very group there: otherwise its other groups may have used these slots. */
        bool same = o && i < o->ngroups && o->groups[i] == l->groups[i] && !memcmp(o->buf[i], l->buf[i], 3) && !memcmp(o->tex[i], l->tex[i], 3) && !memcmp(o->smp[i], l->smp[i], 3);
        if (!same || !b->applied[i]) { b->applied[i] = NULL; b->dirty |= 1u << i; }
    }
    for (uint32_t i = l->ngroups; i < BGN_MAX_GROUPS; i++) b->applied[i] = NULL;
    if (l->immediates) {
        if (!o || o->immediates != l->immediates) memset(b->imm, 0, l->immediates);
        b->dirty |= DIRTY_IMM;
    }
    b->layout = l;
}

bool bgn_check_groups(BgnBindings *b, BgnRec *r, const char *fn, WGPUPipelineLayout l, const BgnLateSize *late, uint32_t nlate) {
    for (uint32_t i = 0; i < l->ngroups; i++) {
        WGPUBindGroupLayout need = l->groups[i];
        if (!need) continue;
        WGPUBindGroup g = b->bg[i];
        if (unlikely(!g)) {
            bgn_rec_error(r, fn, NULL, "The BindGroupLayout with '%s' label at index %u is not compatible with the current pipeline: no bind group is set at this index", bgn_label(need), i);
            return false;
        }
        if (unlikely(g->layout != need)) {
            bgn_rec_error(r, fn, NULL, "Bind group at index %u is incompatible with the current set pipeline: its layout '%s' is not the layout '%s' of the pipeline%s", i, bgn_label(g->layout), bgn_label(need),
                          need->exclusive || g->layout->exclusive ? ". Bind group layouts of pipelines made with automatic layouts only work with that pipeline." : "");
            return false;
        }
    }
    for (uint32_t i = 0; i < nlate; i++) {
        WGPUBindGroup g = b->bg[late[i].group];
        if (unlikely(g->sizes[late[i].entry] < late[i].size)) {
            bgn_rec_error(r, fn, NULL, "In bind group index %u, the buffer bound at binding index %u is bound with size %llu where the shader expects %llu.", late[i].group, g->layout->e[late[i].entry].binding, g->sizes[late[i].entry], late[i].size);
            return false;
        }
    }
    return true;
}

/* ---- Encoder objects ---------------------------------------------------------------------------------------- */
WGPUCommandEncoder wgpuDeviceCreateCommandEncoder(WGPUDevice d, WGPUCommandEncoderDescriptor const *desc) {
    NEED(d, "device");
    WGPUCommandEncoder e = bgn_new(sizeof *e, BGN_COMMAND_ENCODER, d, desc ? desc->label : (WGPUStringView){0});
    if (!bgn_alive(d, "wgpuDeviceCreateCommandEncoder", bgn_label(e))) { e->obj.error = true; return e; }
    e->rec = bgn_rec_new(d);
    if (e->obj.label) @autoreleasepool { e->rec->cb.label = [NSString stringWithUTF8String:e->obj.label]; }
    return e;
}

void bgn_command_encoder_free(WGPUCommandEncoder e) {
    if (e->rec) bgn_rec_drop(e->obj.device, e->rec);
    free(e);
}
void bgn_command_buffer_free(WGPUCommandBuffer c) {
    if (c->rec) bgn_rec_drop(c->obj.device, c->rec);
    free(c);
}

WGPUCommandBuffer wgpuCommandEncoderFinish(WGPUCommandEncoder e, WGPUCommandBufferDescriptor const *desc) {
    NEED(e, "command encoder");
    const char *fn = "wgpuCommandEncoderFinish";
    WGPUDevice d = e->obj.device;
    WGPUCommandBuffer c = bgn_new(sizeof *c, BGN_COMMAND_BUFFER, d, desc ? desc->label : (WGPUStringView){0});
    BgnRec *r = e->finished ? NULL : e->rec;
    e->finished = true;
    if (!r) {
        c->obj.error = true;
        bgn_error(d, fn, bgn_label(e), e->obj.error ? "Command encoder is invalid" : "Command encoder is already finished");
        return c;
    }
    if (e->open && !r->err) bgn_rec_error(r, fn, NULL, "Encoder is locked by a previously created render/compute pass. Before recording any new commands, the pass must be ended.");
    if (e->debug_depth && !r->err) bgn_rec_error(r, "wgpuCommandEncoderPushDebugGroup", NULL, "A debug group was not popped before the encoder was finished");
    e->rec = NULL;
    if (r->err) {
        char *text = r->err;
        r->err = NULL;
        c->obj.error = true;
        if (e->open) e->rec = r; /* the pass still needs it; dropped with the encoder */
        else bgn_rec_drop(d, r);
        bgn_error(d, fn, bgn_label(e), "%s", text);
        free(text);
        return c;
    }
    @autoreleasepool {
        bgn_rec_close(r);
        bgn_args_end(r);
        if (c->obj.label) r->cb.label = [NSString stringWithUTF8String:c->obj.label];
    }
    for (uint32_t i = 0; i < r->ndiscards; i++) {
        BGN_GROW(r->inits, r->ninits, r->cinits);
        r->inits[r->ninits++] = r->discards[i];
    }
    c->rec = r;
    return c;
}

/* ---- Buffer copies ---------------------------------------------------------------------------------------------- */
void wgpuCommandEncoderCopyBufferToBuffer(WGPUCommandEncoder e, WGPUBuffer src, uint64_t so, WGPUBuffer dst, uint64_t dof, uint64_t size) {
    const char *fn = "wgpuCommandEncoderCopyBufferToBuffer";
    BgnRec *r = bgn_encoder_rec(e, fn);
    if (!r) return;
    if (src == dst) { bgn_rec_error(r, fn, NULL, "Source and destination cannot be the same buffer"); return; }
    if (!bgn_use_buffer(r, fn, src, WGPUBufferUsage_CopySrc, "COPY_SRC") || !bgn_use_buffer(r, fn, dst, WGPUBufferUsage_CopyDst, "COPY_DST")) return;
    if (size % 4) { bgn_rec_error(r, fn, NULL, "Copy size %llu does not respect `COPY_BUFFER_ALIGNMENT`", size); return; }
    if (so % 4 || dof % 4) { bgn_rec_error(r, fn, NULL, "Buffer offset %llu is not aligned to block size or `COPY_BUFFER_ALIGNMENT`", so % 4 ? so : dof); return; }
    if (so > src->size || size > src->size - so) { bgn_rec_error(r, fn, NULL, "Copy of %llu..%llu would end up overrunning the bounds of the Source buffer of size %llu", so, so + size, src->size); return; }
    if (dof > dst->size || size > dst->size - dof) { bgn_rec_error(r, fn, NULL, "Copy of %llu..%llu would end up overrunning the bounds of the Destination buffer of size %llu", dof, dof + size, dst->size); return; }
    bgn_rec_wrote(r, dst);
    if (size) [bgn_rec_blit(r) copyFromBuffer:src->mtl sourceOffset:so toBuffer:dst->mtl destinationOffset:dof size:size];
}

void wgpuCommandEncoderClearBuffer(WGPUCommandEncoder e, WGPUBuffer b, uint64_t offset, uint64_t size) {
    const char *fn = "wgpuCommandEncoderClearBuffer";
    if (!size) bgn_panic("%s: invalid size", fn);
    BgnRec *r = bgn_encoder_rec(e, fn);
    if (!r || !bgn_use_buffer(r, fn, b, WGPUBufferUsage_CopyDst, "COPY_DST")) return;
    if (size == WGPU_WHOLE_SIZE) size = offset <= b->size ? b->size - offset : 0;
    if (offset % 4) { bgn_rec_error(r, fn, NULL, "Buffer clear offset %llu is not a multiple of `COPY_BUFFER_ALIGNMENT`", offset); return; }
    if (size % 4) { bgn_rec_error(r, fn, NULL, "Buffer clear size %llu is not a multiple of `COPY_BUFFER_ALIGNMENT`", size); return; }
    if (offset > b->size || size > b->size - offset) { bgn_rec_error(r, fn, NULL, "Clear of %llu..%llu would end up overrunning the bounds of the buffer of size %llu", offset, offset + size, b->size); return; }
    bgn_rec_wrote(r, b);
    if (size) [bgn_rec_blit(r) fillBuffer:b->mtl range:NSMakeRange(offset, size) value:0];
}

/* ---- Texture copies ---------------------------------------------------------------------------------------------- */
MTLBlitOption bgn_blit_option(WGPUTexture t, uint32_t aspects) {
    if (t->fmt->mtl != MTLPixelFormatDepth32Float_Stencil8) return MTLBlitOptionNone;
    return aspects == ASPECT_DEPTH ? MTLBlitOptionDepthFromDepthStencil : MTLBlitOptionStencilFromDepthStencil;
}

/* Checks everything about the texture side; fills the clamped extent Metal wants. */
static char *check_texture_side(WGPUDevice d, const WGPUTexelCopyTextureInfo *t, const WGPUExtent3D *e, WGPUTextureUsage need, BgnCopyInfo *out) {
    WGPUTexture x = t->texture;
    if (!x) bgn_panic("invalid texture for a copy operation");
    if (x->obj.device != d) return bgn_format_text("Texture with '%s' label belongs to another device", bgn_label(x));
    if (x->obj.error || x->obj.destroyed) return bgn_format_text("Texture with '%s' label %s", bgn_label(x), x->obj.error ? "is invalid" : "has been destroyed");
    if (!(x->usage & need)) return bgn_format_text("Usage flags 0x%llx of Texture with '%s' label do not contain required usage flags %s", (unsigned long long)x->usage, bgn_label(x), need == WGPUTextureUsage_CopySrc ? "COPY_SRC" : "COPY_DST");
    if (t->mipLevel >= x->mips) return bgn_format_text("Texture mip level %u is out of range, the texture has %u", t->mipLevel, x->mips);
    const BgnFormat *f = x->fmt;
    out->aspects = bgn_aspect_mask(f, t->aspect);
    if (!out->aspects) return bgn_format_text("Texture aspect %u is not in the texture format %s", (unsigned)t->aspect, f->name);
    uint32_t vw = bgn_mip(x->size.width, t->mipLevel), vh = bgn_mip(x->size.height, t->mipLevel);
    uint32_t vd = x->dim == WGPUTextureDimension_3D ? bgn_mip(x->size.depthOrArrayLayers, t->mipLevel) : x->size.depthOrArrayLayers;
    uint32_t w = ALIGN_UP(vw, f->bw), h = ALIGN_UP(vh, f->bh);
    if (t->origin.x > w || e->width > w - t->origin.x) return bgn_format_text("Copy of X %u..%llu would end up overrunning the bounds of the texture of size %u", t->origin.x, (unsigned long long)t->origin.x + e->width, w);
    if (t->origin.y > h || e->height > h - t->origin.y) return bgn_format_text("Copy of Y %u..%llu would end up overrunning the bounds of the texture of size %u", t->origin.y, (unsigned long long)t->origin.y + e->height, h);
    if (t->origin.z > vd || e->depthOrArrayLayers > vd - t->origin.z) return bgn_format_text("Copy of Z %u..%llu would end up overrunning the bounds of the texture of size %u", t->origin.z, (unsigned long long)t->origin.z + e->depthOrArrayLayers, vd);
    if (t->origin.x % f->bw || t->origin.y % f->bh) return bgn_format_text("Copy origin (%u, %u) is not aligned to the block size of %s", t->origin.x, t->origin.y, f->name);
    if (e->width % f->bw || e->height % f->bh) return bgn_format_text("Copy size (%u, %u) is not a multiple of the block size of %s", e->width, e->height, f->name);
    if ((!(f->aspects & ASPECT_COLOR) || x->samples > 1) && (t->origin.x || t->origin.y || e->width != vw || e->height != vh))
        return bgn_format_text("Copies of depth, stencil or multisampled textures must cover the whole subresource (%ux%u)", vw, vh);
    out->physical = (WGPUExtent3D){MIN2(e->width, vw - MIN2(t->origin.x, vw)), MIN2(e->height, vh - MIN2(t->origin.y, vh)), e->depthOrArrayLayers};
    return NULL;
}

char *bgn_check_linear_copy(WGPUDevice d, const WGPUTexelCopyTextureInfo *t, const WGPUTexelCopyBufferLayout *l, uint64_t size, const WGPUExtent3D *e, bool to_texture, bool queue, BgnCopyInfo *out) {
    char *why = check_texture_side(d, t, e, to_texture ? WGPUTextureUsage_CopyDst : WGPUTextureUsage_CopySrc, out);
    if (why) return why;
    WGPUTexture x = t->texture;
    const BgnFormat *f = x->fmt;
    if (x->samples > 1) return bgn_format_text("Source or destination texture must not be multisampled (sample count %u)", x->samples);
    uint32_t bytes = bgn_format_copy_bytes(x->format, out->aspects);
    bool depth32 = out->aspects == ASPECT_DEPTH && (x->format == WGPUTextureFormat_Depth32Float || x->format == WGPUTextureFormat_Depth32FloatStencil8);
    if (!bytes || (to_texture && depth32)) return bgn_format_text("Copying %s textures with format %s and aspects 0x%x is not supported", to_texture ? "to" : "from", f->name, out->aspects);
    uint32_t align = f->aspects & ASPECT_COLOR ? bytes : 4;
    if (!queue && l->offset % align) return bgn_format_text("Buffer offset %llu is not aligned to block size or `COPY_BUFFER_ALIGNMENT`", l->offset);
    uint32_t bw = e->width / f->bw, bh = e->height / f->bh, z = e->depthOrArrayLayers;
    uint64_t row = (uint64_t)bw * bytes;
    out->blocks_w = bw;
    out->blocks_h = bh;
    if (l->bytesPerRow == WGPU_COPY_STRIDE_UNDEFINED) {
        if (bh > 1 || z > 1) return bgn_format_text("Bytes per row must be specified for a copy of more than one row");
        out->bytes_per_row = (uint32_t)row;
    } else {
        if (!queue && l->bytesPerRow % 256) return bgn_format_text("Bytes per row does not respect `COPY_BYTES_PER_ROW_ALIGNMENT` (256): %u", l->bytesPerRow);
        if (l->bytesPerRow < row) return bgn_format_text("Number of bytes per row (%u) is less than the number of bytes in a complete row (%llu)", l->bytesPerRow, row);
        out->bytes_per_row = l->bytesPerRow;
    }
    if (l->rowsPerImage == WGPU_COPY_STRIDE_UNDEFINED) {
        if (z > 1) return bgn_format_text("Rows per image must be specified for a copy of more than one image");
        out->rows = bh;
    } else {
        if (l->rowsPerImage < bh) return bgn_format_text("Number of rows per image (%u) is less than the number of rows in a complete image (%u)", l->rowsPerImage, bh);
        out->rows = l->rowsPerImage;
    }
    uint64_t image = (uint64_t)out->bytes_per_row * out->rows;
    uint64_t last = bh ? (uint64_t)(bh - 1) * out->bytes_per_row + row : 0;
    bool huge = z && (__builtin_mul_overflow((uint64_t)(z - 1), image, &out->needed) || __builtin_add_overflow(out->needed, last, &out->needed));
    if (!z) out->needed = 0;
    if (huge || l->offset > size || out->needed > size - l->offset) return bgn_format_text("Copy of %llu bytes at offset %llu would end up overrunning the bounds of the %s of size %llu", huge ? UINT64_MAX : out->needed, l->offset, queue ? "source data" : "buffer", size);
    return NULL;
}

static bool covers(WGPUTexture t, uint32_t mip, const WGPUOrigin3D *o, const WGPUExtent3D *e) {
    return !o->x && !o->y && e->width >= bgn_mip(t->size.width, mip) && e->height >= bgn_mip(t->size.height, mip) &&
           (t->dim != WGPUTextureDimension_3D || (!o->z && e->depthOrArrayLayers == bgn_mip(t->size.depthOrArrayLayers, mip)));
}
static void copy_init(BgnRec *r, const WGPUTexelCopyTextureInfo *t, const WGPUExtent3D *e, uint32_t aspects, bool write) {
    bool d3 = t->texture->dim == WGPUTextureDimension_3D;
    uint8_t op = write && covers(t->texture, t->mipLevel, &t->origin, e) ? INIT_WRITTEN : INIT_NEEDED;
    if (r->ndiscards) bgn_flush_discards(r);
    bgn_rec_use(r, t->texture);
    bgn_rec_init(r, t->texture, aspects, t->mipLevel, 1, d3 ? 0 : t->origin.z, d3 ? 1 : e->depthOrArrayLayers, op);
}

static void buffer_texture_copy(WGPUCommandEncoder e, const char *fn, const WGPUTexelCopyBufferInfo *b, const WGPUTexelCopyTextureInfo *t, const WGPUExtent3D *size, bool to_texture) {
    BgnRec *r = bgn_encoder_rec(e, fn);
    if (!r || !bgn_use_buffer(r, fn, b->buffer, to_texture ? WGPUBufferUsage_CopySrc : WGPUBufferUsage_CopyDst, to_texture ? "COPY_SRC" : "COPY_DST")) return;
    BgnCopyInfo ci = {0};
    char *why = bgn_check_linear_copy(e->obj.device, t, &b->layout, b->buffer->size, size, to_texture, false, &ci);
    if (why) { bgn_rec_error(r, fn, NULL, "%s", why); free(why); return; }
    if (!size->width || !size->height || !size->depthOrArrayLayers) return;
    copy_init(r, t, size, ci.aspects, to_texture);
    if (!to_texture) bgn_rec_wrote(r, b->buffer);
    WGPUTexture x = t->texture;
    bool d3 = x->dim == WGPUTextureDimension_3D;
    uint32_t slices = d3 ? 1 : size->depthOrArrayLayers;
    uint64_t image = (uint64_t)ci.bytes_per_row * ci.rows;
    MTLSize ms = MTLSizeMake(ci.physical.width, ci.physical.height, d3 ? size->depthOrArrayLayers : 1);
    MTLOrigin mo = MTLOriginMake(t->origin.x, t->origin.y, d3 ? t->origin.z : 0);
    MTLBlitOption opt = bgn_blit_option(x, ci.aspects);
    id<MTLBlitCommandEncoder> blit = bgn_rec_blit(r);
    for (uint32_t z = 0; z < slices; z++) {
        uint32_t slice = d3 ? 0 : t->origin.z + z;
        uint64_t at = b->layout.offset + z * image, per_image = d3 ? image : 0;
        if (to_texture)
            [blit copyFromBuffer:b->buffer->mtl sourceOffset:at sourceBytesPerRow:ci.bytes_per_row sourceBytesPerImage:per_image sourceSize:ms
                       toTexture:x->mtl destinationSlice:slice destinationLevel:t->mipLevel destinationOrigin:mo options:opt];
        else
            [blit copyFromTexture:x->mtl sourceSlice:slice sourceLevel:t->mipLevel sourceOrigin:mo sourceSize:ms
                         toBuffer:b->buffer->mtl destinationOffset:at destinationBytesPerRow:ci.bytes_per_row destinationBytesPerImage:per_image options:opt];
    }
}
void wgpuCommandEncoderCopyBufferToTexture(WGPUCommandEncoder e, WGPUTexelCopyBufferInfo const *src, WGPUTexelCopyTextureInfo const *dst, WGPUExtent3D const *size) {
    NEED(src, "source"); NEED(dst, "destination"); NEED(size, "copy size");
    buffer_texture_copy(e, "wgpuCommandEncoderCopyBufferToTexture", src, dst, size, true);
}
void wgpuCommandEncoderCopyTextureToBuffer(WGPUCommandEncoder e, WGPUTexelCopyTextureInfo const *src, WGPUTexelCopyBufferInfo const *dst, WGPUExtent3D const *size) {
    NEED(src, "source"); NEED(dst, "destination"); NEED(size, "copy size");
    buffer_texture_copy(e, "wgpuCommandEncoderCopyTextureToBuffer", dst, src, size, false);
}

void wgpuCommandEncoderCopyTextureToTexture(WGPUCommandEncoder e, WGPUTexelCopyTextureInfo const *src, WGPUTexelCopyTextureInfo const *dst, WGPUExtent3D const *size) {
    const char *fn = "wgpuCommandEncoderCopyTextureToTexture";
    NEED(src, "source"); NEED(dst, "destination"); NEED(size, "copy size");
    BgnRec *r = bgn_encoder_rec(e, fn);
    if (!r) return;
    BgnCopyInfo a = {0}, b = {0};
    char *why = check_texture_side(e->obj.device, src, size, WGPUTextureUsage_CopySrc, &a);
    if (!why) why = check_texture_side(e->obj.device, dst, size, WGPUTextureUsage_CopyDst, &b);
    WGPUTexture s = src->texture, t = dst->texture;
    uint32_t n = size->depthOrArrayLayers;
    if (!why) {
        if (s->format != t->format && s->format != bgn_format_srgb_flip(t->format)) why = bgn_format_text("Source format (%s) and destination format (%s) are not copy-compatible (they may only differ in srgb-ness)", s->fmt->name, t->fmt->name);
        else if (a.aspects != s->fmt->aspects || b.aspects != t->fmt->aspects) why = bgn_format_text("Copies between textures must use all aspects of the format %s", s->fmt->name);
        else if (s->samples != t->samples) why = bgn_format_text("Source texture sample count (%u) must match destination texture sample count (%u)", s->samples, t->samples);
        else if (s == t && src->mipLevel == dst->mipLevel && (s->dim == WGPUTextureDimension_3D || (src->origin.z < dst->origin.z + n && dst->origin.z < src->origin.z + n))) why = bgn_format_text("Source and destination of a copy must not be the same subresource of the same texture");
    }
    if (why) { bgn_rec_error(r, fn, NULL, "%s", why); free(why); return; }
    if (!size->width || !size->height || !n) return;
    copy_init(r, src, size, a.aspects, false);
    copy_init(r, dst, size, b.aspects, true);
    bool s3 = s->dim == WGPUTextureDimension_3D, t3 = t->dim == WGPUTextureDimension_3D;
    id<MTLTexture> from = s->mtl;
    @autoreleasepool {
        if (s->format != t->format) { /* Metal wants equal formats; the bytes are the same */
            from = [from newTextureViewWithPixelFormat:t->fmt->mtl];
            bgn_retire_id(e->obj.device, from);
        }
        id<MTLBlitCommandEncoder> blit = bgn_rec_blit(r);
        MTLSize ms = MTLSizeMake(size->width, size->height, s3 && t3 ? n : 1); /* whole blocks, even in a mip smaller than one */
        for (uint32_t z = 0; z < (s3 && t3 ? 1 : n); z++)
            [blit copyFromTexture:from sourceSlice:s3 ? 0 : src->origin.z + z sourceLevel:src->mipLevel sourceOrigin:MTLOriginMake(src->origin.x, src->origin.y, s3 ? src->origin.z + z : 0) sourceSize:ms
                        toTexture:t->mtl destinationSlice:t3 ? 0 : dst->origin.z + z destinationLevel:dst->mipLevel destinationOrigin:MTLOriginMake(dst->origin.x, dst->origin.y, t3 ? dst->origin.z + z : 0)];
    }
}

void wgpuCommandEncoderClearTexture(WGPUCommandEncoder e, WGPUTexture t, WGPUImageSubresourceRange const *g) {
    const char *fn = "wgpuCommandEncoderClearTexture";
    if (!g) bgn_panic("%s: invalid range", fn);
    if (!g->mipLevelCount) bgn_panic("%s: invalid mipLevelCount", fn);
    if (!g->arrayLayerCount) bgn_panic("%s: invalid arrayLayerCount", fn);
    BgnRec *r = bgn_encoder_rec(e, fn);
    if (!r) return;
    if (!bgn_feature(e->obj.device, WGPUNativeFeature_ClearTexture)) { bgn_rec_error(r, fn, NULL, "To use clear_texture the CLEAR_TEXTURE feature needs to be enabled"); return; }
    if (!bgn_check(r, fn, t)) return;
    if (!(t->usage & WGPUTextureUsage_CopyDst)) { bgn_rec_error(r, fn, NULL, "Texture with '%s' label needs COPY_DST usage to be cleared", bgn_label(t)); return; }
    uint32_t aspects = bgn_aspect_mask(t->fmt, g->aspect);
    if (!aspects) { bgn_rec_error(r, fn, NULL, "Texture with '%s' label lacks the aspects that were specified in the image subresource range", bgn_label(t)); return; }
    uint32_t mips = g->mipLevelCount == WGPU_MIP_LEVEL_COUNT_UNDEFINED ? (g->baseMipLevel < t->mips ? t->mips - g->baseMipLevel : 0) : g->mipLevelCount;
    uint32_t total = bgn_layers(t), layers = g->arrayLayerCount == WGPU_ARRAY_LAYER_COUNT_UNDEFINED ? (g->baseArrayLayer < total ? total - g->baseArrayLayer : 0) : g->arrayLayerCount;
    if (g->baseMipLevel > t->mips || mips > t->mips - g->baseMipLevel) { bgn_rec_error(r, fn, NULL, "Image subresource level range %u..%u is outside of the texture's level range 0..%u", g->baseMipLevel, g->baseMipLevel + mips, t->mips); return; }
    if (g->baseArrayLayer > total || layers > total - g->baseArrayLayer) { bgn_rec_error(r, fn, NULL, "Image subresource layer range %u..%u is outside of the texture's layer range 0..%u", g->baseArrayLayer, g->baseArrayLayer + layers, total); return; }
    bgn_rec_use(r, t);
    if (!mips || !layers) return;
    if (r->ndiscards) bgn_flush_discards(r);
    bgn_rec_init(r, t, aspects, g->baseMipLevel, mips, g->baseArrayLayer, layers, INIT_WRITTEN);
    bgn_clear_texture(e->obj.device, r, t, aspects, g->baseMipLevel, mips, g->baseArrayLayer, layers);
}

/* ---- Queries ---------------------------------------------------------------------------------------------------------- */
/* An M4 stores the timestamps of a pass some time after the pass, and neither barriers nor fences nor an MTLEvent make a
 * resolve wait for them. They are there once their command buffer has finished, so the resolve goes into another one,
 * which is committed only then. The GPU can't do the waiting: Metal ends a command buffer that waits for 5 seconds. */
void bgn_rec_wait_timestamps(BgnRec *r) {
    if (r->waited) return;
    bgn_rec_split(r);
    BGN_GROW(r->waits, r->nwaits, r->cwaits);
    r->waits[r->nwaits++] = (BgnWait){(uint32_t)r->before.count, r->timed};
    r->timed = false;
    r->waited = true;
}

void wgpuCommandEncoderResolveQuerySet(WGPUCommandEncoder e, WGPUQuerySet q, uint32_t first, uint32_t count, WGPUBuffer dst, uint64_t offset) {
    const char *fn = "wgpuCommandEncoderResolveQuerySet";
    BgnRec *r = bgn_encoder_rec(e, fn);
    if (!r || !bgn_check(r, fn, q) || !bgn_use_buffer(r, fn, dst, WGPUBufferUsage_QueryResolve, "QUERY_RESOLVE")) return;
    if (offset % 256) { bgn_rec_error(r, fn, NULL, "Queries can only be resolved to buffer offsets that are a multiple of 256, got %llu", offset); return; }
    if (first > q->count || count > q->count - first) { bgn_rec_error(r, fn, NULL, "Query %u..%llu is out of range for a query set of size %u", first, (unsigned long long)first + count, q->count); return; }
    uint64_t bytes = (uint64_t)count * 8;
    if (offset > dst->size || bytes > dst->size - offset) { bgn_rec_error(r, fn, NULL, "Resolving queries %u..%u would end up overrunning the bounds of the destination buffer of size %llu using offsets %llu..%llu", first, first + count, dst->size, offset, offset + bytes); return; }
    bgn_rec_use(r, q);
    if (!count) return;
    if (q->type == WGPUQueryType_Timestamp) bgn_rec_wait_timestamps(r);
    bgn_rec_wrote(r, dst);
    id<MTLBlitCommandEncoder> blit = bgn_rec_blit(r);
    if (q->type == WGPUQueryType_Occlusion) {
        [blit copyFromBuffer:q->buf sourceOffset:(uint64_t)first * 8 toBuffer:dst->mtl destinationOffset:offset size:bytes];
        return;
    }
    [blit resolveCounters:q->samples inRange:NSMakeRange(first, count) destinationBuffer:dst->mtl destinationOffset:offset];
    bgn_zero_unwritten(r, dst->mtl, offset, count);
}

void wgpuCommandEncoderWriteTimestamp(WGPUCommandEncoder e, WGPUQuerySet q, uint32_t index) {
    const char *fn = "wgpuCommandEncoderWriteTimestamp";
    BgnRec *r = bgn_encoder_rec(e, fn);
    if (!r) return;
    WGPUDevice d = e->obj.device;
    if (!bgn_feature(d, WGPUNativeFeature_TimestampQueryInsideEncoders)) { bgn_rec_error(r, fn, NULL, "Features TIMESTAMP_QUERY_INSIDE_ENCODERS are required but not enabled on the device"); return; }
    if (!bgn_check(r, fn, q)) return;
    if (q->type != WGPUQueryType_Timestamp) { bgn_rec_error(r, fn, NULL, "The query set is not a timestamp query set"); return; }
    if (index >= q->count) { bgn_rec_error(r, fn, NULL, "Query %u is out of range for a query set of size %u", index, q->count); return; }
    bgn_rec_use(r, q);
    r->timed = true;
    r->waited = false;
    @autoreleasepool {
        bool blit = r->blit;
        bgn_rec_close(r);
        if (blit) [[r->cb computeCommandEncoder] endEncoding]; /* directly behind another blit pass Metal drops the sample */
        MTLBlitPassDescriptor *p = [MTLBlitPassDescriptor new];
        p.sampleBufferAttachments[0].sampleBuffer = q->samples;
        p.sampleBufferAttachments[0].startOfEncoderSampleIndex = MTLCounterDontSample;
        p.sampleBufferAttachments[0].endOfEncoderSampleIndex = index;
        os_unfair_lock_lock(&d->cache_lock);
        if (!d->scratch) d->scratch = [d->mtl newBufferWithLength:16 options:MTLResourceStorageModePrivate];
        id<MTLBuffer> scratch = d->scratch;
        os_unfair_lock_unlock(&d->cache_lock);
        id<MTLBlitCommandEncoder> b = [r->cb blitCommandEncoderWithDescriptor:p];
        [b fillBuffer:scratch range:NSMakeRange(0, 16) value:0]; /* Metal drops the sample of an empty pass */
        [b endEncoding];
    }
}

/* ---- Debug groups --------------------------------------------------------------------------------------------------------- */
static NSString *sv_string(WGPUStringView s) {
    NSString *t = [[NSString alloc] initWithBytes:s.data ? s.data : "" length:bgn_sv_len(s) encoding:NSUTF8StringEncoding];
    return t ? t : @"";
}
void wgpuCommandEncoderInsertDebugMarker(WGPUCommandEncoder e, WGPUStringView label) {
    BgnRec *r = bgn_encoder_rec(e, "wgpuCommandEncoderInsertDebugMarker");
    if (r) @autoreleasepool { [bgn_rec_blit(r) insertDebugSignpost:sv_string(label)]; }
}
void wgpuCommandEncoderPushDebugGroup(WGPUCommandEncoder e, WGPUStringView label) {
    BgnRec *r = bgn_encoder_rec(e, "wgpuCommandEncoderPushDebugGroup");
    if (!r) return;
    e->debug_depth++;
    @autoreleasepool {
        bgn_rec_close(r);
        if (!r->groups) r->groups = [NSMutableArray new];
        [r->groups addObject:sv_string(label)];
        [r->cb pushDebugGroup:r->groups.lastObject];
    }
}
void wgpuCommandEncoderPopDebugGroup(WGPUCommandEncoder e) {
    const char *fn = "wgpuCommandEncoderPopDebugGroup";
    BgnRec *r = bgn_encoder_rec(e, fn);
    if (!r) return;
    if (!e->debug_depth) { bgn_rec_error(r, fn, NULL, "Cannot pop debug group, because number of pushed debug groups is zero"); return; }
    e->debug_depth--;
    @autoreleasepool { bgn_rec_close(r); [r->groups removeLastObject]; [r->cb popDebugGroup]; }
}
