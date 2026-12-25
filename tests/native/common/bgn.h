/* Loads the shader compiler library and wraps csrc/bgn_shader.h for the shader tests. */
#ifndef BGN_TEST_H
#define BGN_TEST_H
#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../../pkg/wgpu_native/csrc/bgn_shader.h"

typedef struct {
    uint64_t (*module_create)(uint32_t, uint32_t, uint64_t, const uint8_t *, size_t);
    uint32_t (*ok)(uint64_t);
    uint64_t (*text_len)(uint64_t);
    uint64_t (*text_copy)(uint64_t, uint8_t *, size_t);
    uint64_t (*words_len)(uint64_t);
    uint64_t (*words_copy)(uint64_t, uint32_t *, size_t);
    void (*release)(uint64_t);
    uint64_t (*translate)(uint64_t, const uint8_t *, size_t, const uint32_t *, size_t, const uint8_t *, size_t);
    int32_t (*thread_enter)(void);
    void (*thread_leave)(void);
    const char *(*last_trap_msg)(void);
} Bgn;

static Bgn bgn;

static void bgn_load(const char *path) {
    void *lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "%s\n", dlerror()); exit(2); }
#define BGN_SYM(field, name) \
    if (!(*(void **)&bgn.field = dlsym(lib, name))) { fprintf(stderr, "missing %s\n", name); exit(2); }
    BGN_SYM(module_create, "bgn_module_create")
    BGN_SYM(ok, "bgn_result_ok")
    BGN_SYM(text_len, "bgn_result_text_len")
    BGN_SYM(text_copy, "bgn_result_text_copy")
    BGN_SYM(words_len, "bgn_result_words_len")
    BGN_SYM(words_copy, "bgn_result_words_copy")
    BGN_SYM(release, "bgn_result_release")
    BGN_SYM(translate, "bgn_translate")
    BGN_SYM(thread_enter, "blood_thread_enter")
    BGN_SYM(thread_leave, "blood_thread_leave")
    BGN_SYM(last_trap_msg, "blood_last_trap_msg")
#undef BGN_SYM
    if (bgn.thread_enter() != 0) { fprintf(stderr, "blood_thread_enter failed\n"); exit(2); }
}

/* NUL-terminated copy of a result's text; free() it. */
static char *bgn_text(uint64_t r) {
    size_t n = bgn.text_len(r);
    char *s = malloc(n + 1);
    s[bgn.text_copy(r, (uint8_t *)s, n)] = 0;
    return s;
}

static uint32_t *bgn_words(uint64_t r, size_t *count) {
    size_t n = bgn.words_len(r);
    uint32_t *w = calloc(n + 1, 4);
    bgn.words_copy(r, w, n);
    if (count) *count = n;
    return w;
}

/* A module with its reflection taken apart. */
typedef struct {
    uint64_t handle;
    bool ok;
    char *error;
    uint32_t *words;
    uint32_t entry_count, global_count, override_count, io_count, use_count;
    const BgnEntry *entries;
    const BgnGlobal *globals;
    const BgnOverride *overrides;
    const BgnIo *ios;
    const uint32_t *uses;
    const char *strings;
} BgnModule;

/* What the modules made below may use. */
static uint64_t bgn_capabilities = ~0ull;

static BgnModule bgn_module_from(uint32_t kind, uint32_t stage, const void *src, size_t len) {
    BgnModule m = {0};
    m.handle = bgn.module_create(kind, stage, bgn_capabilities, src, len);
    m.ok = bgn.ok(m.handle);
    if (!m.ok) { m.error = m.handle ? bgn_text(m.handle) : strdup(bgn.last_trap_msg()); return m; }
    m.words = bgn_words(m.handle, NULL);
    const uint32_t *w = m.words;
    m.entry_count = w[1]; m.global_count = w[2]; m.override_count = w[3]; m.io_count = w[4]; m.use_count = w[5];
    w += BGN_REFLECT_HEADER_WORDS;
    m.entries = (const BgnEntry *)w;     w += m.entry_count * (sizeof(BgnEntry) / 4);
    m.globals = (const BgnGlobal *)w;    w += m.global_count * (sizeof(BgnGlobal) / 4);
    m.overrides = (const BgnOverride *)w; w += m.override_count * (sizeof(BgnOverride) / 4);
    m.ios = (const BgnIo *)w;            w += m.io_count * (sizeof(BgnIo) / 4);
    m.uses = w;                          w += m.use_count + m.words[7] * (sizeof(BgnPair) / 4);
    m.strings = (const char *)w;
    return m;
}

static BgnModule bgn_wgsl(const char *src) { return bgn_module_from(BGN_SRC_WGSL, 0, src, strlen(src)); }

static void bgn_module_free(BgnModule *m) {
    bgn.release(m->handle);
    free(m->error);
    free(m->words);
    memset(m, 0, sizeof *m);
}

typedef struct { const char *key; double value; } BgnConst;

/* One translated entry point. Slots are handed out in the order of the entry point's globals:
 * buffers, textures and samplers each count from 0, and a binding array takes a buffer slot. Sizes go to slot 30, immediates to 29. */
enum { BGN_TEST_SIZES_SLOT = 30, BGN_TEST_IMMEDIATES_SLOT = 29 };
typedef struct {
    bool ok;
    char *text;             /* MSL, or the error */
    char *name;             /* Metal function name */
    uint32_t workgroup[3], flags;
    uint32_t size_count, *sizes;         /* group, binding pairs */
    uint32_t threadgroup_count, *threadgroup;
    uint32_t *words;
} BgnMsl;

static BgnMsl bgn_msl(const BgnModule *m, const char *entry, uint32_t stage, uint32_t flags, const BgnConst *constants, uint32_t constant_count) {
    uint32_t req[7 + 7 * 64 + 4 * 32], n = 7, buffers = 0, textures = 0, samplers = 0, bindings = 0;
    char strings[1024];
    size_t strings_len = 0;
    for (uint32_t e = 0; e < m->entry_count; e++) {
        const BgnEntry *ep = &m->entries[e];
        if (ep->stage != stage || ep->name_len != strlen(entry) || memcmp(m->strings + ep->name_off, entry, ep->name_len)) continue;
        for (uint32_t u = 0; u < ep->use_count; u++) {
            const BgnGlobal *g = &m->globals[m->uses[ep->first_use + u]];
            if (g->kind == BGN_KIND_IMMEDIATES) continue;
            uint32_t *b = &req[n];
            b[0] = g->group; b[1] = g->binding;
            b[2] = b[3] = b[4] = 0xffffffffu;
            b[5] = g->kind == BGN_KIND_STORAGE_READ_WRITE;
            b[6] = g->array_count;
            if (g->array_count || g->kind <= BGN_KIND_STORAGE_READ_WRITE) b[2] = buffers++;
            else if (g->kind <= BGN_KIND_STORAGE_TEXTURE) b[3] = textures++;
            else b[4] = samplers++;
            n += 7;
            bindings++;
        }
    }
    for (uint32_t c = 0; c < constant_count; c++) {
        size_t len = strlen(constants[c].key);
        memcpy(strings + strings_len, constants[c].key, len);
        req[n++] = (uint32_t)strings_len;
        req[n++] = (uint32_t)len;
        memcpy(&req[n], &constants[c].value, 8);
        n += 2;
        strings_len += len;
    }
    req[0] = stage; req[1] = flags; req[2] = 3 << 8 | 1;
    req[3] = BGN_TEST_SIZES_SLOT; req[4] = BGN_TEST_IMMEDIATES_SLOT;
    req[5] = bindings; req[6] = constant_count;
    uint64_t h = bgn.translate(m->handle, (const uint8_t *)entry, strlen(entry), req, n, (const uint8_t *)strings, strings_len);
    BgnMsl r = {0};
    r.ok = bgn.ok(h);
    r.text = h ? bgn_text(h) : strdup(bgn.last_trap_msg());
    if (r.ok) {
        uint32_t *w = r.words = bgn_words(h, NULL);
        memcpy(r.workgroup, w + 1, 12);
        r.size_count = w[4]; r.threadgroup_count = w[5]; r.flags = w[6];
        r.sizes = w + 8;
        r.threadgroup = r.sizes + 2 * r.size_count;
        r.name = calloc(w[0] + 1, 1);
        memcpy(r.name, r.threadgroup + r.threadgroup_count, w[0]);
    }
    bgn.release(h);
    return r;
}

static void bgn_msl_free(BgnMsl *r) {
    free(r->text); free(r->name); free(r->words);
    memset(r, 0, sizeof *r);
}
#endif
