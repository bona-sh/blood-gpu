/* Bind group layouts, pipeline layouts, bind groups and where each binding lands in Metal's
 * argument tables: groups in order, entries by binding number, counted separately per stage. */
#include "bgn_internal.h"

static const char *const stage_names[3] = {"VERTEX", "FRAGMENT", "COMPUTE"};
static const WGPUShaderStage stage_bits[3] = {WGPUShaderStage_Vertex, WGPUShaderStage_Fragment, WGPUShaderStage_Compute};

static inline bool is_buffer(uint32_t k) { return k <= BGN_KIND_STORAGE_READ_WRITE; }
static inline bool is_sampler(uint32_t k) { return k == BGN_KIND_SAMPLER || k == BGN_KIND_COMPARISON_SAMPLER; }

/* ---- Bind group layouts --------------------------------------------------------------------------------- */
int bgn_layout_find(WGPUBindGroupLayout l, uint32_t binding) {
    uint32_t lo = 0, hi = l->n;
    while (lo < hi) {
        uint32_t m = (lo + hi) / 2;
        if (l->e[m].binding < binding) lo = m + 1; else hi = m;
    }
    return lo < l->n && l->e[lo].binding == binding ? (int)lo : -1;
}

static int by_binding(const void *a, const void *b) {
    uint32_t x = ((const BgnBinding *)a)->binding, y = ((const BgnBinding *)b)->binding;
    return x < y ? -1 : x > y;
}

WGPUBindGroupLayout bgn_layout_make(WGPUDevice d, BgnBinding *e, uint32_t n, bool exclusive, WGPUStringView label) {
    qsort(e, n, sizeof *e, by_binding);
    uint32_t ndyn = 0;
    for (uint32_t i = 0; i < n; i++) e[i].dyn_index = e[i].dynamic ? ndyn++ : 0;
    os_unfair_lock_lock(&d->cache_lock);
    for (WGPUBindGroupLayout l = exclusive ? NULL : d->layouts; l; l = l->next)
        if (l->n == n && !memcmp(l->e, e, n * sizeof *e) && bgn_try_ref(&l->obj)) {
            os_unfair_lock_unlock(&d->cache_lock);
            free(e);
            return l;
        }
    WGPUBindGroupLayout l = bgn_new(sizeof *l, BGN_BIND_GROUP_LAYOUT, d, label);
    l->e = e;
    l->n = n;
    l->ndyn = ndyn;
    l->exclusive = exclusive;
    for (uint32_t i = 0; i < n; i++)
        for (int s = 0; s < 3; s++) {
            if (!(e[i].vis & stage_bits[s])) continue;
            if (is_buffer(e[i].kind) || e[i].count) l->nbuf[s]++;
            else if (is_sampler(e[i].kind)) l->nsmp[s]++;
            else l->ntex[s]++;
        }
    if (!exclusive) {
        l->next = d->layouts;
        d->layouts = l;
    }
    os_unfair_lock_unlock(&d->cache_lock);
    return l;
}

void bgn_bind_group_layout_free(WGPUBindGroupLayout l) {
    WGPUDevice d = l->obj.device;
    if (!l->exclusive && !l->obj.error) {
        os_unfair_lock_lock(&d->cache_lock);
        for (WGPUBindGroupLayout *p = &d->layouts; *p; p = &(*p)->next)
            if (*p == l) { *p = l->next; break; }
        os_unfair_lock_unlock(&d->cache_lock);
    }
    free(l->e);
    free(l);
}

typedef struct { uint32_t dyn_uniform, dyn_storage, uniform[3], storage[3], tex[3], stex[3], smp[3]; uint64_t elements[3], smp_elements[3]; bool arrays; } Counts;
static void count(Counts *c, const BgnBinding *e, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) {
        if (e[i].dynamic) { if (e[i].kind == BGN_KIND_UNIFORM) c->dyn_uniform++; else c->dyn_storage++; }
        c->arrays |= e[i].count != 0;
        for (int s = 0; s < 3; s++) {
            if (!(e[i].vis & stage_bits[s])) continue;
            if (e[i].count) { /* arrays have limits of their own */
                c->elements[s] += e[i].count;
                if (is_sampler(e[i].kind)) c->smp_elements[s] += e[i].count;
                continue;
            }
            uint32_t *k = e[i].kind == BGN_KIND_UNIFORM ? c->uniform : is_buffer(e[i].kind) ? c->storage : is_sampler(e[i].kind) ? c->smp : e[i].kind == BGN_KIND_TEXTURE ? c->tex : c->stex;
            k[s]++;
        }
    }
}
static char *count_problem(WGPUDevice d, const Counts *c) {
    const WGPULimits *l = &d->limits;
    const WGPUNativeLimits *native = &d->native;
#define CHECK(have, from, limit, what, where) if ((have) > from->limit) return bgn_format_text("Too many bindings of type %s in %s, limit is %u, count was %llu. Check the limit `" #limit "` passed to wgpuAdapterRequestDevice", what, where, from->limit, (unsigned long long)(have))
    CHECK(c->dyn_uniform, l, maxDynamicUniformBuffersPerPipelineLayout, "dynamic uniform buffers", "the pipeline layout");
    CHECK(c->dyn_storage, l, maxDynamicStorageBuffersPerPipelineLayout, "dynamic storage buffers", "the pipeline layout");
    for (int s = 0; s < 3; s++) {
        CHECK(c->uniform[s], l, maxUniformBuffersPerShaderStage, "UniformBuffers", stage_names[s]);
        CHECK(c->storage[s], l, maxStorageBuffersPerShaderStage, "StorageBuffers", stage_names[s]);
        CHECK(c->tex[s], l, maxSampledTexturesPerShaderStage, "SampledTextures", stage_names[s]);
        CHECK(c->stex[s], l, maxStorageTexturesPerShaderStage, "StorageTextures", stage_names[s]);
        CHECK(c->smp[s], l, maxSamplersPerShaderStage, "Samplers", stage_names[s]);
        CHECK(c->elements[s], native, maxBindingArrayElementsPerShaderStage, "BindingArrayElements", stage_names[s]);
        CHECK(c->smp_elements[s], native, maxBindingArraySamplerElementsPerShaderStage, "BindingArraySamplerElements", stage_names[s]);
    }
#undef CHECK
    return NULL;
}

/* Metal has no such rule, but the official library keeps it on every system because Vulkan needs it. */
static char *mix_problem(const Counts *c) {
    if (!c->arrays) return NULL;
    if (c->dyn_uniform || c->dyn_storage) return bgn_format_text("Bind groups may not contain both a binding array and a dynamically offset buffer");
    if (c->uniform[0] || c->uniform[1] || c->uniform[2]) return bgn_format_text("Bind groups may not contain both a binding array and a uniform buffer");
    return NULL;
}

char *bgn_storage_problem(WGPUDevice d, const BgnBinding *e) {
    const BgnFormat *f = bgn_format(e->format);
    if (e->view_dim == WGPUTextureViewDimension_Cube || e->view_dim == WGPUTextureViewDimension_CubeArray) return bgn_format_text("Binding %u entry is invalid: storage textures cannot be cube views", e->binding);
    uint32_t fl = bgn_format_flags(d, e->format), need = e->access == WGPUStorageTextureAccess_ReadOnly ? FMT_ST_R : e->access == WGPUStorageTextureAccess_WriteOnly ? FMT_ST_W : FMT_ST_RW;
    if (!f || (f->feature && !bgn_feature(d, f->feature)) || !(fl & need)) return bgn_format_text("Binding %u entry is invalid: format %s does not support storage access %s", e->binding, bgn_format_name(e->format), need == FMT_ST_R ? "read" : need == FMT_ST_W ? "write" : "read_write");
    return NULL;
}

/* Translates one entry; returns the problem with it, if any. */
static char *convert_entry(WGPUDevice d, const WGPUBindGroupLayoutEntry *in, BgnBinding *e) {
    e->binding = in->binding;
    e->vis = in->visibility;
    const WGPUBindGroupLayoutEntryExtras *ex = (const void *)bgn_chain(in->nextInChain, WGPUSType_BindGroupLayoutEntryExtras);
    e->count = ex ? ex->count : in->bindingArraySize;
    bool buf = in->buffer.type != WGPUBufferBindingType_BindingNotUsed, smp = in->sampler.type != WGPUSamplerBindingType_BindingNotUsed;
    bool tex = in->texture.sampleType != WGPUTextureSampleType_BindingNotUsed, sto = in->storageTexture.access != WGPUStorageTextureAccess_BindingNotUsed;
    if (buf + smp + tex + sto == 0) bgn_panic("invalid bind group layout entry for binding %u: no type is set", in->binding);
    if (buf + smp + tex + sto > 1) return bgn_format_text("Binding %u entry is invalid: only one of buffer, sampler, texture and storageTexture may be set", in->binding);
    if (buf) {
        e->kind = in->buffer.type == WGPUBufferBindingType_Storage ? BGN_KIND_STORAGE_READ_WRITE : in->buffer.type == WGPUBufferBindingType_ReadOnlyStorage ? BGN_KIND_STORAGE_READ : BGN_KIND_UNIFORM;
        if (in->buffer.minBindingSize == WGPU_WHOLE_SIZE) bgn_panic("invalid min binding size: WGPU_WHOLE_SIZE");
        e->dynamic = in->buffer.hasDynamicOffset;
        e->min_size = in->buffer.minBindingSize;
    } else if (smp) {
        e->kind = in->sampler.type == WGPUSamplerBindingType_Comparison ? BGN_KIND_COMPARISON_SAMPLER : BGN_KIND_SAMPLER;
        e->sample_type = in->sampler.type == WGPUSamplerBindingType_NonFiltering; /* 1 = must not filter */
    } else if (tex) {
        e->kind = BGN_KIND_TEXTURE;
        e->sample_type = in->texture.sampleType == WGPUTextureSampleType_Undefined ? WGPUTextureSampleType_Float : in->texture.sampleType;
        e->view_dim = in->texture.viewDimension == WGPUTextureViewDimension_Undefined ? WGPUTextureViewDimension_2D : in->texture.viewDimension;
        e->multisampled = in->texture.multisampled != 0;
    } else {
        e->kind = BGN_KIND_STORAGE_TEXTURE;
        e->access = in->storageTexture.access == WGPUStorageTextureAccess_Undefined ? WGPUStorageTextureAccess_WriteOnly : in->storageTexture.access;
        e->format = in->storageTexture.format;
        e->view_dim = in->storageTexture.viewDimension == WGPUTextureViewDimension_Undefined ? WGPUTextureViewDimension_2D : in->storageTexture.viewDimension;
        if (e->format == WGPUTextureFormat_Undefined) bgn_panic("invalid storage texture format for binding %u", in->binding);
    }
    if (e->binding >= d->limits.maxBindingsPerBindGroup) return bgn_format_text("Binding index %u is greater than the maximum number %u", e->binding, d->limits.maxBindingsPerBindGroup);
    if (e->vis & ~(WGPUShaderStage)7) return bgn_format_text("Binding %u: invalid visibility 0x%llx", e->binding, (unsigned long long)e->vis);
    if (e->count) {
        if (e->dynamic) return bgn_format_text("Binding %u entry is invalid: arrays of bindings can't have dynamic offsets", e->binding);
        uint32_t need = buf ? WGPUNativeFeature_BufferBindingArray : WGPUNativeFeature_TextureBindingArray;
        if (sto && bgn_feature(d, need)) need = WGPUNativeFeature_StorageResourceBindingArray; /* both */
        if (!bgn_feature(d, need)) return bgn_format_text("Binding %u entry is invalid: arrays of this binding type need feature 0x%x, which is not enabled on the device", e->binding, need);
    }
    bool writes = e->kind == BGN_KIND_STORAGE_READ_WRITE || (sto && e->access != WGPUStorageTextureAccess_ReadOnly);
    if (writes && e->vis & WGPUShaderStage_Vertex && !bgn_feature(d, WGPUNativeFeature_VertexWritableStorage))
        return bgn_format_text("Binding %u entry is invalid: writable storage bindings visible to the vertex stage need the VERTEX_WRITABLE_STORAGE feature", e->binding);
    if (tex && e->multisampled) {
        if (e->view_dim != WGPUTextureViewDimension_2D) return bgn_format_text("Binding %u entry is invalid: multisampled textures must be 2D", e->binding);
        if (e->sample_type == WGPUTextureSampleType_Float) return bgn_format_text("Binding %u entry is invalid: a multisampled texture cannot have the filterable float sample type", e->binding);
    }
    return sto ? bgn_storage_problem(d, e) : NULL;
}

WGPUBindGroupLayout wgpuDeviceCreateBindGroupLayout(WGPUDevice d, WGPUBindGroupLayoutDescriptor const *desc) {
    NEED(d, "device");
    if (!desc) bgn_panic("wgpuDeviceCreateBindGroupLayout: invalid descriptor");
    const char *fn = "wgpuDeviceCreateBindGroupLayout";
    uint32_t n = (uint32_t)desc->entryCount;
    BgnBinding *e = bgn_calloc(n, sizeof *e);
    char *why = atomic_load(&d->lost) ? bgn_format_text("Parent device is lost") : NULL;
    for (uint32_t i = 0; i < n && !why; i++) {
        why = convert_entry(d, &desc->entries[i], &e[i]);
        for (uint32_t k = 0; k < i && !why; k++)
            if (e[k].binding == e[i].binding) why = bgn_format_text("Conflicting binding at index %u", e[i].binding);
    }
    if (!why) {
        Counts c = {0};
        count(&c, e, n);
        why = count_problem(d, &c);
        if (!why) why = mix_problem(&c);
    }
    if (!why) return bgn_layout_make(d, e, n, false, desc->label);
    free(e);
    WGPUBindGroupLayout l = bgn_new(sizeof *l, BGN_BIND_GROUP_LAYOUT, d, desc->label);
    l->obj.error = true;
    bgn_error(d, fn, bgn_label(l), "%s", why);
    free(why);
    return l;
}

/* ---- Pipeline layouts ------------------------------------------------------------------------------------------ */
WGPUPipelineLayout bgn_pipeline_layout_make(WGPUDevice d, const char *fn, WGPUBindGroupLayout const *groups, uint32_t n, uint32_t immediates, WGPUStringView label) {
    WGPUPipelineLayout l = bgn_new(sizeof *l, BGN_PIPELINE_LAYOUT, d, label);
    char *why = NULL;
    Counts c = {0};
    if (atomic_load(&d->lost)) why = bgn_format_text("Parent device is lost");
    else if (n > d->limits.maxBindGroups || n > BGN_MAX_GROUPS) why = bgn_format_text("Bind group layout count %u exceeds device bind group limit %u", n, d->limits.maxBindGroups);
    else if (immediates && !bgn_feature(d, WGPUNativeFeature_Immediates)) why = bgn_format_text("Features IMMEDIATES are required but not enabled on the device");
    else if (immediates > d->limits.maxImmediateSize) why = bgn_format_text("Immediate data has size %u which exceeds device immediate data size limit 0..%u", immediates, d->limits.maxImmediateSize);
    else if (immediates % 4) why = bgn_format_text("Immediate data size %u is not a multiple of 4", immediates);
    for (uint32_t i = 0; i < n && !why; i++) {
        if (!groups[i]) continue;
        if (groups[i]->obj.error) why = bgn_format_text("BindGroupLayout with '%s' label is invalid", bgn_label(groups[i]));
        else if (groups[i]->obj.device != d) why = bgn_format_text("BindGroupLayout with '%s' label belongs to another device", bgn_label(groups[i]));
        else count(&c, groups[i]->e, groups[i]->n);
    }
    if (!why) why = count_problem(d, &c);
    if (!why) {
        l->ngroups = n;
        l->immediates = immediates;
        uint32_t b[3], t[3] = {0}, s[3] = {0};
        for (int k = 0; k < 3; k++) b[k] = immediates ? 1 : 0;
        for (uint32_t i = 0; i < n; i++)
            for (int k = 0; k < 3; k++) {
                l->buf[i][k] = (uint8_t)MIN2(b[k], 255u);
                l->tex[i][k] = (uint8_t)MIN2(t[k], 255u);
                l->smp[i][k] = (uint8_t)MIN2(s[k], 255u);
                if (!groups[i]) continue;
                b[k] += groups[i]->nbuf[k];
                t[k] += groups[i]->ntex[k];
                s[k] += groups[i]->nsmp[k];
            }
        for (int k = 0; k < 3 && !why; k++) {
            /* One more buffer slot carries the sizes of runtime-sized arrays. */
            if (b[k] > BGN_BUFFER_SLOTS || t[k] > BGN_TEXTURE_SLOTS || s[k] > BGN_SAMPLER_SLOTS)
                why = bgn_format_text("The %s stage needs %u buffers, %u textures and %u samplers in total; Metal has room for %u, %u and %u", stage_names[k], b[k], t[k], s[k], BGN_BUFFER_SLOTS, BGN_TEXTURE_SLOTS, BGN_SAMPLER_SLOTS);
            l->sizes_slot[k] = (uint8_t)b[k];
        }
    }
    if (why) {
        l->ngroups = 0;
        l->obj.error = true;
        bgn_error(d, fn, bgn_label(l), "%s", why);
        free(why);
        return l;
    }
    for (uint32_t i = 0; i < n; i++)
        if (groups[i] && groups[i]->n) { bgn_ref(groups[i]); l->groups[i] = groups[i]; } /* an empty layout is a hole, as WebGPU says */
    return l;
}

WGPUPipelineLayout wgpuDeviceCreatePipelineLayout(WGPUDevice d, WGPUPipelineLayoutDescriptor const *desc) {
    NEED(d, "device");
    if (!desc) bgn_panic("wgpuDeviceCreatePipelineLayout: invalid descriptor");
    for (size_t i = 0; i < desc->bindGroupLayoutCount; i++) {
        WGPUBindGroupLayout g = desc->bindGroupLayouts[i];
        if (!g || !g->exclusive) continue;
        WGPUPipelineLayout l = bgn_new(sizeof *l, BGN_PIPELINE_LAYOUT, d, desc->label);
        l->obj.error = true;
        bgn_error(d, "wgpuDeviceCreatePipelineLayout", bgn_label(l), "Bind group layout with '%s' label at index %zu was created by a pipeline with an automatic layout and only works with that pipeline", bgn_label(g), i);
        return l;
    }
    return bgn_pipeline_layout_make(d, "wgpuDeviceCreatePipelineLayout", desc->bindGroupLayouts, (uint32_t)desc->bindGroupLayoutCount, desc->immediateSize, desc->label);
}

void bgn_pipeline_layout_free(WGPUPipelineLayout l) {
    for (uint32_t i = 0; i < l->ngroups; i++) bgn_unref(l->groups[i]);
    free(l);
}

/* ---- Bind groups --------------------------------------------------------------------------------------------------- */
static char *buffer_problem(WGPUDevice d, const BgnBinding *e, WGPUBuffer b, uint64_t offset, uint64_t *size) {
    if (b->obj.device != d) return bgn_format_text("Buffer with '%s' label belongs to another device", bgn_label(b));
    if (b->obj.error || b->obj.destroyed) return bgn_format_text("Buffer with '%s' label %s", bgn_label(b), b->obj.error ? "is invalid" : "has been destroyed");
    bool uniform = e->kind == BGN_KIND_UNIFORM;
    if (!is_buffer(e->kind)) return bgn_format_text("Binding %u has a different type (Buffer) than the one in the layout", e->binding);
    if (!(b->usage & (uniform ? WGPUBufferUsage_Uniform : WGPUBufferUsage_Storage))) return bgn_format_text("Usage flags 0x%llx of Buffer with '%s' label do not contain required usage flags %s", (unsigned long long)b->usage, bgn_label(b), uniform ? "UNIFORM" : "STORAGE");
    uint32_t align = uniform ? d->limits.minUniformBufferOffsetAlignment : d->limits.minStorageBufferOffsetAlignment;
    if (offset % align) return bgn_format_text("Buffer offset %llu does not respect device's requested `%s` limit %u", offset, uniform ? "min_uniform_buffer_offset_alignment" : "min_storage_buffer_offset_alignment", align);
    if (offset > b->size || (*size != WGPU_WHOLE_SIZE && *size > b->size - offset)) return bgn_format_text("The bound range %llu..%llu of Buffer with '%s' label overflows its size (%llu)", offset, *size == WGPU_WHOLE_SIZE ? offset : offset + *size, bgn_label(b), b->size);
    if (*size == WGPU_WHOLE_SIZE) *size = b->size - offset;
    if (!*size) return bgn_format_text("Buffer with '%s' label binding size is zero", bgn_label(b));
    if (!uniform && *size % 4) return bgn_format_text("The effective size %llu of storage binding %u is not a multiple of 4", *size, e->binding);
    uint64_t max = uniform ? d->limits.maxUniformBufferBindingSize : d->limits.maxStorageBufferBindingSize;
    if (*size > max) return bgn_format_text("Buffer binding %u range %llu exceeds `max_*_buffer_binding_size` limit %llu", e->binding, *size, max);
    if (*size < e->min_size) return bgn_format_text("Buffer binding size %llu of Buffer with '%s' label is less than minimum %llu for binding %u", *size, bgn_label(b), e->min_size, e->binding);
    return NULL;
}

static char *sampler_problem(WGPUDevice d, const BgnBinding *e, WGPUSampler s) {
    if (s->obj.device != d) return bgn_format_text("Sampler with '%s' label belongs to another device", bgn_label(s));
    if (s->obj.error) return bgn_format_text("Sampler with '%s' label is invalid", bgn_label(s));
    if (!is_sampler(e->kind)) return bgn_format_text("Binding %u has a different type (Sampler) than the one in the layout", e->binding);
    if (s->comparison != (e->kind == BGN_KIND_COMPARISON_SAMPLER)) return bgn_format_text("Sampler binding %u expects comparison = %d, but was given a sampler with comparison = %d", e->binding, !s->comparison, s->comparison);
    if (e->sample_type && s->filtering) return bgn_format_text("Sampler binding %u expects filtering = 0, but was given a sampler with filtering = 1", e->binding);
    return NULL;
}

static char *view_problem(WGPUDevice d, const BgnBinding *e, WGPUTextureView v) {
    if (v->obj.device != d) return bgn_format_text("TextureView with '%s' label belongs to another device", bgn_label(v));
    if (v->obj.error || v->tex->obj.destroyed) return bgn_format_text("%s with '%s' label %s", v->obj.error ? "TextureView" : "Texture", bgn_label(v->obj.error ? (void *)v : (void *)v->tex), v->obj.error ? "is invalid" : "has been destroyed");
    if (e->kind != BGN_KIND_TEXTURE && e->kind != BGN_KIND_STORAGE_TEXTURE) return bgn_format_text("Binding %u has a different type (TextureView) than the one in the layout", e->binding);
    if (e->view_dim != v->dim) return bgn_format_text("Texture binding %u expects dimension = %u, but was given a view with dimension = %u", e->binding, e->view_dim, (unsigned)v->dim);
    WGPUTextureUsage need = e->kind == BGN_KIND_TEXTURE ? WGPUTextureUsage_TextureBinding : WGPUTextureUsage_StorageBinding;
    if (!(v->usage & need)) return bgn_format_text("Usage flags 0x%llx of TextureView with '%s' label do not contain required usage flags %s", (unsigned long long)v->usage, bgn_label(v), e->kind == BGN_KIND_TEXTURE ? "TEXTURE_BINDING" : "STORAGE_BINDING");
    const BgnFormat *f = bgn_format(v->format);
    if (e->kind == BGN_KIND_STORAGE_TEXTURE) {
        if (v->format != e->format) return bgn_format_text("Storage texture binding %u expects format = %s, but was given a view with format = %s", e->binding, bgn_format_name(e->format), f->name);
        if (v->mips != 1) return bgn_format_text("Storage texture bindings must have a single mip level, but given a view with mip_level_count = %u at binding %u", v->mips, e->binding);
        return NULL;
    }
    if (e->multisampled != (v->tex->samples > 1)) return bgn_format_text("Texture binding %u expects multisampled = %u, but given a view with samples = %u", e->binding, e->multisampled, v->tex->samples);
    if (f->aspects == (ASPECT_DEPTH | ASPECT_STENCIL)) return bgn_format_text("Texture binding %u needs a view of only the depth or only the stencil aspect of %s", e->binding, f->name);
    uint32_t have = f->sample == WGPUTextureSampleType_UnfilterableFloat && bgn_format_flags(d, v->format) & FMT_FILTER ? WGPUTextureSampleType_Float : f->sample;
    bool ok = have == e->sample_type || (e->sample_type == WGPUTextureSampleType_UnfilterableFloat && (have == WGPUTextureSampleType_Float || have == WGPUTextureSampleType_Depth));
    if (!ok) return bgn_format_text("Texture binding %u expects sample type %u, but was given a view with format = %s (sample type %u)", e->binding, e->sample_type, f->name, have);
    return NULL;
}

static uint8_t texture_use(const BgnBinding *e) {
    return e->kind == BGN_KIND_TEXTURE ? USE_SAMPLED : e->access == WGPUStorageTextureAccess_ReadOnly ? USE_STORAGE_READ : e->access == WGPUStorageTextureAccess_WriteOnly ? USE_STORAGE_W : USE_STORAGE_RW;
}

typedef struct { const WGPUBindGroupEntry *in; const WGPUBindGroupEntryExtras *ex; uint32_t nview, nsmp; } Source;

WGPUBindGroup wgpuDeviceCreateBindGroup(WGPUDevice d, WGPUBindGroupDescriptor const *desc) {
    NEED(d, "device");
    if (!desc) bgn_panic("wgpuDeviceCreateBindGroup: invalid descriptor");
    if (!desc->layout) bgn_panic("wgpuDeviceCreateBindGroup: invalid bind group layout");
    const char *fn = "wgpuDeviceCreateBindGroup";
    WGPUBindGroupLayout l = desc->layout;
    char *why = NULL;
    size_t views = 0, bufs = 0, smps = 0;
    Source local[32], *src = l->n <= COUNT_OF(local) ? local : bgn_calloc(l->n, sizeof *src);
    if (atomic_load(&d->lost)) why = bgn_format_text("Parent device is lost");
    else if (l->obj.error) why = bgn_format_text("BindGroupLayout with '%s' label is invalid", bgn_label(l));
    else if (l->obj.device != d) why = bgn_format_text("BindGroupLayout with '%s' label belongs to another device", bgn_label(l));
    else if (desc->entryCount != l->n) why = bgn_format_text("Number of bindings in bind group descriptor (%zu) does not match the number of bindings defined in the bind group layout (%u)", desc->entryCount, l->n);
    if (!why) memset(src, 0, l->n * sizeof *src);
    for (size_t i = 0; i < desc->entryCount && !why; i++) {
        const WGPUBindGroupEntry *in = &desc->entries[i];
        int k = bgn_layout_find(l, in->binding);
        if (k < 0) { why = bgn_format_text("Unable to find a corresponding declaration for the given binding %u", in->binding); break; }
        if (src[k].in) { why = bgn_format_text("Binding %u is used at least twice in the descriptor", in->binding); break; }
        Source *s = &src[k];
        s->in = in;
        s->ex = (const void *)bgn_chain(in->nextInChain, WGPUSType_BindGroupEntryExtras);
        bool plain = in->buffer || in->sampler || in->textureView;
        if (!plain && !s->ex) bgn_panic("%s: invalid bind group entry for binding %u: no resource is set", fn, in->binding);
        s->nview = plain ? in->textureView != NULL : (uint32_t)s->ex->textureViewCount;
        s->nsmp = plain ? in->sampler != NULL : s->nview ? 0 : (uint32_t)s->ex->samplerCount;
        if (plain) s->ex = NULL;
        views += s->nview;
        smps += s->nsmp;
        bufs += in->buffer != NULL;
        const BgnBinding *e = &l->e[k];
        uint32_t given = s->nview + s->nsmp + (in->buffer != NULL);
        if (s->ex && s->ex->bufferCount) why = bgn_format_text("Binding %u: arrays of buffers are not supported", in->binding);
        else if (s->ex && !e->count) why = bgn_format_text("Binding %u is not an array in the layout, but an array was given", in->binding);
        else if (e->count && given > e->count) why = bgn_format_text("Binding %u has %u elements, but the layout has room for %u", in->binding, given, e->count);
        else if (e->count && !given) why = bgn_format_text("Binding %u: binding arrays cannot be empty", in->binding);
        else if (e->count && given < e->count && !bgn_feature(d, WGPUNativeFeature_PartiallyBoundBindingArray)) why = bgn_format_text("Binding %u has %u elements, but the layout expects %u", in->binding, given, e->count);
    }
    /* Everything lives in one block behind the object. */
    size_t nb = 0, nt = 0, ns = 0;
    for (int s = 0; s < 3; s++) { nb += l->nbuf[s]; nt += l->ntex[s]; ns += l->nsmp[s]; }
    size_t need = nb * sizeof(BgnBufBind) + l->n * 8 + l->ndyn * sizeof(BgnDyn) + views * sizeof(BgnTexUse) + bufs * sizeof(BgnBufUse) + (nt + ns + smps) * 8;
    WGPUBindGroup g = bgn_new(sizeof *g + need, BGN_BIND_GROUP, d, desc->label);
    const char *label = bgn_label(g);
    if (!why) {
        uint8_t *m = (uint8_t *)(g + 1);
        for (int s = 0; s < 3; s++) { g->bufs[s] = (void *)m; m += l->nbuf[s] * sizeof(BgnBufBind); }
        g->tex_uses = (void *)m; m += views * sizeof(BgnTexUse);
        g->buf_uses = (void *)m; m += bufs * sizeof(BgnBufUse);
        g->dyn = (void *)m; m += l->ndyn * sizeof(BgnDyn);
        g->sizes = (void *)m; m += l->n * 8;
        for (int s = 0; s < 3; s++) { g->texs[s] = (__unsafe_unretained id<MTLTexture> *)(void *)m; m += l->ntex[s] * 8; }
        for (int s = 0; s < 3; s++) { g->smps[s] = (__unsafe_unretained id<MTLSamplerState> *)(void *)m; m += l->nsmp[s] * 8; }
        g->smp_uses = (void *)m;
        g->layout = l;
        bgn_ref(l);
    }
    uint32_t ib[3] = {0}, it[3] = {0}, is[3] = {0};
    for (uint32_t k = 0; k < l->n && !why; k++) {
        const BgnBinding *e = &l->e[k];
        const WGPUBindGroupEntry *in = src[k].in;
        id<MTLBuffer> table = nil;
        BgnBufBind bind = {.dyn = BGN_NONE};
        if (in->buffer) {
            WGPUBuffer b = in->buffer;
            uint64_t size = in->size;
            if (!size) bgn_panic("%s: invalid size for buffer binding %u", fn, in->binding);
            if ((why = buffer_problem(d, e, b, in->offset, &size))) break;
            os_unfair_lock_lock(&d->life); /* another thread may be destroying the buffer */
            id<MTLBuffer> mtl = b->mtl;
            os_unfair_lock_unlock(&d->life);
            if (!mtl) { why = bgn_format_text("Buffer with '%s' label has been destroyed", bgn_label(b)); break; }
            bgn_ref(b);
            g->buf_uses[g->nbuf_uses++] = (BgnBufUse){b, e->kind == BGN_KIND_UNIFORM ? USE_UNIFORM : e->kind == BGN_KIND_STORAGE_READ ? USE_STORAGE_READ : USE_STORAGE_RW};
            g->sizes[k] = size;
            bind = (BgnBufBind){mtl, in->offset, e->dynamic ? e->dyn_index : BGN_NONE};
            if (e->dynamic) g->dyn[e->dyn_index] = (BgnDyn){b->size - in->offset - size, e->binding, e->kind == BGN_KIND_UNIFORM ? d->limits.minUniformBufferOffsetAlignment : d->limits.minStorageBufferOffsetAlignment};
            if (e->kind == BGN_KIND_STORAGE_READ_WRITE) {
                g->writes = true;
                g->writes_indirect |= (b->usage & WGPUBufferUsage_Indirect) != 0;
            }
        }
        if (e->count) {
            table = [d->mtl newBufferWithLength:(NSUInteger)e->count * 8 options:MTLResourceStorageModeShared];
            if (!table) { why = bgn_format_text("Not enough memory left for binding array %u", e->binding); break; }
            if (!g->arrays) g->arrays = [NSMutableArray new];
            [g->arrays addObject:table];
            g->has_arrays = true;
            bind.mtl = table;
        }
        MTLResourceID *ids = table.contents;
        __unsafe_unretained id<MTLTexture> tex = nil;
        for (uint32_t i = 0; i < src[k].nview && !why; i++) {
            WGPUTextureView v = src[k].ex ? src[k].ex->textureViews[i] : in->textureView;
            if ((why = view_problem(d, e, v))) break;
            bgn_ref(v);
            uint8_t use = texture_use(e);
            g->tex_uses[g->ntex_uses++] = (BgnTexUse){v, use};
            g->writes |= (use & USE_WRITES) != 0;
            tex = v->mtl;
            if (ids) ids[i] = tex.gpuResourceID;
        }
        __unsafe_unretained id<MTLSamplerState> smp = nil;
        for (uint32_t i = 0; i < src[k].nsmp && !why; i++) {
            WGPUSampler s = src[k].ex ? src[k].ex->samplers[i] : in->sampler;
            if ((why = sampler_problem(d, e, s))) break;
            bgn_ref(s);
            g->smp_uses[g->nsmp_uses++] = s;
            smp = s->mtl;
            if (ids) ids[i] = smp.gpuResourceID;
        }
        for (int s = 0; s < 3; s++) {
            if (!(e->vis & stage_bits[s])) continue;
            if (is_buffer(e->kind) || e->count) g->bufs[s][ib[s]++] = bind;
            else if (is_sampler(e->kind)) g->smps[s][is[s]++] = smp;
            else g->texs[s][it[s]++] = tex;
        }
    }
    if (src != local) free(src);
    if (why) {
        g->obj.error = true;
        bgn_error(d, fn, label, "%s", why);
        free(why);
    }
    return g;
}

void bgn_bind_group_free(WGPUBindGroup g) {
    for (uint32_t i = 0; i < g->ntex_uses; i++) bgn_unref(g->tex_uses[i].view);
    for (uint32_t i = 0; i < g->nbuf_uses; i++) bgn_unref(g->buf_uses[i].buffer);
    for (uint32_t i = 0; i < g->nsmp_uses; i++) bgn_unref(g->smp_uses[i]);
    g->arrays = nil;
    bgn_unref(g->layout);
    free(g);
}
