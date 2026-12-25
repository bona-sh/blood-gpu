/* Shader modules and pipelines: talks to the shader compiler through bgn_shader.h. */
#include "bgn_internal.h"
#include "bgn_shader_stack.h"

static pthread_key_t leave_key;
static void leave_compiler(void *p) { (void)p; blood_thread_leave(); }
static void make_leave_key(void) { if (pthread_key_create(&leave_key, leave_compiler)) bgn_panic("out of thread keys"); }

static void enter_compiler(void) {
    static _Thread_local bool entered;
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    if (entered) return;
    pthread_once(&once, make_leave_key);
    if (blood_thread_enter() < 0) bgn_panic("the shader compiler could not attach to this thread");
    pthread_setspecific(leave_key, &leave_key); /* leaves when the thread ends */
    entered = true;
}

static char *result_text(uint64_t h) {
    uint64_t n = bgn_result_text_len(h);
    char *t = bgn_calloc(n + 1, 1);
    bgn_result_text_copy(h, (uint8_t *)t, n);
    return t;
}

/* ---- Shader modules ------------------------------------------------------------------------------------ */
static bool read_reflection(WGPUShaderModule m) {
    uint64_t n = bgn_result_words_len(m->handle);
    if (n < BGN_REFLECT_HEADER_WORDS) return false;
    uint32_t *w = m->words = bgn_calloc(n, 4);
    bgn_result_words_copy(m->handle, w, n);
    if (w[0] != BGN_REFLECT_VERSION) return false;
    uint64_t at = BGN_REFLECT_HEADER_WORDS;
#define TAKE(field, type, count) m->field = (const type *)(w + at); at += (uint64_t)(count) * sizeof(type) / 4
    TAKE(entries, BgnEntry, w[1]);
    TAKE(globals, BgnGlobal, w[2]);
    TAKE(overrides, BgnOverride, w[3]);
    TAKE(ios, BgnIo, w[4]);
    TAKE(uses, uint32_t, w[5]);
    TAKE(pairs, BgnPair, w[7]);
    m->npairs = w[7];
#undef TAKE
    m->strings = (const char *)(w + at);
    m->nentries = w[1];
    m->nglobals = w[2];
    m->noverrides = w[3];
    return at + (w[6] + 3) / 4 <= n;
}

/* Puts "#define NAME VALUE" lines behind the #version line. */
static char *glsl_with_defines(const WGPUShaderSourceGLSL *g, size_t *len) {
    size_t n = bgn_sv_len(g->code), total = n + 2;
    for (uint32_t i = 0; i < g->defineCount; i++) total += bgn_sv_len(g->defines[i].name) + bgn_sv_len(g->defines[i].value) + 12;
    char *out = bgn_calloc(total, 1);
    const char *code = g->code.data, *v = n ? memmem(code, n, "#version", 8) : NULL;
    size_t head = 0;
    if (v) {
        const char *e = memchr(v, '\n', n - (size_t)(v - code));
        head = e ? (size_t)(e - code) + 1 : n;
    }
    size_t at = head;
    memcpy(out, code, head);
    if (head && out[head - 1] != '\n') out[at++] = '\n';
    for (uint32_t i = 0; i < g->defineCount; i++) {
        WGPUStringView a = g->defines[i].name, b = g->defines[i].value;
        memcpy(out + at, "#define ", 8); at += 8;
        memcpy(out + at, a.data, bgn_sv_len(a)); at += bgn_sv_len(a);
        out[at++] = ' ';
        if (bgn_sv_len(b)) memcpy(out + at, b.data, bgn_sv_len(b));
        at += bgn_sv_len(b);
        out[at++] = '\n';
    }
    memcpy(out + at, code + head, n - head);
    *len = at + n - head;
    return out;
}

/* The capabilities wgpu 29 gives naga for a device, see features_to_naga_capabilities in wgpu-naga-bridge. The last
 * three don't depend on a feature: every Metal device here has them. */
static uint64_t capabilities(WGPUDevice d) {
    static const struct { uint32_t feature; uint64_t bits; } map[] = {
        {WGPUNativeFeature_Immediates, BGN_CAP_IMMEDIATES},
        {WGPUFeatureName_PrimitiveIndex, BGN_CAP_PRIMITIVE_INDEX},
        {WGPUNativeFeature_TextureBindingArray, BGN_CAP_TEXTURE_BINDING_ARRAY},
        {WGPUNativeFeature_BufferBindingArray, BGN_CAP_BUFFER_BINDING_ARRAY},
        {WGPUFeatureName_ClipDistances, BGN_CAP_CLIP_DISTANCE},
        {WGPUNativeFeature_TextureFormat16bitNorm, BGN_CAP_STORAGE_16BIT_NORM},
        {WGPUNativeFeature_Multiview, BGN_CAP_MULTIVIEW},
        {WGPUFeatureName_DualSourceBlending, BGN_CAP_DUAL_SOURCE_BLENDING},
        {WGPUNativeFeature_ShaderInt64, BGN_CAP_INT64},
        {WGPUNativeFeature_Subgroup, BGN_CAP_SUBGROUP},
        {WGPUNativeFeature_SubgroupVertex, BGN_CAP_SUBGROUP | BGN_CAP_SUBGROUP_VERTEX},
        {WGPUNativeFeature_SubgroupBarrier, BGN_CAP_SUBGROUP_BARRIER},
        {WGPUNativeFeature_ShaderInt64AtomicMinMax, BGN_CAP_INT64_ATOMIC_MIN_MAX},
        {WGPUNativeFeature_ShaderFloat32Atomic, BGN_CAP_FLOAT32_ATOMIC},
        {WGPUNativeFeature_TextureAtomic, BGN_CAP_TEXTURE_ATOMIC},
        {WGPUNativeFeature_TextureInt64Atomic, BGN_CAP_TEXTURE_INT64_ATOMIC},
        {WGPUFeatureName_ShaderF16, BGN_CAP_FLOAT16},
        {WGPUNativeFeature_ShaderBarycentrics, BGN_CAP_BARYCENTRICS},
        {WGPUNativeFeature_SampledTextureAndStorageBufferArrayNonUniformIndexing, BGN_CAP_NON_UNIFORM_TEXTURE_ARRAY | BGN_CAP_NON_UNIFORM_STORAGE_BUFFER_ARRAY},
        {WGPUNativeFeature_StorageTextureArrayNonUniformIndexing, BGN_CAP_NON_UNIFORM_STORAGE_TEXTURE_ARRAY},
        {WGPUNativeFeature_MemoryDecorationCoherent, BGN_CAP_MEMORY_COHERENT},
        {WGPUNativeFeature_MemoryDecorationVolatile, BGN_CAP_MEMORY_VOLATILE},
    };
    uint64_t caps = BGN_CAP_MULTISAMPLED_SHADING | BGN_CAP_CUBE_ARRAY | BGN_CAP_FLOAT16_IN_FLOAT32;
    for (size_t i = 0; i < sizeof map / sizeof *map; i++) if (bgn_feature(d, map[i].feature)) caps |= map[i].bits;
    if (bgn_feature(d, WGPUNativeFeature_StorageResourceBindingArray)) {
        if (caps & BGN_CAP_TEXTURE_BINDING_ARRAY) caps |= BGN_CAP_STORAGE_TEXTURE_BINDING_ARRAY;
        if (caps & BGN_CAP_BUFFER_BINDING_ARRAY) caps |= BGN_CAP_STORAGE_BUFFER_BINDING_ARRAY;
    }
    return caps;
}

static WGPUShaderModule module_new(WGPUDevice d, const char *fn, const WGPUShaderModuleDescriptor *desc, uint32_t checks) {
    if (!desc) bgn_panic("%s: invalid descriptor", fn);
    const WGPUShaderSourceWGSL *wgsl = (const void *)bgn_chain(desc->nextInChain, WGPUSType_ShaderSourceWGSL);
    const WGPUShaderSourceSPIRV *spirv = (const void *)bgn_chain(desc->nextInChain, WGPUSType_ShaderSourceSPIRV);
    const WGPUShaderSourceGLSL *glsl = (const void *)bgn_chain(desc->nextInChain, WGPUSType_ShaderSourceGLSL);
    if (!wgsl && !spirv && !glsl) bgn_panic("%s: shader source chain is missing", fn);
    WGPUShaderModule m = bgn_new(sizeof *m, BGN_SHADER_MODULE, d, desc->label);
    m->checks = checks;
    m->obj.error = true;
    if (!bgn_alive(d, fn, bgn_label(m))) return m;
    enter_compiler();
    uint64_t caps = capabilities(d);
    if (spirv) m->handle = bgn_module_create_deep(BGN_SRC_SPIRV, 0, caps, (const uint8_t *)spirv->code, (size_t)spirv->codeSize * 4);
    else if (wgsl) m->handle = bgn_module_create_deep(BGN_SRC_WGSL, 0, caps, (const uint8_t *)(wgsl->code.data ? wgsl->code.data : ""), bgn_sv_len(wgsl->code));
    else {
        uint32_t stage = glsl->stage == WGPUShaderStage_Vertex ? BGN_STAGE_VERTEX : glsl->stage == WGPUShaderStage_Fragment ? BGN_STAGE_FRAGMENT : BGN_STAGE_COMPUTE;
        if (glsl->stage != WGPUShaderStage_Vertex && glsl->stage != WGPUShaderStage_Fragment && glsl->stage != WGPUShaderStage_Compute) bgn_panic("%s: invalid shader stage: 0x%llx", fn, (unsigned long long)glsl->stage);
        size_t n = 0;
        char *src = glsl_with_defines(glsl, &n);
        m->handle = bgn_module_create_deep(BGN_SRC_GLSL, stage, caps, (const uint8_t *)src, n);
        free(src);
    }
    if (!bgn_result_ok(m->handle)) {
        char *t = result_text(m->handle);
        static const char parsing[] = "Shader parsing error: ";
        if (!strncmp(t, parsing, sizeof parsing - 1)) bgn_error(d, fn, bgn_label(m), "\nShader '%s' parsing error: %s", bgn_label(m), t + sizeof parsing - 1);
        else bgn_error(d, fn, bgn_label(m), "\n%s", t);
        free(t);
        return m;
    }
    if (!read_reflection(m)) {
        bgn_error(d, fn, bgn_label(m), "The shader compiler returned reflection data this library does not understand");
        return m;
    }
    for (uint32_t i = 0; i < m->nglobals; i++) {
        const BgnGlobal *g = &m->globals[i];
        if (g->kind == BGN_KIND_IMMEDIATES || g->group < d->limits.maxBindGroups) continue;
        bgn_error(d, fn, bgn_label(m), "Shader global at group %u, binding %u uses a group index that exceeds the max_bind_groups limit of %u", g->group, g->binding, d->limits.maxBindGroups);
        return m;
    }
    m->obj.error = false;
    return m;
}

/* WGSL says workgroup memory starts at zero. The official library leaves out the code for it, and on an M1 its shaders
 * do read what the last ones left there. It isn't one of the checks a trusted module can turn off. */
WGPUShaderModule wgpuDeviceCreateShaderModule(WGPUDevice d, WGPUShaderModuleDescriptor const *desc) {
    NEED(d, "device");
    return module_new(d, "wgpuDeviceCreateShaderModule", desc, BGN_TRANSLATE_BOUNDS_CHECKS | BGN_TRANSLATE_LOOP_BOUNDS | BGN_TRANSLATE_ZERO_WORKGROUP);
}

WGPUShaderModule wgpuDeviceCreateShaderModuleTrusted(WGPUDevice d, WGPUShaderModuleDescriptor const *desc, WGPUShaderRuntimeChecks checks) {
    NEED(d, "device");
    uint32_t c = BGN_TRANSLATE_ZERO_WORKGROUP;
    c |= (checks & WGPUShaderRuntimeChecks_BoundsChecks ? BGN_TRANSLATE_BOUNDS_CHECKS : 0) | (checks & WGPUShaderRuntimeChecks_ForceLoopBounding ? BGN_TRANSLATE_LOOP_BOUNDS : 0);
    return module_new(d, "wgpuDeviceCreateShaderModuleTrusted", desc, c);
}

/* Unchecked SPIR-V passthrough only exists on Vulkan; the official library refuses it here too. */
WGPUShaderModule wgpuDeviceCreateShaderModuleSpirV(WGPUDevice d, WGPUShaderModuleDescriptorSpirV const *desc) {
    NEED(d, "device");
    if (!desc) bgn_panic("wgpuDeviceCreateShaderModuleSpirV: invalid descriptor");
    WGPUShaderModule m = bgn_new(sizeof *m, BGN_SHADER_MODULE, d, desc->label);
    m->obj.error = true;
    bgn_error(d, "wgpuDeviceCreateShaderModuleSpirV", bgn_label(m), "Features PASSTHROUGH_SHADERS are required but not enabled on the device");
    return m;
}

void bgn_shader_module_free(WGPUShaderModule m) {
    if (m->handle) { enter_compiler(); bgn_result_release(m->handle); }
    free(m->words);
    free(m);
}

/* ---- One stage of a pipeline ------------------------------------------------------------------------------ */
typedef struct {
    WGPUShaderModule m;
    WGPUStringView name;
    size_t nconst;
    const WGPUConstantEntry *consts;
    uint32_t stage;
    const BgnEntry *e;
} Stage;
static const char *const stage_names[3] = {"VERTEX", "FRAGMENT", "COMPUTE"};
static const WGPUShaderStage stage_bits[3] = {WGPUShaderStage_Vertex, WGPUShaderStage_Fragment, WGPUShaderStage_Compute};

static char *find_entry(WGPUDevice d, Stage *s) {
    WGPUShaderModule m = s->m;
    if (!m) bgn_panic("invalid shader module for the %s stage", stage_names[s->stage]);
    if (m->obj.error) return bgn_format_text("ShaderModule with '%s' label is invalid", bgn_label(m));
    if (m->obj.device != d) return bgn_format_text("ShaderModule with '%s' label belongs to another device", bgn_label(m));
    size_t n = bgn_sv_len(s->name);
    uint32_t found = 0;
    for (uint32_t i = 0; i < m->nentries; i++) {
        const BgnEntry *e = &m->entries[i];
        if (e->stage != s->stage) continue;
        if (s->name.data) {
            if (e->name_len == n && !memcmp(m->strings + e->name_off, s->name.data, n)) { s->e = e; return NULL; }
        } else { s->e = e; found++; }
    }
    if (s->name.data) return bgn_format_text("Error matching %s shader requirements against the pipeline: Unable to find entry point '%.*s'", stage_names[s->stage], (int)n, s->name.data);
    if (found == 1) return NULL;
    return bgn_format_text("Error matching %s shader requirements against the pipeline: Unable to select an entry point: %s", stage_names[s->stage], found ? "multiple entry points were found in the provided shader module, but no entry point was specified" : "no entry point was found in the provided shader module");
}

static bool is_buffer(uint32_t k) { return k <= BGN_KIND_STORAGE_READ_WRITE; }
static bool is_sampler(uint32_t k) { return k == BGN_KIND_SAMPLER || k == BGN_KIND_COMPARISON_SAMPLER; }

/* Adds what one entry point uses to the bind groups of an automatic layout. */
typedef struct { BgnBinding *e; uint32_t n, cap; } Derived;
static char *derive(WGPUDevice d, const Stage *s, Derived *groups, uint32_t *ngroups, uint32_t *immediates) {
    WGPUShaderModule m = s->m;
    for (uint32_t u = 0; u < s->e->use_count; u++) {
        const BgnGlobal *g = &m->globals[m->uses[s->e->first_use + u]];
        if (g->kind == BGN_KIND_IMMEDIATES) { *immediates = MAX2(*immediates, ALIGN_UP(g->min_size, 4)); continue; }
        if (g->group >= MIN2(d->limits.maxBindGroups, BGN_MAX_GROUPS)) return bgn_format_text("Shader global at group %u, binding %u is not available in the pipeline layout: the device has %u bind groups", g->group, g->binding, d->limits.maxBindGroups);
        if (g->kind == BGN_KIND_ACCELERATION_STRUCTURE) return bgn_format_text("Shader global at group %u, binding %u: acceleration structures cannot be bound through this API", g->group, g->binding);
        if (g->array_count) return bgn_format_text("Shader global at group %u, binding %u: binding arrays need an explicit pipeline layout", g->group, g->binding);
        BgnBinding b;
        memset(&b, 0, sizeof b);
        b.binding = g->binding;
        b.kind = g->kind;
        b.vis = stage_bits[s->stage];
        if (is_buffer(g->kind)) b.min_size = g->min_size;
        else if (g->kind == BGN_KIND_TEXTURE) {
            b.multisampled = g->multisampled;
            b.view_dim = g->view_dimension;
            b.sample_type = g->sample_type != WGPUTextureSampleType_Float ? g->sample_type : g->flags & BGN_GLOBAL_SAMPLED_WITH_FILTERING ? WGPUTextureSampleType_Float : WGPUTextureSampleType_UnfilterableFloat;
        } else if (g->kind == BGN_KIND_STORAGE_TEXTURE) {
            b.view_dim = g->view_dimension;
            b.format = g->storage_format;
            b.access = g->storage_access;
            char *why = bgn_storage_problem(d, &b);
            if (why) return why;
        }
        Derived *x = &groups[g->group];
        *ngroups = MAX2(*ngroups, g->group + 1);
        BgnBinding *have = NULL;
        for (uint32_t i = 0; i < x->n; i++)
            if (x->e[i].binding == g->binding) have = &x->e[i];
        if (!have) { BGN_GROW(x->e, x->n, x->cap); memcpy(&x->e[x->n++], &b, sizeof b); continue; }
        if (have->kind != b.kind || have->view_dim != b.view_dim || have->multisampled != b.multisampled || have->format != b.format || have->access != b.access)
            return bgn_format_text("Shader global at group %u, binding %u: derived bind group layout type is not consistent between stages", g->group, g->binding);
        if (have->sample_type != b.sample_type) {
            bool floats = have->sample_type <= WGPUTextureSampleType_UnfilterableFloat && b.sample_type <= WGPUTextureSampleType_UnfilterableFloat;
            if (!floats) return bgn_format_text("Shader global at group %u, binding %u: derived bind group layout type is not consistent between stages", g->group, g->binding);
            have->sample_type = WGPUTextureSampleType_Float;
        }
        have->vis |= b.vis;
        have->min_size = MAX2(have->min_size, b.min_size);
    }
    return NULL;
}

static WGPUPipelineLayout derive_layout(WGPUDevice d, const char *fn, Stage *stages, uint32_t n, char **why) {
    Derived groups[BGN_MAX_GROUPS] = {0};
    uint32_t ngroups = 0, immediates = 0;
    for (uint32_t i = 0; i < n && !*why; i++) *why = derive(d, &stages[i], groups, &ngroups, &immediates);
    if (*why) {
        for (uint32_t i = 0; i < BGN_MAX_GROUPS; i++) free(groups[i].e);
        return NULL;
    }
    WGPUBindGroupLayout l[BGN_MAX_GROUPS] = {0};
    for (uint32_t i = 0; i < ngroups; i++) {
        if (!groups[i].n) continue;
        l[i] = bgn_layout_make(d, groups[i].e, groups[i].n, true, (WGPUStringView){0});
        for (uint32_t j = 0; j < i; j++) /* equal groups of one pipeline are interchangeable */
            if (l[j] && l[j]->n == l[i]->n && !memcmp(l[j]->e, l[i]->e, l[i]->n * sizeof *l[i]->e)) {
                bgn_unref(l[i]);
                bgn_ref(l[j]);
                l[i] = l[j];
                break;
            }
    }
    WGPUPipelineLayout p = bgn_pipeline_layout_make(d, fn, l, ngroups, immediates, (WGPUStringView){0});
    for (uint32_t i = 0; i < ngroups; i++) bgn_unref(l[i]);
    return p;
}

/* Checks an entry point's globals against the layout and collects sizes to check at draw time. */
static char *match_layout(const Stage *s, WGPUPipelineLayout l, bool given, BgnLateSize **late, uint32_t *nlate) {
    WGPUShaderModule m = s->m;
#define BAD(...) do { char *t_ = bgn_format_text(__VA_ARGS__); char *o_ = bgn_format_text("Error matching %s shader requirements against the pipeline: Shader global at group %u, binding %u is not available in the pipeline layout: %s", stage_names[s->stage], g->group, g->binding, t_); free(t_); return o_; } while (0)
    for (uint32_t u = 0; u < s->e->use_count; u++) {
        const BgnGlobal *g = &m->globals[m->uses[s->e->first_use + u]];
        if (g->kind == BGN_KIND_IMMEDIATES) {
            if (ALIGN_UP(g->min_size, 4) > l->immediates) return bgn_format_text("The %s shader uses %u bytes of immediate data, but the pipeline layout has room for %u", stage_names[s->stage], g->min_size, l->immediates);
            continue;
        }
        WGPUBindGroupLayout gl = g->group < l->ngroups ? l->groups[g->group] : NULL;
        int k = gl ? bgn_layout_find(gl, g->binding) : -1;
        if (k < 0) BAD("Binding is missing from the pipeline layout");
        const BgnBinding *e = &gl->e[k];
        if (!(e->vis & stage_bits[s->stage])) BAD("Visibility flags don't include the shader stage");
        if (is_buffer(g->kind) != is_buffer(e->kind) || is_sampler(g->kind) != is_sampler(e->kind) || (!is_buffer(g->kind) && !is_sampler(g->kind) && g->kind != e->kind)) BAD("Type on the shader side does not match the pipeline binding");
        if (g->array_count ? !e->count || (g->array_count != 0xffffffffu && g->array_count > e->count) : e->count != 0) BAD("The shader has %u array elements where the layout has %u", g->array_count, e->count);
        if (is_buffer(g->kind)) {
            if (g->kind != e->kind) BAD("Storage class doesn't match the shader");
            if (e->min_size && e->min_size < g->min_size) BAD("Buffer structure size %u, added to one element of an unbound array, if it's the last field, ended up greater than the given `min_binding_size`, which is %llu", g->min_size, e->min_size);
            if (!e->min_size) {
                uint32_t i = 0;
                while (i < *nlate && !((*late)[i].group == g->group && (*late)[i].entry == k)) i++;
                if (i == *nlate) {
                    *late = bgn_realloc(*late, (*nlate + 1) * sizeof **late);
                    (*late)[(*nlate)++] = (BgnLateSize){(uint16_t)g->group, (uint16_t)k, 0};
                }
                (*late)[i].size = MAX2((*late)[i].size, g->min_size);
            }
        } else if (is_sampler(g->kind)) {
            if (g->kind != e->kind) BAD("Comparison flag doesn't match the shader");
        } else if (g->kind == BGN_KIND_TEXTURE) {
            if (g->view_dimension != e->view_dim) BAD("View dimension %u doesn't match the binding's %u", g->view_dimension, e->view_dim);
            bool a = g->sample_type == WGPUTextureSampleType_Float || g->sample_type == WGPUTextureSampleType_UnfilterableFloat, b = e->sample_type == WGPUTextureSampleType_Float || e->sample_type == WGPUTextureSampleType_UnfilterableFloat;
            if (g->multisampled != e->multisampled || (a != b) || (!a && g->sample_type != e->sample_type)) BAD("Texture class of the binding (sample type %u, multisampled %u) doesn't match the shader (%u, %u)", e->sample_type, e->multisampled, g->sample_type, g->multisampled);
        } else {
            if (g->view_dimension != e->view_dim) BAD("View dimension %u doesn't match the binding's %u", g->view_dimension, e->view_dim);
            if (g->storage_format != e->format || (g->storage_access != e->access && !(g->storage_access == WGPUStorageTextureAccess_WriteOnly && e->access == WGPUStorageTextureAccess_ReadWrite))) BAD("Texture class of the binding (format %s, access %u) doesn't match the shader (%s, %u)", bgn_format_name(e->format), e->access, bgn_format_name(g->storage_format), g->storage_access);
        }
    }
    if (given)
        for (uint32_t i = 0; i < m->npairs; i++) {
            if (m->pairs[i].entry != (uint32_t)(s->e - m->entries)) continue;
            const BgnGlobal *g = &m->globals[m->pairs[i].texture], *o = &m->globals[m->pairs[i].sampler];
            const BgnBinding *e = &l->groups[g->group]->e[bgn_layout_find(l->groups[g->group], g->binding)], *x = &l->groups[o->group]->e[bgn_layout_find(l->groups[o->group], o->binding)];
            if (x->kind != BGN_KIND_SAMPLER || x->sample_type) continue; /* doesn't filter */
            if (e->sample_type == WGPUTextureSampleType_UnfilterableFloat) BAD("Non-filterable float textures can't be sampled with a filtering sampler");
            if (e->sample_type == WGPUTextureSampleType_Sint || e->sample_type == WGPUTextureSampleType_Uint) BAD("Integer textures can't be sampled with a filtering sampler");
        }
#undef BAD
    return NULL;
}

/* First Metal slot a binding has in this stage; the layout counts the same way (binding.m). */
static uint32_t slot_of(WGPUPipelineLayout l, const BgnGlobal *g, uint32_t k, uint32_t stage) {
    WGPUBindGroupLayout gl = l->groups[g->group];
    bool buf = is_buffer(gl->e[k].kind) || gl->e[k].count, smp = !buf && is_sampler(gl->e[k].kind);
    uint32_t n = buf ? l->buf[g->group][stage] : smp ? l->smp[g->group][stage] : l->tex[g->group][stage];
    for (uint32_t i = 0; i < k; i++) {
        const BgnBinding *e = &gl->e[i];
        if (!(e->vis & stage_bits[stage])) continue;
        bool b = is_buffer(e->kind) || e->count, s = !b && is_sampler(e->kind);
        n += b == buf && s == smp;
    }
    return n;
}

/* Adds the vertex buffers to a translation request. The shader reads them itself, as with the official library: a
 * vertex index outside the buffer gives zeros, and values are converted by the same arithmetic. */
static uint32_t put_vertex_buffers(uint32_t *req, const WGPUVertexState *v, const WGPURenderPipeline p) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < p->nvb; i++) {
        const WGPUVertexBufferLayout *b = &v->buffers[i];
        if (!b->attributeCount) continue;
        req[n++] = 30 - i;
        req[n++] = (uint32_t)(b->arrayStride ? b->arrayStride : p->vb[i].last_end);
        req[n++] = !b->arrayStride ? 0 : p->vb[i].instance ? 2 : 1;
        req[n++] = (uint32_t)b->attributeCount;
        for (size_t k = 0; k < b->attributeCount; k++) {
            req[n++] = b->attributes[k].shaderLocation;
            req[n++] = (uint32_t)b->attributes[k].offset;
            req[n++] = b->attributes[k].format;
        }
    }
    return n;
}

static id<MTLFunction> translate(WGPUDevice d, const Stage *s, WGPUPipelineLayout l, uint32_t flags, uint32_t free_from, const WGPUVertexState *v, const WGPURenderPipeline p, BgnStageInfo *info, char **why) {
    WGPUShaderModule m = s->m;
    size_t text = 0;
    for (size_t i = 0; i < s->nconst; i++) text += bgn_sv_len(s->consts[i].key);
    uint32_t *req = bgn_calloc(7 + (size_t)s->e->use_count * 7 + s->nconst * 4 + BGN_MAX_VBUFS * 4 + BGN_MAX_ATTRS * 3, 4);
    char *strings = bgn_calloc(text + 1, 1);
    uint32_t n = 7, bindings = 0;
    for (uint32_t u = 0; u < s->e->use_count; u++) {
        const BgnGlobal *g = &m->globals[m->uses[s->e->first_use + u]];
        if (g->kind == BGN_KIND_IMMEDIATES) continue;
        uint32_t k = (uint32_t)bgn_layout_find(l->groups[g->group], g->binding);
        const BgnBinding *e = &l->groups[g->group]->e[k];
        uint32_t slot = slot_of(l, g, k, s->stage);
        bool buf = is_buffer(e->kind) || e->count, smp = !buf && is_sampler(e->kind);
        uint32_t *w = &req[n];
        w[0] = g->group;
        w[1] = g->binding;
        w[2] = buf ? slot : BGN_NONE;
        w[3] = !buf && !smp ? slot : BGN_NONE;
        w[4] = smp ? slot : BGN_NONE;
        w[5] = e->kind == BGN_KIND_STORAGE_READ_WRITE || (e->kind == BGN_KIND_STORAGE_TEXTURE && e->access != WGPUStorageTextureAccess_ReadOnly);
        w[6] = e->count;
        n += 7;
        bindings++;
    }
    for (size_t i = 0, at = 0; i < s->nconst; i++, n += 4) {
        size_t len = bgn_sv_len(s->consts[i].key);
        uint64_t bits;
        if (len) memcpy(strings + at, s->consts[i].key.data, len);
        memcpy(&bits, &s->consts[i].value, 8);
        req[n] = (uint32_t)at;
        req[n + 1] = (uint32_t)len;
        req[n + 2] = (uint32_t)bits;
        req[n + 3] = (uint32_t)(bits >> 32);
        at += len;
    }
    if (p && p->vb_used) {
        flags |= BGN_TRANSLATE_VERTEX_PULLING;
        n += put_vertex_buffers(req + n, v, p);
    }
    uint32_t sizes = l->sizes_slot[s->stage];
    req[0] = s->stage;
    req[1] = flags | m->checks;
    req[2] = 3 << 8 | 2; /* Metal 3.2 */
    req[3] = sizes < free_from ? sizes : BGN_NONE;
    req[4] = l->immediates ? 0 : BGN_NONE;
    req[5] = bindings;
    req[6] = (uint32_t)s->nconst;
    enter_compiler();
    uint64_t h = bgn_translate_deep(m->handle, (const uint8_t *)m->strings + s->e->name_off, s->e->name_len, req, n, (const uint8_t *)strings, text);
    free(req);
    free(strings);
    char *src = result_text(h);
    if (!bgn_result_ok(h)) {
        *why = bgn_format_text("Error in the %s shader: %s", stage_names[s->stage], src);
        free(src);
        bgn_result_release(h);
        return nil;
    }
    uint64_t nw = bgn_result_words_len(h);
    uint32_t *w = bgn_calloc(MAX2(nw, 8), 4);
    bgn_result_words_copy(h, w, nw);
    bgn_result_release(h);
    uint32_t z = w[4], t = w[5];
    info->sizes_slot = (uint8_t)sizes;
    info->uses_immediates = w[6] & BGN_OUT_USES_IMMEDIATES;
    memcpy(info->wg, w + 1, 12);
    id<MTLFunction> f = nil;
    if (z > BGN_BUFFER_SLOTS || t > COUNT_OF(info->tg_sizes) || (z && sizes >= free_from)) {
        *why = bgn_format_text("The %s shader needs more Metal buffer or threadgroup memory slots than there are (%u size entries, %u workgroup variables)", stage_names[s->stage], z, t);
    } else @autoreleasepool {
        info->nsizes = z;
        for (uint32_t i = 0; i < z; i++) {
            uint32_t group = w[8 + i * 2], binding = w[9 + i * 2];
            if (group == BGN_NONE) { info->sizes[i] = (BgnSizeRef){BGN_NO_GROUP, 0}; continue; }
            if (group == BGN_NONE - 1) { info->sizes[i] = (BgnSizeRef){BGN_VERTEX_BUFFER, (uint16_t)(30 - binding)}; continue; }
            int k = group < l->ngroups && l->groups[group] ? bgn_layout_find(l->groups[group], binding) : -1;
            if (k < 0) bgn_panic("the shader compiler asked for the size of an unknown binding (%u, %u)", group, binding);
            info->sizes[i] = (BgnSizeRef){(uint16_t)group, (uint16_t)k};
        }
        info->ntg = t;
        memcpy(info->tg_sizes, w + 8 + z * 2, t * 4);
        NSString *name = [[NSString alloc] initWithBytes:w + 8 + z * 2 + t length:w[0] encoding:NSUTF8StringEncoding];
        NSString *code = [NSString stringWithUTF8String:src];
        os_unfair_lock_lock(&d->cache_lock);
        id<MTLLibrary> lib = d->libraries[code];
        os_unfair_lock_unlock(&d->cache_lock);
        if (!lib) {
            MTLCompileOptions *o = [MTLCompileOptions new];
            o.languageVersion = MTLLanguageVersion3_2;
            o.preserveInvariance = YES;
            NSError *e = nil;
            lib = [d->mtl newLibraryWithSource:code options:o error:&e];
            if (!lib) {
                *why = bgn_format_text("Metal rejected the translated %s shader: %s", stage_names[s->stage], e.localizedDescription.UTF8String);
                bgn_log(WGPULogLevel_Error, "Rejected Metal source:\n%s", src);
            } else {
                if (m->obj.label) lib.label = [NSString stringWithUTF8String:m->obj.label];
                os_unfair_lock_lock(&d->cache_lock);
                d->libraries[code] = lib;
                os_unfair_lock_unlock(&d->cache_lock);
            }
        }
        if (lib && !(f = [lib newFunctionWithName:name])) {
            *why = bgn_format_text("The translated %s shader has no function '%s'", stage_names[s->stage], name.UTF8String);
        }
    }
    free(w);
    free(src);
    return f;
}

/* Buffers the shader only reads can be marked immutable, which saves Metal copies. */
static void mark_immutable(MTLPipelineBufferDescriptorArray *a, WGPUPipelineLayout l, uint32_t stage, const BgnStageInfo *info) {
    if (l->immediates) a[0].mutability = MTLMutabilityImmutable;
    if (info->nsizes) a[info->sizes_slot].mutability = MTLMutabilityImmutable;
    for (uint32_t i = 0; i < l->ngroups; i++) {
        WGPUBindGroupLayout g = l->groups[i];
        uint32_t slot = l->buf[i][stage];
        for (uint32_t k = 0; g && k < g->n; k++) {
            if (!(g->e[k].vis & stage_bits[stage]) || !(is_buffer(g->e[k].kind) || g->e[k].count)) continue;
            a[slot++].mutability = g->e[k].kind == BGN_KIND_STORAGE_READ_WRITE ? MTLMutabilityMutable : MTLMutabilityImmutable;
        }
    }
}

/* Apple's compiler crashes on a few valid shaders with loops. It takes those with the other guard against endless loops,
 * which is slower. The first error is the one to report if that fails too. */
static const char retry_text[] = "Metal could not create pipeline '%s' (%s); trying again with other loop guards";

/* ---- Compute pipelines ----------------------------------------------------------------------------------------- */
static WGPUPipelineLayout pick_layout(WGPUDevice d, const char *fn, WGPUPipelineLayout given, Stage *s, uint32_t n, char **why) {
    if (!given) return derive_layout(d, fn, s, n, why);
    if (given->obj.error) *why = bgn_format_text("PipelineLayout with '%s' label is invalid", bgn_label(given));
    else if (given->obj.device != d) *why = bgn_format_text("PipelineLayout with '%s' label belongs to another device", bgn_label(given));
    bgn_ref(given);
    return given;
}

WGPUComputePipeline wgpuDeviceCreateComputePipeline(WGPUDevice d, WGPUComputePipelineDescriptor const *desc) {
    NEED(d, "device");
    const char *fn = "wgpuDeviceCreateComputePipeline";
    if (!desc) bgn_panic("%s: invalid descriptor", fn);
    WGPUComputePipeline p = bgn_new(sizeof *p, BGN_COMPUTE_PIPELINE, d, desc->label);
    const char *label = bgn_label(p);
    p->obj.error = true;
    if (!bgn_alive(d, fn, label)) return p;
    Stage s = {desc->compute.module, desc->compute.entryPoint, desc->compute.constantCount, desc->compute.constants, BGN_STAGE_COMPUTE, NULL};
    char *why = find_entry(d, &s);
    if (!why) p->layout = pick_layout(d, fn, desc->layout, &s, 1, &why);
    if (!why && p->layout->obj.error) return p; /* already reported */
    if (!why) why = match_layout(&s, p->layout, desc->layout, &p->late, &p->nlate);
    if (!why) @autoreleasepool {
        id<MTLFunction> f = translate(d, &s, p->layout, 0, BGN_BUFFER_SLOTS, NULL, NULL, &p->cs, &why);
        const WGPULimits *l = &d->limits;
        uint32_t *w = p->cs.wg;
        uint64_t total = (uint64_t)w[0] * w[1] * w[2];
        if (f && (!total || total > l->maxComputeInvocationsPerWorkgroup || w[0] > l->maxComputeWorkgroupSizeX || w[1] > l->maxComputeWorkgroupSizeY || w[2] > l->maxComputeWorkgroupSizeZ))
            why = bgn_format_text("Shader entry point's workgroup size [%u, %u, %u] (%llu total invocations) must be less or equal to the per-dimension limit [%u, %u, %u] and the total invocation limit %u", w[0], w[1], w[2], total, l->maxComputeWorkgroupSizeX, l->maxComputeWorkgroupSizeY, l->maxComputeWorkgroupSizeZ, l->maxComputeInvocationsPerWorkgroup);
        uint64_t mem = 0;
        for (uint32_t i = 0; i < p->cs.ntg; i++) mem += p->cs.tg_sizes[i];
        if (!why && mem > d->mtl.maxThreadgroupMemoryLength) why = bgn_format_text("The shader uses %llu bytes of workgroup storage, more than the %lu Metal has", mem, (unsigned long)d->mtl.maxThreadgroupMemoryLength);
        if (!why) {
            MTLComputePipelineDescriptor *m = [MTLComputePipelineDescriptor new];
            m.computeFunction = f;
            if (*label) m.label = [NSString stringWithUTF8String:label];
            mark_immutable(m.buffers, p->layout, BGN_STAGE_COMPUTE, &p->cs);
            NSError *e = nil;
            p->pso = [d->mtl newComputePipelineStateWithDescriptor:m options:0 reflection:nil error:&e];
            if (!p->pso) {
                bgn_log(WGPULogLevel_Warn, retry_text, label, e.localizedDescription.UTF8String);
                char *no = NULL;
                /* Metal ends the process when a descriptor is given no function. */
                if ((f = translate(d, &s, p->layout, BGN_TRANSLATE_VOLATILE_LOOPS, BGN_BUFFER_SLOTS, NULL, NULL, &p->cs, &no))) {
                    m.computeFunction = f;
                    p->pso = [d->mtl newComputePipelineStateWithDescriptor:m options:0 reflection:nil error:NULL];
                }
                if (no) bgn_log(WGPULogLevel_Warn, "%s", no);
                free(no);
            }
            p->wg = MTLSizeMake(w[0], w[1], w[2]);
            if (!p->pso) why = bgn_format_text("Metal could not create the pipeline: %s", e.localizedDescription.UTF8String);
            else if (total > p->pso.maxTotalThreadsPerThreadgroup) why = bgn_format_text("The workgroup has %llu invocations, but Metal can run only %lu at once for this shader", total, (unsigned long)p->pso.maxTotalThreadsPerThreadgroup);
        }
    }
    if (why) {
        bgn_error(d, fn, label, "%s", why);
        free(why);
        return p;
    }
    p->obj.error = false;
    return p;
}

void bgn_compute_pipeline_free(WGPUComputePipeline p) {
    p->pso = nil;
    bgn_unref(p->layout);
    free(p->late);
    free(p);
}

/* ---- Render pipelines --------------------------------------------------------------------------------------------- */
typedef struct { MTLVertexFormat f; uint8_t size, scalar; } VertexFormat; /* scalar as in BgnIo */
static const VertexFormat vertex_formats[] = {
#define V(n, m, s, k) [WGPUVertexFormat_##n] = {MTLVertexFormat##m, s, k}
    V(Uint8, UChar, 1, 2), V(Uint8x2, UChar2, 2, 2), V(Uint8x4, UChar4, 4, 2),
    V(Sint8, Char, 1, 1), V(Sint8x2, Char2, 2, 1), V(Sint8x4, Char4, 4, 1),
    V(Unorm8, UCharNormalized, 1, 3), V(Unorm8x2, UChar2Normalized, 2, 3), V(Unorm8x4, UChar4Normalized, 4, 3),
    V(Snorm8, CharNormalized, 1, 3), V(Snorm8x2, Char2Normalized, 2, 3), V(Snorm8x4, Char4Normalized, 4, 3),
    V(Uint16, UShort, 2, 2), V(Uint16x2, UShort2, 4, 2), V(Uint16x4, UShort4, 8, 2),
    V(Sint16, Short, 2, 1), V(Sint16x2, Short2, 4, 1), V(Sint16x4, Short4, 8, 1),
    V(Unorm16, UShortNormalized, 2, 3), V(Unorm16x2, UShort2Normalized, 4, 3), V(Unorm16x4, UShort4Normalized, 8, 3),
    V(Snorm16, ShortNormalized, 2, 3), V(Snorm16x2, Short2Normalized, 4, 3), V(Snorm16x4, Short4Normalized, 8, 3),
    V(Float16, Half, 2, 3), V(Float16x2, Half2, 4, 3), V(Float16x4, Half4, 8, 3),
    V(Float32, Float, 4, 3), V(Float32x2, Float2, 8, 3), V(Float32x3, Float3, 12, 3), V(Float32x4, Float4, 16, 3),
    V(Uint32, UInt, 4, 2), V(Uint32x2, UInt2, 8, 2), V(Uint32x3, UInt3, 12, 2), V(Uint32x4, UInt4, 16, 2),
    V(Sint32, Int, 4, 1), V(Sint32x2, Int2, 8, 1), V(Sint32x3, Int3, 12, 1), V(Sint32x4, Int4, 16, 1),
    V(Unorm10_10_10_2, UInt1010102Normalized, 4, 3), V(Unorm8x4BGRA, UChar4Normalized_BGRA, 4, 3),
#undef V
};

static char *vertex_state(WGPUDevice d, const WGPUVertexState *v, WGPURenderPipeline p, MTLVertexDescriptor *m, uint8_t *scalars) {
    const WGPULimits *l = &d->limits;
    uint32_t attrs = 0;
    if (v->bufferCount > l->maxVertexBuffers || v->bufferCount > BGN_MAX_VBUFS) return bgn_format_text("The number of vertex buffers %zu exceeds the limit %u", v->bufferCount, l->maxVertexBuffers);
    p->nvb = (uint32_t)v->bufferCount;
    for (uint32_t i = 0; i < p->nvb; i++) {
        const WGPUVertexBufferLayout *b = &v->buffers[i];
        if (!b->attributeCount && b->stepMode == WGPUVertexStepMode_Undefined) continue; /* a hole */
        if (b->arrayStride > l->maxVertexBufferArrayStride) return bgn_format_text("Vertex buffer %u stride %llu exceeds the limit %u", i, b->arrayStride, l->maxVertexBufferArrayStride);
        if (b->arrayStride % 4) return bgn_format_text("Vertex buffer %u stride %llu does not respect `VERTEX_ALIGNMENT` (4)", i, b->arrayStride);
        p->vb_needed |= 1u << i;
        p->vb[i] = (BgnVertexLayout){b->arrayStride, 0, b->stepMode == WGPUVertexStepMode_Instance};
        if (!b->attributeCount) continue;
        p->vb_used |= 1u << i;
        uint64_t max = b->arrayStride ? b->arrayStride : l->maxVertexBufferArrayStride, end = 0;
        for (size_t k = 0; k < b->attributeCount; k++) {
            const WGPUVertexAttribute *a = &b->attributes[k];
            if ((size_t)a->format >= COUNT_OF(vertex_formats) || !vertex_formats[a->format].size) bgn_panic("invalid vertex format for vertex attribute: %u", (unsigned)a->format);
            const VertexFormat *f = &vertex_formats[a->format];
            if (a->offset > max || f->size > max - a->offset) return bgn_format_text("Vertex attribute at location %u stride %llu exceeds the limit %llu", a->shaderLocation, a->offset + f->size, max);
            if (a->offset % MIN2(f->size, 4)) return bgn_format_text("Vertex attribute at location %u has invalid offset %llu", a->shaderLocation, a->offset);
            if (a->shaderLocation >= l->maxVertexAttributes || a->shaderLocation >= BGN_MAX_ATTRS) return bgn_format_text("Shader location %u is out of range for a vertex attribute, the limit is %u", a->shaderLocation, l->maxVertexAttributes);
            if (scalars[a->shaderLocation]) return bgn_format_text("Two or more vertex attributes were assigned to the same location in the shader: %u", a->shaderLocation);
            scalars[a->shaderLocation] = f->scalar;
            MTLVertexAttributeDescriptor *x = m.attributes[a->shaderLocation];
            x.format = f->f;
            x.bufferIndex = 30 - i;
            x.offset = a->offset;
            end = MAX2(end, a->offset + f->size);
        }
        attrs += (uint32_t)b->attributeCount;
        MTLVertexBufferLayoutDescriptor *y = m.layouts[30 - i];
        y.stride = b->arrayStride ? b->arrayStride : ALIGN_UP(end, 4);
        y.stepFunction = !b->arrayStride ? MTLVertexStepFunctionConstant : p->vb[i].instance ? MTLVertexStepFunctionPerInstance : MTLVertexStepFunctionPerVertex;
        y.stepRate = b->arrayStride ? 1 : 0;
        p->vb[i].last_end = end;
    }
    if (attrs > l->maxVertexAttributes) return bgn_format_text("The total number of vertex attributes %u exceeds the limit %u", attrs, l->maxVertexAttributes);
    return NULL;
}

static const char *const scalar_names[] = {"?", "Sint", "Uint", "Float"};

/* Vertex inputs against attributes, vertex outputs against fragment inputs and color targets. */
static char *match_io(WGPUDevice d, const Stage *vs, const Stage *fs, const uint8_t *scalars, const WGPURenderPipelineDescriptor *desc) {
    const BgnIo *vio = vs->m->ios + vs->e->first_io;
    uint32_t outs = 0, max = d->limits.maxInterStageShaderVariables;
    for (uint32_t i = 0; i < vs->e->io_count; i++) {
        if (vio[i].is_output) {
            if (vio[i].location >= max) return bgn_format_text("vertex shader output location Location[%u] exceeds the `max_inter_stage_shader_variables` limit (%u, 0-based)", vio[i].location, max - 1);
            outs++;
            continue;
        }
        uint8_t have = vio[i].location < BGN_MAX_ATTRS ? scalars[vio[i].location] : 0;
        if (!have) return bgn_format_text("Error matching VERTEX shader requirements against the pipeline: Location[%u] %s is not provided by the previous stage outputs: Input is not provided by the earlier stage in the pipeline", vio[i].location, scalar_names[vio[i].scalar & 3]);
        if (have != vio[i].scalar) return bgn_format_text("Error matching VERTEX shader requirements against the pipeline: Location[%u] %s is not provided by the previous stage outputs: Input type is not compatible with the provided %s", vio[i].location, scalar_names[vio[i].scalar & 3], scalar_names[have & 3]);
    }
    bool points = desc->primitive.topology == WGPUPrimitiveTopology_PointList;
    if (outs + points > max) return bgn_format_text("found %u user-defined vertex shader output variables, which exceeds the `max_inter_stage_shader_variables` limit (%u)%s", outs, max, points ? ", from which a point list takes 1" : "");
    if (!fs) return NULL;
    uint32_t taken = (uint32_t)__builtin_popcount(fs->e->flags >> BGN_ENTRY_BUILTIN_INPUTS), ins = 0;
    for (uint32_t i = 0; i < fs->e->io_count; i++) ins += !fs->m->ios[fs->e->first_io + i].is_output;
    if (ins + taken > max) return bgn_format_text("found %u user-defined fragment shader input variables, which exceeds the `max_inter_stage_shader_variables` limit (%u), from which built-in inputs take %u", ins, max, taken);
    const BgnIo *fio = fs->m->ios + fs->e->first_io;
    for (uint32_t i = 0; i < fs->e->io_count; i++) {
        const BgnIo *x = &fio[i];
        if (x->is_output) {
            if (x->location >= desc->fragment->targetCount) continue;
            const BgnFormat *f = bgn_format(desc->fragment->targets[x->location].format);
            if (!f) continue;
            uint32_t want = f->sample == WGPUTextureSampleType_Uint ? 2 : f->sample == WGPUTextureSampleType_Sint ? 1 : 3;
            if (want != x->scalar || x->components < f->comps) return bgn_format_text("Color state [%u] is invalid: Output format %s is incompatible with the shader's %s output with %u components", x->location, f->name, scalar_names[x->scalar & 3], x->components);
            continue;
        }
        const BgnIo *o = NULL;
        for (uint32_t k = 0; k < vs->e->io_count; k++)
            if (vio[k].is_output && vio[k].location == x->location) o = &vio[k];
        const char *bad = !o ? "Input is not provided by the earlier stage in the pipeline" : o->scalar != x->scalar || o->components < x->components ? "Input type is not compatible with the provided one"
                        : o->interpolation != x->interpolation ? "Input interpolation doesn't match" : o->sampling != x->sampling ? "Input sampling doesn't match" : NULL;
        if (bad) return bgn_format_text("Error matching FRAGMENT shader requirements against the pipeline: Location[%u] %s with %u components is not provided by the previous stage outputs: %s", x->location, scalar_names[x->scalar & 3], x->components, bad);
    }
    return NULL;
}

static MTLBlendFactor blend_factor(uint32_t f, MTLBlendFactor other) {
    static const MTLBlendFactor t[] = {
        0, MTLBlendFactorZero, MTLBlendFactorOne, MTLBlendFactorSourceColor, MTLBlendFactorOneMinusSourceColor, MTLBlendFactorSourceAlpha, MTLBlendFactorOneMinusSourceAlpha,
        MTLBlendFactorDestinationColor, MTLBlendFactorOneMinusDestinationColor, MTLBlendFactorDestinationAlpha, MTLBlendFactorOneMinusDestinationAlpha, MTLBlendFactorSourceAlphaSaturated,
        MTLBlendFactorBlendColor, MTLBlendFactorOneMinusBlendColor, MTLBlendFactorSource1Color, MTLBlendFactorOneMinusSource1Color, MTLBlendFactorSource1Alpha, MTLBlendFactorOneMinusSource1Alpha};
    if (f >= COUNT_OF(t)) bgn_panic("invalid blend factor: %u", f);
    return f ? t[f] : other;
}
static MTLBlendOperation blend_op(uint32_t o) {
    static const MTLBlendOperation t[] = {MTLBlendOperationAdd, MTLBlendOperationAdd, MTLBlendOperationSubtract, MTLBlendOperationReverseSubtract, MTLBlendOperationMin, MTLBlendOperationMax};
    if (o >= COUNT_OF(t)) bgn_panic("invalid blend operation: %u", o);
    return t[o];
}
static bool second_source(uint32_t f) { return f >= WGPUBlendFactor_Src1 && f <= WGPUBlendFactor_OneMinusSrc1Alpha; }

static char *color_targets(WGPUDevice d, const WGPUFragmentState *f, uint32_t samples, WGPURenderPipeline p, MTLRenderPipelineDescriptor *m, bool *any, bool *dual) {
    if (f->targetCount > d->limits.maxColorAttachments) return bgn_format_text("The number of color attachments %zu exceeds the limit %u", f->targetCount, d->limits.maxColorAttachments);
    uint32_t bytes = 0;
    p->ncolor = (uint32_t)f->targetCount;
    for (uint32_t i = 0; i < p->ncolor; i++) {
        const WGPUColorTargetState *t = &f->targets[i];
        if (t->format == WGPUTextureFormat_Undefined) continue;
        *any = true;
        const BgnFormat *x = bgn_format(t->format);
        if (!x || (x->feature && !bgn_feature(d, x->feature))) return bgn_format_text("Color state [%u] is invalid: format %s is not available on this device", i, bgn_format_name(t->format));
        uint32_t fl = bgn_format_flags(d, t->format);
        if (t->writeMask & ~(WGPUColorWriteMask)0xf) return bgn_format_text("Color state [%u] is invalid: Write mask 0x%llx is invalid", i, (unsigned long long)t->writeMask);
        if (!(x->aspects & ASPECT_COLOR)) return bgn_format_text("Color state [%u] is invalid: Format %s does not have a color aspect", i, x->name);
        if (!(fl & FMT_RENDER)) return bgn_format_text("Color state [%u] is invalid: Format %s is not renderable", i, x->name);
        if (t->blend && !(fl & FMT_BLEND)) return bgn_format_text("Color state [%u] is invalid: Format %s is not blendable", i, x->name);
        if (samples > 1 && (!(fl & FMT_MSAA) || !bgn_samples_ok(d, samples))) return bgn_format_text("Color state [%u] is invalid: Sample count %u is not supported by format %s on this device", i, samples, x->name);
        bytes = ALIGN_UP(bytes, x->align) + x->cost;
        p->color[i] = t->format;
        MTLRenderPipelineColorAttachmentDescriptor *c = m.colorAttachments[i];
        c.pixelFormat = x->mtl;
        c.writeMask = (t->writeMask & WGPUColorWriteMask_Red ? MTLColorWriteMaskRed : 0) | (t->writeMask & WGPUColorWriteMask_Green ? MTLColorWriteMaskGreen : 0) |
                      (t->writeMask & WGPUColorWriteMask_Blue ? MTLColorWriteMaskBlue : 0) | (t->writeMask & WGPUColorWriteMask_Alpha ? MTLColorWriteMaskAlpha : 0);
        if (!t->blend) continue;
        const WGPUBlendComponent *part[2] = {&t->blend->color, &t->blend->alpha};
        for (int k = 0; k < 2; k++) {
            uint32_t s = part[k]->srcFactor, o = part[k]->dstFactor, op = part[k]->operation;
            if (second_source(s) || second_source(o)) {
                if (!bgn_feature(d, WGPUFeatureName_DualSourceBlending)) return bgn_format_text("Features DUAL_SOURCE_BLENDING are required but not enabled on the device");
                if (i) return bgn_format_text("Color state [%u] is invalid: Blend factors with a second source are only valid for render target 0", i);
                *dual = true;
            }
            if ((op == WGPUBlendOperation_Min || op == WGPUBlendOperation_Max) && ((s && s != WGPUBlendFactor_One) || o != WGPUBlendFactor_One))
                return bgn_format_text("Color state [%u] is invalid: Blend factors for min and max operations must be `One`, but are %u and %u", i, s, o);
        }
        c.blendingEnabled = YES;
        c.rgbBlendOperation = blend_op(t->blend->color.operation);
        c.sourceRGBBlendFactor = blend_factor(t->blend->color.srcFactor, MTLBlendFactorOne);
        c.destinationRGBBlendFactor = blend_factor(t->blend->color.dstFactor, MTLBlendFactorZero);
        c.alphaBlendOperation = blend_op(t->blend->alpha.operation);
        c.sourceAlphaBlendFactor = blend_factor(t->blend->alpha.srcFactor, MTLBlendFactorOne);
        c.destinationAlphaBlendFactor = blend_factor(t->blend->alpha.dstFactor, MTLBlendFactorZero);
    }
    if (*dual && p->ncolor > 1) return bgn_format_text("Dual-source blending requires exactly one color target, but %u color targets are present", p->ncolor);
    if (bytes > d->limits.maxColorAttachmentBytesPerSample) return bgn_format_text("The total number of bytes per sample in color attachments %u exceeds the limit %u", bytes, d->limits.maxColorAttachmentBytesPerSample);
    return NULL;
}

typedef struct { uint8_t compare, write, on, pad; uint8_t f[2][4]; uint32_t rmask, wmask; } DepthKey;

static MTLStencilOperation stencil_op(uint32_t o) {
    static const MTLStencilOperation t[] = {MTLStencilOperationKeep, MTLStencilOperationKeep, MTLStencilOperationZero, MTLStencilOperationReplace, MTLStencilOperationInvert,
                                            MTLStencilOperationIncrementClamp, MTLStencilOperationDecrementClamp, MTLStencilOperationIncrementWrap, MTLStencilOperationDecrementWrap};
    if (o >= COUNT_OF(t)) bgn_panic("invalid stencil operation: %u", o);
    return t[o];
}

static id<MTLDepthStencilState> depth_state(WGPUDevice d, const DepthKey *k) {
    NSData *key = [NSData dataWithBytes:k length:sizeof *k];
    os_unfair_lock_lock(&d->cache_lock);
    id<MTLDepthStencilState> s = d->depth_states[key];
    os_unfair_lock_unlock(&d->cache_lock);
    if (s) return s;
    MTLDepthStencilDescriptor *m = [MTLDepthStencilDescriptor new];
    m.depthCompareFunction = (MTLCompareFunction)(k->compare - 1);
    m.depthWriteEnabled = k->write;
    for (int i = 0; i < 2 && k->on; i++) {
        MTLStencilDescriptor *x = [MTLStencilDescriptor new];
        x.stencilCompareFunction = (MTLCompareFunction)(k->f[i][0] - 1);
        x.stencilFailureOperation = stencil_op(k->f[i][1]);
        x.depthFailureOperation = stencil_op(k->f[i][2]);
        x.depthStencilPassOperation = stencil_op(k->f[i][3]);
        x.readMask = k->rmask;
        x.writeMask = k->wmask;
        if (i == 0) m.frontFaceStencil = x; else m.backFaceStencil = x;
    }
    s = [d->mtl newDepthStencilStateWithDescriptor:m];
    os_unfair_lock_lock(&d->cache_lock);
    id<MTLDepthStencilState> other = d->depth_states[key];
    if (other) s = other; else d->depth_states[key] = s;
    os_unfair_lock_unlock(&d->cache_lock);
    return s;
}

static char *depth_stencil(WGPUDevice d, const WGPURenderPipelineDescriptor *desc, WGPURenderPipeline p, MTLRenderPipelineDescriptor *m) {
    const WGPUDepthStencilState *s = desc->depthStencil;
    const BgnFormat *f = bgn_format(s->format);
    if (!f || (f->feature && !bgn_feature(d, f->feature))) return bgn_format_text("Depth/stencil state is invalid: format %s is not available on this device", bgn_format_name(s->format));
    if (f->aspects & ASPECT_COLOR) return bgn_format_text("Depth/stencil state is invalid: Format %s is not a depth/stencil format", f->name);
    bool depth = f->aspects & ASPECT_DEPTH, stencil = f->aspects & ASPECT_STENCIL;
    if (s->depthCompare > WGPUCompareFunction_Always || s->stencilFront.compare > WGPUCompareFunction_Always || s->stencilBack.compare > WGPUCompareFunction_Always) bgn_panic("invalid compare function in depth stencil state");
    bool write = s->depthWriteEnabled == WGPUOptionalBool_True;
    if (depth && s->depthWriteEnabled == WGPUOptionalBool_Undefined) return bgn_format_text("Depth/stencil state is invalid: Depth write enabled must be specified for format %s", f->name);
    const WGPUStencilFaceState *face[2] = {&s->stencilFront, &s->stencilBack};
    bool on = false, writes = false;
    DepthKey k = {.compare = (uint8_t)(s->depthCompare ? s->depthCompare : WGPUCompareFunction_Always), .write = write};
    for (int i = 0; i < 2; i++) {
        uint8_t c = (uint8_t)(face[i]->compare ? face[i]->compare : WGPUCompareFunction_Always);
        uint8_t a = (uint8_t)(face[i]->failOp ? face[i]->failOp : 1), b = (uint8_t)(face[i]->depthFailOp ? face[i]->depthFailOp : 1), e = (uint8_t)(face[i]->passOp ? face[i]->passOp : 1);
        k.f[i][0] = c; k.f[i][1] = a; k.f[i][2] = b; k.f[i][3] = e;
        on |= c != WGPUCompareFunction_Always || a != 1 || b != 1 || e != 1;
        writes |= a != 1 || b != 1 || e != 1;
    }
    if (!depth && (write || k.compare != WGPUCompareFunction_Always)) return bgn_format_text("Depth/stencil state is invalid: Format %s does not have a depth aspect, but depth test/write is enabled", f->name);
    if (desc->multisample.count > 1 && (!(bgn_format_flags(d, s->format) & FMT_MSAA) || !bgn_samples_ok(d, desc->multisample.count))) return bgn_format_text("Depth/stencil state is invalid: Sample count %u is not supported by format %s on this device", desc->multisample.count, f->name);
    bool tri = desc->primitive.topology == WGPUPrimitiveTopology_TriangleList || desc->primitive.topology == WGPUPrimitiveTopology_TriangleStrip;
    if ((s->depthBias || s->depthBiasSlopeScale != 0 || s->depthBiasClamp != 0) && !tri) return bgn_format_text("Depth/stencil state is invalid: Depth bias is not compatible with non-triangle topology %u", (unsigned)desc->primitive.topology);
    if (on && !stencil && (s->stencilReadMask || s->stencilWriteMask)) return bgn_format_text("Depth/stencil state is invalid: Format %s does not have a stencil aspect, but stencil test/write is enabled", f->name);
    k.on = on = on && stencil; /* as in the official library, two zero masks also mean that no stencil is wanted */
    if (on) { k.rmask = s->stencilReadMask; k.wmask = s->stencilWriteMask; } else memset(k.f, 0, sizeof k.f);
    p->ds = depth_state(d, &k);
    p->depth = s->format;
    p->writes_depth = write;
    p->writes_stencil = on && writes && s->stencilWriteMask;
    p->bias = (float)s->depthBias;
    p->bias_slope = s->depthBiasSlopeScale;
    p->bias_clamp = s->depthBiasClamp;
    if (depth) m.depthAttachmentPixelFormat = f->mtl;
    if (stencil) m.stencilAttachmentPixelFormat = f->mtl;
    return NULL;
}

static char *primitive_state(WGPUDevice d, const WGPUPrimitiveState *s, WGPURenderPipeline p) {
    static const MTLPrimitiveType prims[] = {MTLPrimitiveTypeTriangle, MTLPrimitiveTypePoint, MTLPrimitiveTypeLine, MTLPrimitiveTypeLineStrip, MTLPrimitiveTypeTriangle, MTLPrimitiveTypeTriangleStrip};
    if (s->topology > WGPUPrimitiveTopology_TriangleStrip) bgn_panic("invalid primitive topology: %u", (unsigned)s->topology);
    p->prim = prims[s->topology];
    p->strip = s->topology == WGPUPrimitiveTopology_LineStrip || s->topology == WGPUPrimitiveTopology_TriangleStrip;
    p->strip_format = s->stripIndexFormat;
    if (s->stripIndexFormat && !p->strip) return bgn_format_text("Strip index format was not set to None but to %u while using the non-strip topology %u", (unsigned)s->stripIndexFormat, (unsigned)s->topology);
    p->winding = s->frontFace == WGPUFrontFace_CW ? MTLWindingClockwise : MTLWindingCounterClockwise;
    p->cull = s->cullMode == WGPUCullMode_Front ? MTLCullModeFront : s->cullMode == WGPUCullMode_Back ? MTLCullModeBack : MTLCullModeNone;
    p->clip = s->unclippedDepth ? MTLDepthClipModeClamp : MTLDepthClipModeClip;
    if (s->unclippedDepth && !bgn_feature(d, WGPUFeatureName_DepthClipControl)) return bgn_format_text("Features DEPTH_CLIP_CONTROL are required but not enabled on the device");
    const WGPUPrimitiveStateExtras *x = (const void *)bgn_chain(s->nextInChain, WGPUSType_PrimitiveStateExtras);
    if (!x) return NULL;
    if (x->conservative) return bgn_format_text("Features CONSERVATIVE_RASTERIZATION are required but not enabled on the device");
    if (x->polygonMode == WGPUPolygonMode_Point) return bgn_format_text("Features POLYGON_MODE_POINT are required but not enabled on the device");
    if (x->polygonMode == WGPUPolygonMode_Line) {
        if (!bgn_feature(d, WGPUNativeFeature_PolygonModeLine)) return bgn_format_text("Features POLYGON_MODE_LINE are required but not enabled on the device");
        p->fill = MTLTriangleFillModeLines;
    }
    return NULL;
}

WGPURenderPipeline wgpuDeviceCreateRenderPipeline(WGPUDevice d, WGPURenderPipelineDescriptor const *desc) {
    NEED(d, "device");
    const char *fn = "wgpuDeviceCreateRenderPipeline";
    if (!desc) bgn_panic("%s: invalid descriptor", fn);
    WGPURenderPipeline p = bgn_new(sizeof *p, BGN_RENDER_PIPELINE, d, desc->label);
    const char *label = bgn_label(p);
    p->obj.error = true;
    if (!bgn_alive(d, fn, label)) return p;
    const WGPUVertexState *v = &desc->vertex;
    const WGPUFragmentState *f = desc->fragment;
    Stage s[2] = {{v->module, v->entryPoint, v->constantCount, v->constants, BGN_STAGE_VERTEX, NULL}};
    uint32_t n = 1;
    if (f) s[n++] = (Stage){f->module, f->entryPoint, f->constantCount, f->constants, BGN_STAGE_FRAGMENT, NULL};
    p->has_fs = f != NULL;
    uint8_t scalars[BGN_MAX_ATTRS] = {0};
    bool any = false, dual = false;
    @autoreleasepool {
        MTLRenderPipelineDescriptor *m = [MTLRenderPipelineDescriptor new];
        MTLVertexDescriptor *vd = [MTLVertexDescriptor new];
        uint32_t count = p->samples = desc->multisample.count;
        char *why = count == 0 || count > 32 || count & (count - 1) ? bgn_format_text("Sample count %u is not supported", count) : NULL;
        if (!why) why = vertex_state(d, v, p, vd, scalars);
        if (!why) why = primitive_state(d, &desc->primitive, p);
        if (!why && f) why = color_targets(d, f, count, p, m, &any, &dual);
        p->ds = d->no_depth;
        if (!why && desc->depthStencil) { any = true; why = depth_stencil(d, desc, p, m); }
        if (!why && !any) why = bgn_format_text("At least one color attachment or depth-stencil attachment must be specified");
        for (uint32_t i = 0; i < n && !why; i++) why = find_entry(d, &s[i]);
        if (!why) p->layout = pick_layout(d, fn, desc->layout, s, n, &why);
        if (!why && p->layout->obj.error) return p; /* already reported */
        for (uint32_t i = 0; i < n && !why; i++) why = match_layout(&s[i], p->layout, desc->layout, &p->late, &p->nlate);
        if (!why) why = match_io(d, &s[0], f ? &s[1] : NULL, scalars, desc);
        if (!why && f && s[1].e->flags & BGN_ENTRY_WRITES_DEPTH && !(desc->depthStencil && bgn_format(desc->depthStencil->format)->aspects & ASPECT_DEPTH))
            why = bgn_format_text("Error matching FRAGMENT shader requirements against the pipeline: Fragment shader writes depth, but pipeline does not have a depth attachment");
        uint32_t room = BGN_BUFFER_SLOTS - p->nvb;
        if (!why && p->layout->sizes_slot[0] > room) why = bgn_format_text("The vertex stage uses %u buffers and %u vertex buffers; Metal has room for %u in total", p->layout->sizes_slot[0], p->nvb, BGN_BUFFER_SLOTS);
        uint32_t points = desc->primitive.topology == WGPUPrimitiveTopology_PointList ? BGN_TRANSLATE_POINT_SIZE : 0;
        if (!why) m.vertexFunction = translate(d, &s[0], p->layout, points, room, v, p, &p->vs, &why);
        if (!why && f) m.fragmentFunction = translate(d, &s[1], p->layout, 0, BGN_BUFFER_SLOTS, NULL, NULL, &p->fs, &why);
        if (!why) {
            if (*label) m.label = [NSString stringWithUTF8String:label];
            /* The functions fetch their vertices themselves, yet this is not without effect: Metal compiles them
             * differently when it is there, down to the last bit of a position. The official library sets it. */
            if (p->nvb) m.vertexDescriptor = vd;
            m.rasterSampleCount = count;
            m.alphaToCoverageEnabled = desc->multisample.alphaToCoverageEnabled != 0;
            uint32_t full = count >= 32 ? ~0u : (1u << count) - 1;
            if ((desc->multisample.mask & full) != full) bgn_log(WGPULogLevel_Warn, "%s: multisample.mask 0x%x has no effect on Metal", fn, desc->multisample.mask);
            mark_immutable(m.vertexBuffers, p->layout, BGN_STAGE_VERTEX, &p->vs);
            mark_immutable(m.fragmentBuffers, p->layout, BGN_STAGE_FRAGMENT, &p->fs);
            NSError *e = nil;
            p->pso = [d->mtl newRenderPipelineStateWithDescriptor:m error:&e];
            if (!p->pso) {
                bgn_log(WGPULogLevel_Warn, retry_text, label, e.localizedDescription.UTF8String);
                char *no = NULL;
                m.vertexFunction = translate(d, &s[0], p->layout, points | BGN_TRANSLATE_VOLATILE_LOOPS, room, v, p, &p->vs, &no);
                if (!no && f) m.fragmentFunction = translate(d, &s[1], p->layout, BGN_TRANSLATE_VOLATILE_LOOPS, BGN_BUFFER_SLOTS, NULL, NULL, &p->fs, &no);
                if (!no) p->pso = [d->mtl newRenderPipelineStateWithDescriptor:m error:NULL];
                if (no) bgn_log(WGPULogLevel_Warn, "%s", no);
                free(no);
            }
            if (!p->pso) why = bgn_format_text("Metal could not create the pipeline: %s", e.localizedDescription.UTF8String);
        }
        if (why) {
            bgn_error(d, fn, label, "%s", why);
            free(why);
            return p;
        }
    }
    p->obj.error = false;
    return p;
}

void bgn_render_pipeline_free(WGPURenderPipeline p) {
    p->pso = nil;
    p->ds = nil;
    bgn_unref(p->layout);
    free(p->late);
    free(p);
}

/* ---- Layouts of existing pipelines ------------------------------------------------------------------------------------ */
static WGPUBindGroupLayout group_layout(WGPUDevice d, const char *fn, const BgnObj *p, WGPUPipelineLayout l, uint32_t i) {
    if (!p->error && i < l->ngroups && l->groups[i]) {
        bgn_ref(l->groups[i]);
        return l->groups[i];
    }
    if (!p->error && i < d->limits.maxBindGroups) return bgn_layout_make(d, bgn_calloc(1, sizeof(BgnBinding)), 0, false, (WGPUStringView){0});
    WGPUBindGroupLayout g = bgn_new(sizeof *g, BGN_BIND_GROUP_LAYOUT, d, (WGPUStringView){0});
    g->obj.error = true;
    if (p->error) bgn_error(d, fn, bgn_label(p), "%s with '%s' label is invalid", bgn_kind_name(p->kind), bgn_label(p));
    else bgn_error(d, fn, bgn_label(p), "Bind group layout index %u is greater than the device's configured `max_bind_groups` limit %u", i, d->limits.maxBindGroups);
    return g;
}
WGPUBindGroupLayout wgpuRenderPipelineGetBindGroupLayout(WGPURenderPipeline p, uint32_t i) { NEED(p, "render pipeline"); return group_layout(p->obj.device, "wgpuRenderPipelineGetBindGroupLayout", &p->obj, p->layout, i); }
WGPUBindGroupLayout wgpuComputePipelineGetBindGroupLayout(WGPUComputePipeline p, uint32_t i) { NEED(p, "compute pipeline"); return group_layout(p->obj.device, "wgpuComputePipelineGetBindGroupLayout", &p->obj, p->layout, i); }
