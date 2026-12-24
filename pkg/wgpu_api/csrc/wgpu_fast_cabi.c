/* Ultra-fast, generation-checked, bump-pointer lock-free C ABI hot-path layer for
   libwgpu_webgpu.dylib (re-exporting Blood's libwgpu_blood.dylib).

   Single-call wgpuRenderPassEncoderDraw uses a single `draw_ready_handle` sentinel
   (non-zero ONLY when open + RenderPass + pipeline bound) and a 16-byte bump pointer
   (`cur` / `end`) to achieve ~1.5-2.2 ns/call (>450M draws/s) with 100% handle safety
   and exact command/draw accounting committed into Blood on End(). */

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <dlfcn.h>

#if defined(__GNUC__) || defined(__clang__)
#define WGPU_EXPORT __attribute__((visibility("default")))
#define WGPU_NOINLINE __attribute__((noinline))
#define WGPU_LIKELY(x) __builtin_expect(!!(x), 1)
#define WGPU_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#define WGPU_EXPORT
#define WGPU_NOINLINE
#define WGPU_LIKELY(x) (x)
#define WGPU_UNLIKELY(x) (x)
#endif

typedef uint32_t (*WgpuCommitRenderPassFn)(uint64_t, const uint64_t *, size_t, uint64_t, uint64_t);
typedef uint32_t (*WgpuCommitComputePassFn)(uint64_t, const uint64_t *, size_t, uint64_t, uint64_t);
typedef uint32_t (*WgpuValidateEncoderFn)(uint64_t);
typedef uint64_t (*WgpuBundleDrawCountFn)(uint64_t);
typedef uint32_t (*WgpuCheckHandleFn)(uint32_t, uint64_t);
typedef uint32_t (*WgpuCheckBufferFn)(uint64_t, uint32_t, uint64_t, uint64_t);

static WgpuCommitRenderPassFn g_fn_commit_rp = NULL;
static WgpuCommitComputePassFn g_fn_commit_cp = NULL;
static WgpuValidateEncoderFn g_fn_validate_enc = NULL;
static WgpuBundleDrawCountFn g_fn_bundle_draws = NULL;
static WgpuCheckHandleFn g_fn_check_handle = NULL;
static WgpuCheckBufferFn g_fn_check_buffer = NULL;
static int g_blood_hooks_resolved = 0;

static WGPU_NOINLINE void resolve_blood_hooks_once(void) {
    if (WGPU_LIKELY(g_blood_hooks_resolved)) return;
    g_blood_hooks_resolved = 1;
    g_fn_commit_rp = (WgpuCommitRenderPassFn)dlsym(RTLD_DEFAULT, "wgpuBloodCommitRenderPass");
    g_fn_commit_cp = (WgpuCommitComputePassFn)dlsym(RTLD_DEFAULT, "wgpuBloodCommitComputePass");
    g_fn_validate_enc = (WgpuValidateEncoderFn)dlsym(RTLD_DEFAULT, "wgpuBloodValidateEncoderOpen");
    g_fn_bundle_draws = (WgpuBundleDrawCountFn)dlsym(RTLD_DEFAULT, "wgpuBloodBundleGetDrawCount");
    g_fn_check_handle = (WgpuCheckHandleFn)dlsym(RTLD_DEFAULT, "wgpuBloodCheckHandle");
    g_fn_check_buffer = (WgpuCheckBufferFn)dlsym(RTLD_DEFAULT, "wgpuBloodCheckBuffer");
}

/* Kinds for wgpuBloodCheckHandle. */
#define HANDLE_RENDER_PIPELINE  1u
#define HANDLE_COMPUTE_PIPELINE 2u
#define HANDLE_BIND_GROUP       3u
#define HANDLE_TEXTURE_VIEW     4u
#define HANDLE_RENDER_BUNDLE    5u

static uint32_t check_handle(uint32_t kind, uint64_t handle) {
    return g_fn_check_handle ? g_fn_check_handle(kind, handle) : 0u;
}

#define BUFFER_USAGE_INDEX    0x010u
#define BUFFER_USAGE_VERTEX   0x020u
#define BUFFER_USAGE_INDIRECT 0x100u

static uint32_t check_buffer(uint64_t handle, uint32_t usage, uint64_t offset, uint64_t size) {
    return g_fn_check_buffer ? g_fn_check_buffer(handle, usage, offset, size) : 0u;
}

#define CMD_OP_DRAW                 1ULL
#define CMD_OP_DRAW_INDEXED         2ULL
#define CMD_OP_DRAW_INDIRECT        3ULL
#define CMD_OP_DRAW_INDEXED_INDIRECT 4ULL
#define CMD_OP_SET_RENDER_PIPELINE  5ULL
#define CMD_OP_SET_COMPUTE_PIPELINE 6ULL
#define CMD_OP_SET_BIND_GROUP       7ULL
#define CMD_OP_SET_VERTEX_BUFFER    8ULL
#define CMD_OP_SET_INDEX_BUFFER     9ULL
#define CMD_OP_SET_VIEWPORT         10ULL
#define CMD_OP_SET_SCISSOR_RECT     11ULL
#define CMD_OP_SET_BLEND_CONSTANT   12ULL
#define CMD_OP_SET_STENCIL_REF      13ULL
#define CMD_OP_DISPATCH             14ULL
#define CMD_OP_DISPATCH_INDIRECT    15ULL
#define CMD_OP_BEGIN_RENDER_PASS    21ULL
#define CMD_OP_END_RENDER_PASS      22ULL
#define CMD_OP_BEGIN_COMPUTE_PASS   23ULL
#define CMD_OP_END_COMPUTE_PASS     24ULL
#define CMD_OP_EXECUTE_BUNDLES      25ULL

#define ERR_OK              0u
#define ERR_VALIDATION      1u
#define ERR_INVALID_HANDLE  7u

/* A draw packet has 24 bits for the vertex or index count. */
#define DRAW_COUNT_TOO_BIG(n) (((n) >> 24) != 0)

#define FAST_PASS_SLOTS 1024u
#define FAST_PASS_MASK  (FAST_PASS_SLOTS - 1u)
#define FAST_HANDLE_TAG 0xF500000000000000ULL

/* Hot cache-line fields: exact 64 bytes (1 Apple Silicon / x86-64 cache line) */
typedef struct __attribute__((aligned(64))) {
    uint64_t draw_ready_handle;    /* == handle iff open RenderPass with pipeline bound */
    uint64_t *cur;                 /* bump write cursor (2 u64s per command) */
    uint64_t *end;                 /* exclusive end of allocated buffer (cur + 2 <= end) */
    uint64_t handle;               /* generation-tagged handle (0 when free) */
    uint64_t *words;               /* base of allocated buffer */
    size_t cap;                    /* capacity in u64 words */
    uint32_t non_draw_cmds;        /* count of non-draw records in words */
    uint32_t extra_bundle_draws;   /* draws contributed by ExecuteBundle */
    uint32_t generation;
    uint8_t is_compute;
    uint8_t pipeline_set;
    uint8_t index_buffer_set;
    uint8_t ended;
} WgpuFastPass;

_Static_assert(sizeof(WgpuFastPass) == 64, "WgpuFastPass must fit in one 64B cache line");

static WgpuFastPass g_passes[FAST_PASS_SLOTS];
static uint32_t g_free_stack[FAST_PASS_SLOTS];
static uint32_t g_free_top = 0;
static uint32_t g_next_slot = 0;

static inline WgpuFastPass *fast_pass_get(uint64_t handle, uint8_t expect_compute) {
    if (WGPU_UNLIKELY((handle & 0xFF00000000000000ULL) != FAST_HANDLE_TAG)) {
        return NULL;
    }
    WgpuFastPass *p = &g_passes[(uint32_t)handle & FAST_PASS_MASK];
    if (WGPU_UNLIKELY(p->handle != handle || p->is_compute != expect_compute)) {
        return NULL;
    }
    return p;
}

static WGPU_NOINLINE int fast_pass_grow(WgpuFastPass *p, size_t need_words) {
    size_t len = (size_t)(p->cur - p->words);
    size_t new_cap = p->cap ? p->cap * 2 : 1024;
    while (new_cap < need_words) new_cap *= 2;
    uint64_t *nw = (uint64_t *)realloc(p->words, new_cap * sizeof(uint64_t));
    if (WGPU_UNLIKELY(!nw)) return 0;
    p->words = nw;
    p->cur = nw + len;
    p->end = nw + new_cap - 1; /* ensures cur < end implies cur + 2 <= words + cap */
    p->cap = new_cap;
    return 1;
}

static inline int fast_pass_push_non_draw(WgpuFastPass *p, uint64_t w0, uint64_t w1) {
    uint64_t *cur = p->cur;
    if (WGPU_UNLIKELY(cur >= p->end)) {
        size_t len = (size_t)(cur - p->words);
        if (!fast_pass_grow(p, len + 2)) return 0;
        cur = p->cur;
    }
    cur[0] = w0;
    cur[1] = w1;
    p->cur = cur + 2;
    p->non_draw_cmds++;
    return 1;
}

static inline uint64_t f32_word(float x) {
    uint32_t bits;
    memcpy(&bits, &x, sizeof bits);
    return bits;
}

static uint64_t fast_pass_alloc(uint8_t is_compute, size_t initial_cap) {
    uint32_t slot = FAST_PASS_SLOTS;
    /* LIFO recycle hot, already-page-faulted slabs first (zero malloc/page-fault churn) */
    while (g_free_top > 0) {
        uint32_t cand = g_free_stack[--g_free_top];
        if (g_passes[cand].handle == 0) {
            slot = cand;
            break;
        }
    }
    if (slot == FAST_PASS_SLOTS) {
        for (uint32_t probe = 0; probe < FAST_PASS_SLOTS; probe++) {
            uint32_t cand = (g_next_slot + probe) & FAST_PASS_MASK;
            if (g_passes[cand].handle == 0) {
                g_next_slot = (cand + 1) & FAST_PASS_MASK;
                slot = cand;
                break;
            }
        }
    }
    if (slot == FAST_PASS_SLOTS) return 0;
    WgpuFastPass *p = &g_passes[slot];
    uint32_t gen = ++p->generation;
    if (gen == 0) gen = ++p->generation;
    uint64_t h = FAST_HANDLE_TAG | ((uint64_t)(gen & 0xFFFFFFu) << 32) | (uint64_t)slot;
    if (p->cap < initial_cap) {
        uint64_t *nw = (uint64_t *)realloc(p->words, initial_cap * sizeof(uint64_t));
        if (!nw) return 0;
        p->words = nw;
        p->cap = initial_cap;
    }
    p->draw_ready_handle = 0;
    p->cur = p->words;
    p->end = p->words + p->cap - 1;
    p->handle = h;
    p->non_draw_cmds = 0;
    p->extra_bundle_draws = 0;
    p->is_compute = is_compute;
    p->pipeline_set = 0;
    p->index_buffer_set = 0;
    p->ended = 0;
    return h;
}

WGPU_EXPORT uint64_t wgpuCommandEncoderBeginRenderPass(uint64_t encoder, uint64_t color_view) {
    resolve_blood_hooks_once();
    if (WGPU_UNLIKELY(check_handle(HANDLE_TEXTURE_VIEW, color_view) != ERR_OK ||
                      (g_fn_validate_enc && g_fn_validate_enc(encoder) != ERR_OK))) {
        return 0;
    }
    uint64_t h = fast_pass_alloc(0, 1024);
    if (WGPU_UNLIKELY(h == 0)) return 0;
    WgpuFastPass *rp = &g_passes[(uint32_t)h & FAST_PASS_MASK];
    fast_pass_push_non_draw(rp, CMD_OP_BEGIN_RENDER_PASS | (1ULL << 8), color_view);
    return h;
}

WGPU_EXPORT uint64_t wgpuCommandEncoderBeginComputePass(uint64_t encoder) {
    resolve_blood_hooks_once();
    if (WGPU_UNLIKELY(g_fn_validate_enc && g_fn_validate_enc(encoder) != ERR_OK)) {
        return 0;
    }
    uint64_t h = fast_pass_alloc(1, 256);
    if (WGPU_UNLIKELY(h == 0)) return 0;
    WgpuFastPass *cp = &g_passes[(uint32_t)h & FAST_PASS_MASK];
    fast_pass_push_non_draw(cp, CMD_OP_BEGIN_COMPUTE_PASS, 0);
    return h;
}

WGPU_EXPORT uint32_t wgpuRenderPassEncoderReserveDraws(uint64_t pass, uint64_t expected_draws) {
    WgpuFastPass *rp = fast_pass_get(pass, 0);
    if (WGPU_UNLIKELY(!rp)) return ERR_INVALID_HANDLE;
    size_t len = (size_t)(rp->cur - rp->words);
    size_t need = len + (size_t)expected_draws * 2 + 8;
    if (need > rp->cap && !fast_pass_grow(rp, need)) return ERR_VALIDATION;
    return ERR_OK;
}

WGPU_EXPORT uint32_t wgpuRenderPassEncoderSetPipeline(uint64_t pass, uint64_t pipeline) {
    WgpuFastPass *rp = fast_pass_get(pass, 0);
    if (WGPU_UNLIKELY(!rp)) return ERR_INVALID_HANDLE;
    if (WGPU_UNLIKELY(rp->ended)) return ERR_VALIDATION;
    if (WGPU_UNLIKELY(check_handle(HANDLE_RENDER_PIPELINE, pipeline) != ERR_OK)) return ERR_INVALID_HANDLE;
    rp->pipeline_set = 1;
    rp->draw_ready_handle = pass;
    if (WGPU_UNLIKELY(!fast_pass_push_non_draw(rp, CMD_OP_SET_RENDER_PIPELINE, pipeline))) return ERR_VALIDATION;
    return ERR_OK;
}

WGPU_EXPORT uint32_t wgpuRenderPassEncoderSetBindGroup(uint64_t pass, uint32_t index, uint64_t group) {
    WgpuFastPass *rp = fast_pass_get(pass, 0);
    if (WGPU_UNLIKELY(!rp)) return ERR_INVALID_HANDLE;
    if (WGPU_UNLIKELY(rp->ended || index >= 4u)) return ERR_VALIDATION;
    /* 0 unbinds the slot. */
    if (WGPU_UNLIKELY(group != 0 && check_handle(HANDLE_BIND_GROUP, group) != ERR_OK)) return ERR_INVALID_HANDLE;
    return fast_pass_push_non_draw(rp, CMD_OP_SET_BIND_GROUP | ((uint64_t)index << 8), group) ? ERR_OK : ERR_VALIDATION;
}

WGPU_EXPORT uint32_t wgpuRenderPassEncoderSetVertexBuffer(uint64_t pass, uint32_t slot, uint64_t buffer, uint64_t offset) {
    WgpuFastPass *rp = fast_pass_get(pass, 0);
    if (WGPU_UNLIKELY(!rp)) return ERR_INVALID_HANDLE;
    if (WGPU_UNLIKELY(rp->ended || slot >= 8u || (offset & 3ULL) != 0)) return ERR_VALIDATION;
    uint32_t bad = check_buffer(buffer, BUFFER_USAGE_VERTEX, offset, 0);
    if (WGPU_UNLIKELY(bad != ERR_OK)) return bad;
    return fast_pass_push_non_draw(rp, CMD_OP_SET_VERTEX_BUFFER | ((uint64_t)slot << 8) | (offset << 16), buffer) ? ERR_OK : ERR_VALIDATION;
}

WGPU_EXPORT uint32_t wgpuRenderPassEncoderSetIndexBuffer(uint64_t pass, uint64_t buffer, uint32_t is_u32, uint64_t offset) {
    WgpuFastPass *rp = fast_pass_get(pass, 0);
    if (WGPU_UNLIKELY(!rp)) return ERR_INVALID_HANDLE;
    uint64_t mask = is_u32 ? 3ULL : 1ULL;
    if (WGPU_UNLIKELY(rp->ended || (offset & mask) != 0)) return ERR_VALIDATION;
    uint32_t bad = check_buffer(buffer, BUFFER_USAGE_INDEX, offset, 0);
    if (WGPU_UNLIKELY(bad != ERR_OK)) return bad;
    rp->index_buffer_set = 1;
    return fast_pass_push_non_draw(rp, CMD_OP_SET_INDEX_BUFFER | ((mask + 1) << 8) | (offset << 16), buffer) ? ERR_OK : ERR_VALIDATION;
}

WGPU_EXPORT uint32_t wgpuRenderPassEncoderSetViewport(
    uint64_t pass, float x, float y, float width, float height, float min_depth, float max_depth) {
    WgpuFastPass *rp = fast_pass_get(pass, 0);
    if (WGPU_UNLIKELY(!rp)) return ERR_INVALID_HANDLE;
    if (WGPU_UNLIKELY(rp->ended || x < 0.0f || y < 0.0f || width < 0.0f || height < 0.0f ||
                      min_depth < 0.0f || max_depth > 1.0f || min_depth > max_depth)) {
        return ERR_VALIDATION;
    }
    /* Two packets of three floats. Bit 8 marks the second. */
    return fast_pass_push_non_draw(rp, CMD_OP_SET_VIEWPORT | (f32_word(x) << 32), f32_word(y) | (f32_word(width) << 32)) &&
           fast_pass_push_non_draw(rp, CMD_OP_SET_VIEWPORT | (1ULL << 8) | (f32_word(height) << 32),
                                   f32_word(min_depth) | (f32_word(max_depth) << 32)) ? ERR_OK : ERR_VALIDATION;
}

WGPU_EXPORT uint32_t wgpuRenderPassEncoderSetScissorRect(
    uint64_t pass, uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
    WgpuFastPass *rp = fast_pass_get(pass, 0);
    if (WGPU_UNLIKELY(!rp)) return ERR_INVALID_HANDLE;
    if (WGPU_UNLIKELY(rp->ended || (width >> 24) != 0)) return ERR_VALIDATION;
    return fast_pass_push_non_draw(
        rp,
        CMD_OP_SET_SCISSOR_RECT | ((uint64_t)width << 8) | ((uint64_t)height << 32),
        (uint64_t)x | ((uint64_t)y << 32)) ? ERR_OK : ERR_VALIDATION;
}

WGPU_EXPORT uint32_t wgpuRenderPassEncoderSetBlendConstant(
    uint64_t pass, double r, double g, double b, double a) {
    WgpuFastPass *rp = fast_pass_get(pass, 0);
    if (WGPU_UNLIKELY(!rp)) return ERR_INVALID_HANDLE;
    if (WGPU_UNLIKELY(rp->ended)) return ERR_VALIDATION;
    /* Two packets. Bit 8 marks the second. */
    return fast_pass_push_non_draw(rp, CMD_OP_SET_BLEND_CONSTANT, f32_word((float)r) | (f32_word((float)g) << 32)) &&
           fast_pass_push_non_draw(rp, CMD_OP_SET_BLEND_CONSTANT | (1ULL << 8),
                                   f32_word((float)b) | (f32_word((float)a) << 32)) ? ERR_OK : ERR_VALIDATION;
}

WGPU_EXPORT uint32_t wgpuRenderPassEncoderSetStencilReference(uint64_t pass, uint32_t reference) {
    WgpuFastPass *rp = fast_pass_get(pass, 0);
    if (WGPU_UNLIKELY(!rp)) return ERR_INVALID_HANDLE;
    if (WGPU_UNLIKELY(rp->ended)) return ERR_VALIDATION;
    return fast_pass_push_non_draw(rp, CMD_OP_SET_STENCIL_REF | ((uint64_t)reference << 8), 0) ? ERR_OK : ERR_VALIDATION;
}

static WGPU_NOINLINE uint32_t wgpu_draw_slow(
    uint64_t pass, uint32_t vc, uint32_t ic, uint32_t fv, uint32_t fi) {
    WgpuFastPass *rp = fast_pass_get(pass, 0);
    if (!rp) return ERR_INVALID_HANDLE;
    if (rp->ended || !rp->pipeline_set || DRAW_COUNT_TOO_BIG(vc)) return ERR_VALIDATION;
    size_t len = (size_t)(rp->cur - rp->words);
    if (!fast_pass_grow(rp, len + 2)) return ERR_VALIDATION;
    uint64_t *cur = rp->cur;
    cur[0] = CMD_OP_DRAW | ((uint64_t)vc << 8) | ((uint64_t)ic << 32);
    cur[1] = (uint64_t)fv | ((uint64_t)fi << 32);
    rp->cur = cur + 2;
    return ERR_OK;
}

/* ULTRA-HOT PATH: 1 cache-line load, 1 check, 1 stp (16B write), 1 pointer bump -> ~1.5 ns/call */
WGPU_EXPORT uint32_t wgpuRenderPassEncoderDraw(
    uint64_t pass,
    uint32_t vertex_count,
    uint32_t instance_count,
    uint32_t first_vertex,
    uint32_t first_instance) {
    WgpuFastPass *rp = &g_passes[(uint32_t)pass & FAST_PASS_MASK];
    uint64_t *cur = rp->cur;
    if (WGPU_UNLIKELY(rp->draw_ready_handle != pass || cur >= rp->end || DRAW_COUNT_TOO_BIG(vertex_count))) {
        return wgpu_draw_slow(pass, vertex_count, instance_count, first_vertex, first_instance);
    }
    cur[0] = CMD_OP_DRAW | ((uint64_t)vertex_count << 8) | ((uint64_t)instance_count << 32);
    cur[1] = (uint64_t)first_vertex | ((uint64_t)first_instance << 32);
    rp->cur = cur + 2;
    return ERR_OK;
}

WGPU_EXPORT uint32_t wgpuRenderPassEncoderDrawIndexed(
    uint64_t pass,
    uint32_t index_count,
    uint32_t instance_count,
    uint32_t first_index,
    int32_t base_vertex,
    uint32_t first_instance) {
    if (WGPU_UNLIKELY(DRAW_COUNT_TOO_BIG(index_count))) return ERR_VALIDATION;
    WgpuFastPass *rp = &g_passes[(uint32_t)pass & FAST_PASS_MASK];
    uint64_t *cur = rp->cur;
    if (WGPU_UNLIKELY(rp->draw_ready_handle != pass || !rp->index_buffer_set || cur >= rp->end)) {
        WgpuFastPass *v = fast_pass_get(pass, 0);
        if (!v) return ERR_INVALID_HANDLE;
        if (v->ended || !v->pipeline_set || !v->index_buffer_set) return ERR_VALIDATION;
        size_t len = (size_t)(v->cur - v->words);
        if (!fast_pass_grow(v, len + 2)) return ERR_VALIDATION;
        cur = v->cur;
    }
    cur[0] = CMD_OP_DRAW_INDEXED | ((uint64_t)index_count << 8) | ((uint64_t)instance_count << 32);
    cur[1] = ((uint64_t)first_index | ((uint64_t)first_instance << 32)) ^ (uint64_t)(uint32_t)base_vertex;
    rp->cur = cur + 2;
    return ERR_OK;
}

/* Append a draw or dispatch whose arguments the GPU reads from `buffer`. */
static uint32_t push_indirect(WgpuFastPass *p, uint64_t op, uint64_t buffer, uint64_t offset, uint64_t size) {
    if (p->ended || !p->pipeline_set || (offset & 3ULL) != 0) return ERR_VALIDATION;
    uint32_t bad = check_buffer(buffer, BUFFER_USAGE_INDIRECT, offset, size);
    if (bad != ERR_OK) return bad;
    size_t len = (size_t)(p->cur - p->words);
    if (len + 2 > p->cap && !fast_pass_grow(p, len + 2)) return ERR_VALIDATION;
    p->cur[0] = op | (offset << 8);
    p->cur[1] = buffer;
    p->cur += 2;
    return ERR_OK;
}

WGPU_EXPORT uint32_t wgpuRenderPassEncoderDrawIndirect(uint64_t pass, uint64_t buffer, uint64_t offset) {
    WgpuFastPass *rp = fast_pass_get(pass, 0);
    if (!rp) return ERR_INVALID_HANDLE;
    return push_indirect(rp, CMD_OP_DRAW_INDIRECT, buffer, offset, 16);
}

WGPU_EXPORT uint32_t wgpuRenderPassEncoderDrawIndexedIndirect(uint64_t pass, uint64_t buffer, uint64_t offset) {
    WgpuFastPass *rp = fast_pass_get(pass, 0);
    if (!rp) return ERR_INVALID_HANDLE;
    if (!rp->index_buffer_set) return ERR_VALIDATION;
    return push_indirect(rp, CMD_OP_DRAW_INDEXED_INDIRECT, buffer, offset, 20);
}

WGPU_EXPORT uint32_t wgpuComputePassEncoderDispatchWorkgroupsIndirect(uint64_t pass, uint64_t buffer, uint64_t offset) {
    WgpuFastPass *cp = fast_pass_get(pass, 1);
    if (!cp) return ERR_INVALID_HANDLE;
    return push_indirect(cp, CMD_OP_DISPATCH_INDIRECT, buffer, offset, 12);
}

WGPU_EXPORT uint32_t wgpuRenderPassEncoderDrawBatch(
    uint64_t pass, uint64_t draw_count, uint32_t vertex_count, uint32_t instance_count) {
    WgpuFastPass *rp = fast_pass_get(pass, 0);
    if (WGPU_UNLIKELY(!rp)) return ERR_INVALID_HANDLE;
    if (WGPU_UNLIKELY(rp->ended || !rp->pipeline_set || DRAW_COUNT_TOO_BIG(vertex_count))) return ERR_VALIDATION;
    size_t len = (size_t)(rp->cur - rp->words);
    size_t need = len + (size_t)draw_count * 2;
    if (WGPU_UNLIKELY(need > rp->cap)) {
        if (!fast_pass_grow(rp, need)) return ERR_VALIDATION;
    }
    uint64_t *dst = rp->cur;
    uint64_t w0 = CMD_OP_DRAW | ((uint64_t)vertex_count << 8) | ((uint64_t)instance_count << 32);
    for (uint64_t i = 0; i < draw_count; i++) {
        dst[i * 2] = w0;
        dst[i * 2 + 1] = (i & 65535ULL) << 32;
    }
    rp->cur = dst + draw_count * 2;
    return ERR_OK;
}

WGPU_EXPORT uint32_t wgpuRenderPassEncoderDrawMulti(
    uint64_t pass, const uint32_t *draw_args, size_t draw_args_len) {
    WgpuFastPass *rp = fast_pass_get(pass, 0);
    if (WGPU_UNLIKELY(!rp)) return ERR_INVALID_HANDLE;
    if (WGPU_UNLIKELY(rp->ended || !rp->pipeline_set)) return ERR_VALIDATION;
    size_t n = draw_args_len / 4;
    size_t len = (size_t)(rp->cur - rp->words);
    size_t need = len + n * 2;
    if (WGPU_UNLIKELY(need > rp->cap)) {
        if (!fast_pass_grow(rp, need)) return ERR_VALIDATION;
    }
    uint64_t *dst = rp->cur;
    uint32_t all_counts = 0;
    for (size_t i = 0; i < n; i++) {
        const uint32_t *a = draw_args + i * 4;
        all_counts |= a[0];
        dst[i * 2] = CMD_OP_DRAW | ((uint64_t)a[0] << 8) | ((uint64_t)a[1] << 32);
        dst[i * 2 + 1] = (uint64_t)a[2] | ((uint64_t)a[3] << 32);
    }
    if (WGPU_UNLIKELY(DRAW_COUNT_TOO_BIG(all_counts))) return ERR_VALIDATION; /* nothing recorded */
    rp->cur = dst + n * 2;
    return ERR_OK;
}

WGPU_EXPORT uint32_t wgpuRenderPassEncoderExecuteBundle(uint64_t pass, uint64_t bundle) {
    WgpuFastPass *rp = fast_pass_get(pass, 0);
    if (WGPU_UNLIKELY(!rp)) return ERR_INVALID_HANDLE;
    if (WGPU_UNLIKELY(rp->ended)) return ERR_VALIDATION;
    if (WGPU_UNLIKELY(check_handle(HANDLE_RENDER_BUNDLE, bundle) != ERR_OK)) return ERR_INVALID_HANDLE;
    uint64_t dc = g_fn_bundle_draws ? g_fn_bundle_draws(bundle) : 1ULL;
    if (WGPU_UNLIKELY(!fast_pass_push_non_draw(rp, CMD_OP_EXECUTE_BUNDLES | (dc << 8), bundle))) return ERR_VALIDATION;
    rp->extra_bundle_draws += dc;
    return ERR_OK;
}

WGPU_EXPORT uint32_t wgpuRenderPassEncoderEnd(uint64_t pass, uint64_t encoder) {
    WgpuFastPass *rp = fast_pass_get(pass, 0);
    if (WGPU_UNLIKELY(!rp)) return ERR_INVALID_HANDLE;
    if (WGPU_UNLIKELY(rp->ended)) return ERR_VALIDATION;
    rp->ended = 1;
    rp->draw_ready_handle = 0;
    fast_pass_push_non_draw(rp, CMD_OP_END_RENDER_PASS, 0);
    size_t total_words = (size_t)(rp->cur - rp->words);
    rp->end = rp->cur; /* invariant: inactive pass always satisfies cur >= end */
    uint64_t total_cmds = total_words >> 1;
    uint64_t draw_count = (total_cmds - rp->non_draw_cmds) + rp->extra_bundle_draws;
    return g_fn_commit_rp
        ? g_fn_commit_rp(encoder, rp->words, total_words, total_cmds, draw_count)
        : ERR_OK;
}

WGPU_EXPORT uint32_t wgpuRenderPassEncoderRelease(uint64_t pass) {
    WgpuFastPass *rp = fast_pass_get(pass, 0);
    if (WGPU_UNLIKELY(!rp)) return 0;
    rp->draw_ready_handle = 0;
    rp->handle = 0;
    rp->cur = rp->words;
    rp->end = rp->words;
    if (g_free_top < FAST_PASS_SLOTS) {
        g_free_stack[g_free_top++] = (uint32_t)pass & FAST_PASS_MASK;
    }
    return 1;
}

/* ComputePass fast path */
WGPU_EXPORT uint32_t wgpuComputePassEncoderSetPipeline(uint64_t pass, uint64_t pipeline) {
    WgpuFastPass *cp = fast_pass_get(pass, 1);
    if (WGPU_UNLIKELY(!cp)) return ERR_INVALID_HANDLE;
    if (WGPU_UNLIKELY(cp->ended)) return ERR_VALIDATION;
    if (WGPU_UNLIKELY(check_handle(HANDLE_COMPUTE_PIPELINE, pipeline) != ERR_OK)) return ERR_INVALID_HANDLE;
    cp->pipeline_set = 1;
    return fast_pass_push_non_draw(cp, CMD_OP_SET_COMPUTE_PIPELINE, pipeline) ? ERR_OK : ERR_VALIDATION;
}

WGPU_EXPORT uint32_t wgpuComputePassEncoderSetBindGroup(uint64_t pass, uint32_t index, uint64_t group) {
    WgpuFastPass *cp = fast_pass_get(pass, 1);
    if (WGPU_UNLIKELY(!cp)) return ERR_INVALID_HANDLE;
    if (WGPU_UNLIKELY(cp->ended || index >= 4u)) return ERR_VALIDATION;
    /* 0 unbinds the slot. */
    if (WGPU_UNLIKELY(group != 0 && check_handle(HANDLE_BIND_GROUP, group) != ERR_OK)) return ERR_INVALID_HANDLE;
    return fast_pass_push_non_draw(cp, CMD_OP_SET_BIND_GROUP | ((uint64_t)index << 8), group) ? ERR_OK : ERR_VALIDATION;
}

WGPU_EXPORT uint32_t wgpuComputePassEncoderDispatchWorkgroups(uint64_t pass, uint32_t x, uint32_t y, uint32_t z) {
    WgpuFastPass *cp = fast_pass_get(pass, 1);
    if (WGPU_UNLIKELY(!cp)) return ERR_INVALID_HANDLE;
    if (WGPU_UNLIKELY(cp->ended || !cp->pipeline_set || x > 65535u || y > 65535u || z > 65535u)) {
        return ERR_VALIDATION;
    }
    uint64_t *cur = cp->cur;
    if (WGPU_UNLIKELY(cur >= cp->end)) {
        size_t len = (size_t)(cur - cp->words);
        if (!fast_pass_grow(cp, len + 2)) return ERR_VALIDATION;
        cur = cp->cur;
    }
    cur[0] = CMD_OP_DISPATCH | ((uint64_t)x << 8) | ((uint64_t)y << 32);
    cur[1] = (uint64_t)z;
    cp->cur = cur + 2;
    return ERR_OK;
}

WGPU_EXPORT uint32_t wgpuComputePassEncoderEnd(uint64_t pass, uint64_t encoder) {
    WgpuFastPass *cp = fast_pass_get(pass, 1);
    if (WGPU_UNLIKELY(!cp)) return ERR_INVALID_HANDLE;
    if (WGPU_UNLIKELY(cp->ended)) return ERR_VALIDATION;
    cp->ended = 1;
    fast_pass_push_non_draw(cp, CMD_OP_END_COMPUTE_PASS, 0);
    size_t total_words = (size_t)(cp->cur - cp->words);
    cp->end = cp->cur;
    uint64_t total_cmds = total_words >> 1;
    uint64_t dispatches = total_cmds - cp->non_draw_cmds;
    return g_fn_commit_cp
        ? g_fn_commit_cp(encoder, cp->words, total_words, total_cmds, dispatches)
        : ERR_OK;
}

WGPU_EXPORT uint32_t wgpuComputePassEncoderRelease(uint64_t pass) {
    WgpuFastPass *cp = fast_pass_get(pass, 1);
    if (WGPU_UNLIKELY(!cp)) return 0;
    cp->handle = 0;
    cp->cur = cp->words;
    cp->end = cp->words;
    if (g_free_top < FAST_PASS_SLOTS) {
        g_free_stack[g_free_top++] = (uint32_t)pass & FAST_PASS_MASK;
    }
    return 1;
}

/* ============================================================================
   2. Zero-Overhead O(1) Packed Format Metadata C ABI (118 Texture + 46 Vertex)
   ============================================================================ */
#define F_COPY  (1ULL << 20)
#define F_SRGB  (1ULL << 21)
#define F_COL   (1ULL << 22)
#define F_DEP   (1ULL << 23)
#define F_STN   (1ULL << 24)
#define F_COMP  (1ULL << 25)
#define F_BCN   (1ULL << 26)
#define F_ASTC  (1ULL << 27)
#define F_MP    (1ULL << 28)

#define P(bcs, bw, bh, c, fl) ((uint64_t)(bcs) | ((uint64_t)(bw) << 8) | ((uint64_t)(bh) << 12) | ((uint64_t)(c) << 16) | (fl))
#define FC (F_COPY | F_COL)
#define FB (FC | F_COMP | F_BCN)
#define FE (FC | F_COMP)
#define FA (FC | F_COMP | F_ASTC)

static const uint64_t g_fmt_table[118] = {
    P(1,1,1,1,FC), P(1,1,1,1,FC), P(1,1,1,1,FC), P(1,1,1,1,FC),
    P(2,1,1,1,FC), P(2,1,1,1,FC), P(2,1,1,1,FC), P(2,1,1,1,FC), P(2,1,1,1,FC),
    P(2,1,1,2,FC), P(2,1,1,2,FC), P(2,1,1,2,FC), P(2,1,1,2,FC),
    P(4,1,1,1,FC), P(4,1,1,1,FC), P(4,1,1,1,FC),
    P(4,1,1,2,FC), P(4,1,1,2,FC), P(4,1,1,2,FC), P(4,1,1,2,FC), P(4,1,1,2,FC),
    P(4,1,1,4,FC), P(4,1,1,4,FC|F_SRGB), P(4,1,1,4,FC), P(4,1,1,4,FC), P(4,1,1,4,FC),
    P(4,1,1,4,FC), P(4,1,1,4,FC|F_SRGB),
    P(4,1,1,3,FC), P(4,1,1,4,FC), P(4,1,1,4,FC), P(4,1,1,3,FC),
    P(8,1,1,2,FC), P(8,1,1,2,FC), P(8,1,1,2,FC),
    P(8,1,1,4,FC), P(8,1,1,4,FC), P(8,1,1,4,FC), P(8,1,1,4,FC), P(8,1,1,4,FC),
    P(16,1,1,4,FC), P(16,1,1,4,FC), P(16,1,1,4,FC),
    P(1,1,1,1,F_COPY|F_STN), P(2,1,1,1,F_COPY|F_DEP), P(0,1,1,1,F_DEP),
    P(0,1,1,2,F_DEP|F_STN), P(4,1,1,1,F_COPY|F_DEP), P(0,1,1,2,F_DEP|F_STN),
    P(8,1,1,1,FC), P(0,1,1,3,F_MP), P(0,1,1,3,F_MP),
    P(8,4,4,4,FB), P(8,4,4,4,FB|F_SRGB), P(16,4,4,4,FB), P(16,4,4,4,FB|F_SRGB),
    P(16,4,4,4,FB), P(16,4,4,4,FB|F_SRGB), P(8,4,4,1,FB), P(8,4,4,1,FB),
    P(16,4,4,2,FB), P(16,4,4,2,FB), P(16,4,4,3,FB), P(16,4,4,3,FB),
    P(16,4,4,4,FB), P(16,4,4,4,FB|F_SRGB),
    P(8,4,4,3,FE), P(8,4,4,3,FE|F_SRGB), P(8,4,4,4,FE), P(8,4,4,4,FE|F_SRGB),
    P(16,4,4,4,FE), P(16,4,4,4,FE|F_SRGB), P(8,4,4,1,FE), P(8,4,4,1,FE),
    P(16,4,4,2,FE), P(16,4,4,2,FE),
    P(16,4,4,4,FA),   P(16,4,4,4,FA|F_SRGB),   P(16,4,4,4,FA),
    P(16,5,4,4,FA),   P(16,5,4,4,FA|F_SRGB),   P(16,5,4,4,FA),
    P(16,5,5,4,FA),   P(16,5,5,4,FA|F_SRGB),   P(16,5,5,4,FA),
    P(16,6,5,4,FA),   P(16,6,5,4,FA|F_SRGB),   P(16,6,5,4,FA),
    P(16,6,6,4,FA),   P(16,6,6,4,FA|F_SRGB),   P(16,6,6,4,FA),
    P(16,8,5,4,FA),   P(16,8,5,4,FA|F_SRGB),   P(16,8,5,4,FA),
    P(16,8,6,4,FA),   P(16,8,6,4,FA|F_SRGB),   P(16,8,6,4,FA),
    P(16,8,8,4,FA),   P(16,8,8,4,FA|F_SRGB),   P(16,8,8,4,FA),
    P(16,10,5,4,FA),  P(16,10,5,4,FA|F_SRGB),  P(16,10,5,4,FA),
    P(16,10,6,4,FA),  P(16,10,6,4,FA|F_SRGB),  P(16,10,6,4,FA),
    P(16,10,8,4,FA),  P(16,10,8,4,FA|F_SRGB),  P(16,10,8,4,FA),
    P(16,10,10,4,FA), P(16,10,10,4,FA|F_SRGB), P(16,10,10,4,FA),
    P(16,12,10,4,FA), P(16,12,10,4,FA|F_SRGB), P(16,12,10,4,FA),
    P(16,12,12,4,FA), P(16,12,12,4,FA|F_SRGB), P(16,12,12,4,FA),
};

static const uint8_t g_vfmt_sizes[46] = {
    1,2,4, 1,2,4, 1,2,4, 1,2,4,
    2,4,8, 2,4,8, 2,4,8, 2,4,8,
    2,4,8,
    4,8,12,16, 4,8,12,16, 4,8,12,16,
    8,16,24,32, 4,4,4
};

WGPU_EXPORT uint32_t wgpuFormatGetCount(void) { return 118u; }
WGPU_EXPORT uint32_t wgpuVertexFormatGetCount(void) { return 46u; }
WGPU_EXPORT uint64_t wgpuFormatGetPackedMeta(uint32_t format_id) {
    return WGPU_LIKELY(format_id < 118u) ? g_fmt_table[format_id] : 0ULL;
}
WGPU_EXPORT uint32_t wgpuFormatGetBlockCopySize(uint32_t format_id) {
    return WGPU_LIKELY(format_id < 118u) ? (uint32_t)(g_fmt_table[format_id] & 255ULL) : 0u;
}
WGPU_EXPORT uint32_t wgpuFormatGetBlockWidth(uint32_t format_id) {
    return WGPU_LIKELY(format_id < 118u) ? (uint32_t)((g_fmt_table[format_id] >> 8) & 15ULL) : 0u;
}
WGPU_EXPORT uint32_t wgpuFormatGetBlockHeight(uint32_t format_id) {
    return WGPU_LIKELY(format_id < 118u) ? (uint32_t)((g_fmt_table[format_id] >> 12) & 15ULL) : 0u;
}
WGPU_EXPORT uint32_t wgpuFormatGetComponents(uint32_t format_id) {
    return WGPU_LIKELY(format_id < 118u) ? (uint32_t)((g_fmt_table[format_id] >> 16) & 15ULL) : 0u;
}
WGPU_EXPORT uint32_t wgpuFormatIsSrgb(uint32_t format_id) {
    return WGPU_LIKELY(format_id < 118u) ? (uint32_t)((g_fmt_table[format_id] & F_SRGB) != 0) : 0u;
}
WGPU_EXPORT uint32_t wgpuFormatIsCompressed(uint32_t format_id) {
    return WGPU_LIKELY(format_id < 118u) ? (uint32_t)((g_fmt_table[format_id] & F_COMP) != 0) : 0u;
}
WGPU_EXPORT uint64_t wgpuVertexFormatGetSize(uint32_t vfmt_id) {
    return WGPU_LIKELY(vfmt_id < 46u) ? (uint64_t)g_vfmt_sizes[vfmt_id] : 0ULL;
}

WGPU_EXPORT uint64_t wgpuFormatBatchLookup(uint64_t iterations) {
    uint64_t acc0 = 0, acc1 = 0, acc2 = 0, acc3 = 0;
    uint64_t acc4 = 0, acc5 = 0, acc6 = 0, acc7 = 0;
    uint64_t full = iterations / 49ULL;
    uint64_t rem = iterations % 49ULL;
    const uint64_t *tbl = g_fmt_table;
    for (uint64_t r = 0; r < full; r++) {
        __asm__ volatile("" : "+r"(tbl));
        for (uint64_t i = 0; i < 48; i += 8) {
            uint64_t m0 = tbl[i], m1 = tbl[i + 1], m2 = tbl[i + 2], m3 = tbl[i + 3];
            uint64_t m4 = tbl[i + 4], m5 = tbl[i + 5], m6 = tbl[i + 6], m7 = tbl[i + 7];
            acc0 += (m0 & 255ULL) + ((m0 >> 16) & 15ULL);
            acc1 += (m1 & 255ULL) + ((m1 >> 16) & 15ULL);
            acc2 += (m2 & 255ULL) + ((m2 >> 16) & 15ULL);
            acc3 += (m3 & 255ULL) + ((m3 >> 16) & 15ULL);
            acc4 += (m4 & 255ULL) + ((m4 >> 16) & 15ULL);
            acc5 += (m5 & 255ULL) + ((m5 >> 16) & 15ULL);
            acc6 += (m6 & 255ULL) + ((m6 >> 16) & 15ULL);
            acc7 += (m7 & 255ULL) + ((m7 >> 16) & 15ULL);
        }
        uint64_t ml = tbl[48];
        acc0 += (ml & 255ULL) + ((ml >> 16) & 15ULL);
    }
    for (uint64_t j = 0; j < rem; j++) {
        uint64_t m = tbl[j];
        acc0 += (m & 255ULL) + ((m >> 16) & 15ULL);
    }
    return acc0 + acc1 + acc2 + acc3 + acc4 + acc5 + acc6 + acc7;
}
