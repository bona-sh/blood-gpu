/* Private declarations of the Metal runtime behind webgpu.h and wgpu.h.
 *
 * Lifetime rule: recorded GPU work never retains what it uses. Every command encoder gets a serial;
 * an object whose last reference goes away is parked until every encoder that existed at that
 * moment has been executed or dropped (see life.m). */
#ifndef BGN_INTERNAL_H
#define BGN_INTERNAL_H
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <os/lock.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#pragma GCC visibility push(default) /* wgpu.h does not mark its functions */
#include <webgpu/webgpu.h>
#include <webgpu/wgpu.h>
#pragma GCC visibility pop
#include "bgn_shader.h"

#define BGN_VERSION 0x1d000101u /* wgpu-native v29.0.1.1 */
#define BGN_MAX_GROUPS 8
#define BGN_MAX_VBUFS 16
#define BGN_MAX_ATTRS 31
#define BGN_MAX_COLOR 8
#define BGN_BUFFER_SLOTS 31
#define BGN_TEXTURE_SLOTS 128
#define BGN_SAMPLER_SLOTS 16
#define BGN_MAX_IMMEDIATES 4096
#define BGN_NONE 0xffffffffu

#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)
#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))
#define MIN2(a, b) ((a) < (b) ? (a) : (b))
#define MAX2(a, b) ((a) > (b) ? (a) : (b))
#define ALIGN_UP(x, a) (((x) + ((a) - 1)) / (a) * (a))

/* Grows `ptr` (count `n`, capacity `cap`) so that one more element fits. */
#define BGN_GROW(ptr, n, cap)                                                                    \
    do {                                                                                         \
        if ((n) == (cap)) {                                                                      \
            (cap) = (cap) ? (cap) * 2 : 16;                                                      \
            (ptr) = bgn_realloc((ptr), (size_t)(cap) * sizeof *(ptr));                           \
        }                                                                                        \
    } while (0)

void *bgn_calloc(size_t n, size_t size);
void *bgn_realloc(void *p, size_t size);

/* ---- Text, logging, fatal errors (error.m) ------------------------------------------------- */
/* What the official library does on API misuse it cannot report: message, then abort. */
_Noreturn void bgn_panic(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#define NEED(x, what) do { if (unlikely(!(x))) bgn_panic("%s: invalid %s (NULL)", __func__, what); } while (0)
void bgn_log(WGPULogLevel level, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static inline size_t bgn_sv_len(WGPUStringView s) {
    return !s.data ? 0 : s.length == WGPU_STRLEN ? strlen(s.data) : s.length;
}
static inline WGPUStringView bgn_sv(const char *s) { return (WGPUStringView){s, s ? strlen(s) : 0}; }
char *bgn_sv_dup(WGPUStringView s); /* NULL when empty */
static inline const WGPUChainedStruct *bgn_chain(const void *next, uint32_t stype) {
    for (const WGPUChainedStruct *c = next; c; c = c->next)
        if ((uint32_t)c->sType == stype) return c;
    return NULL;
}

/* ---- Objects ------------------------------------------------------------------------------- */
typedef enum {
    BGN_ADAPTER, BGN_DEVICE, BGN_QUEUE, BGN_PIPELINE_LAYOUT, BGN_SHADER_MODULE, BGN_BIND_GROUP_LAYOUT,
    BGN_BIND_GROUP, BGN_COMMAND_BUFFER, BGN_RENDER_BUNDLE, BGN_RENDER_PIPELINE, BGN_COMPUTE_PIPELINE,
    BGN_QUERY_SET, BGN_BUFFER, BGN_TEXTURE, BGN_TEXTURE_VIEW, BGN_SAMPLER, BGN_SURFACE,
    BGN_COMMAND_ENCODER, BGN_RENDER_PASS, BGN_COMPUTE_PASS, BGN_BUNDLE_ENCODER, BGN_KIND_COUNT
} BgnKind;

typedef struct BgnObj {
    _Atomic uint32_t refs;
    uint8_t kind;
    bool error;              /* created by a failed call; any use is a validation error */
    _Atomic bool destroyed;  /* wgpu*Destroy was called */
    WGPUDevice device;       /* counted in device->inner */
    char *label;             /* or NULL */
    _Atomic uint64_t mark;   /* serial of the last encoder that listed this object */
    _Atomic uint64_t scope;  /* pass id << 8 | BGN_USE_* bits seen in that pass */
} BgnObj;

extern _Atomic int64_t bgn_live[BGN_KIND_COUNT]; /* for wgpuGenerateReport */
void *bgn_new(size_t size, BgnKind kind, WGPUDevice device, WGPUStringView label);
static inline void bgn_ref(void *obj) { atomic_fetch_add_explicit(&((BgnObj *)obj)->refs, 1, memory_order_relaxed); }
void bgn_unref(void *obj); /* NULL is fine */
bool bgn_try_ref(BgnObj *obj);
const char *bgn_kind_name(BgnKind kind);
static inline const char *bgn_label(const void *obj) {
    const char *l = ((const BgnObj *)obj)->label;
    return l ? l : "";
}

/* ---- Features and formats (format.m) -------------------------------------------------------- */
typedef struct { uint64_t w[2]; } BgnFeatures;
static inline int bgn_feature_bit(uint32_t f) {
    return f >= 1 && f < 64 ? (int)f : f > 0x30000 && f < 0x30040 ? 64 + (int)(f - 0x30000) : -1;
}
static inline bool bgn_has(const BgnFeatures *s, uint32_t f) {
    int b = bgn_feature_bit(f);
    return b >= 0 && (s->w[b / 64] >> (b % 64) & 1);
}

enum { /* BgnFormat.flags */
    FMT_RENDER = 1, FMT_BLEND = 2, FMT_FILTER = 4, FMT_MSAA = 8, FMT_RESOLVE = 16,
    FMT_ST_R = 32, FMT_ST_W = 64, FMT_ST_RW = 128
};
enum { ASPECT_COLOR = 1, ASPECT_DEPTH = 2, ASPECT_STENCIL = 4 };
typedef struct {
    const char *name;
    MTLPixelFormat mtl;
    uint8_t bw, bh;        /* block size in texels */
    uint8_t bytes;         /* per block; combined depth-stencil: 0 */
    uint8_t aspects;
    uint8_t sample;        /* WGPUTextureSampleType; Float = filterable */
    uint8_t cost, align;   /* render target byte cost and component alignment, 0 = not renderable */
    uint8_t comps;
    uint8_t flags;         /* guaranteed by WebGPU */
    uint8_t extra;         /* additional ones this adapter has (adapter-specific features) */
    uint32_t feature;      /* needed to use the format at all */
} BgnFormat;
const BgnFormat *bgn_format(WGPUTextureFormat f); /* NULL when unknown */
const char *bgn_format_name(WGPUTextureFormat f);
uint32_t bgn_format_flags(WGPUDevice d, WGPUTextureFormat f); /* FMT_* with the device's features */
bool bgn_samples_ok(WGPUDevice d, uint32_t count);            /* with a multisampled format */
WGPUTextureFormat bgn_format_srgb_flip(WGPUTextureFormat f);  /* the other member of an sRGB pair */
static inline bool bgn_format_compressed(const BgnFormat *f) { return f->bw > 1 || f->bh > 1; }
/* Bytes per block when copying one aspect; 0 when that aspect cannot be copied. */
uint32_t bgn_format_copy_bytes(WGPUTextureFormat f, uint32_t aspect);
uint32_t bgn_aspect_mask(const BgnFormat *f, WGPUTextureAspect a);

/* ---- Instance and adapter ------------------------------------------------------------------- */
struct WGPUInstanceImpl {
    _Atomic uint32_t refs;
    os_unfair_lock lock;
    WGPUDevice devices;    /* linked through device->next_in_instance */
    bool metal;            /* false when the caller excluded the Metal backend */
    bool check_indirect;   /* see indirect.m */
};
void bgn_instance_unref(WGPUInstance i);

struct WGPUAdapterImpl {
    BgnObj obj;
    WGPUInstance instance;
    __strong id<MTLDevice> mtl;
    BgnFeatures features;
    WGPULimits limits;
    WGPUNativeLimits native;
};

/* ---- Recording: one per command encoder, moves to the command buffer, then to the GPU -------- */
typedef struct {
    WGPUTexture tex;
    uint32_t mip, mips, layer, layers;
    uint8_t op;            /* INIT_* */
    uint8_t aspects;
} BgnInit;
enum { INIT_NEEDED = 0, INIT_WRITTEN = 1, INIT_DISCARDED = 2 };

/* The command buffer behind `at` others of the recording reads timestamps. */
typedef struct { uint32_t at; bool timed; /* the recording writes some before it */ } BgnWait;

typedef struct BgnRec {
    WGPUDevice device;
    __strong id<MTLCommandBuffer> cb;
    __strong id<MTLBlitCommandEncoder> blit;
    __strong id<MTLComputeCommandEncoder> compute;
    uint64_t serial;
    BgnObj **used; uint32_t nused, cused;
    BgnInit *inits; uint32_t ninits, cinits;
    BgnInit *discards; uint32_t ndiscards, cdiscards; /* attachments dropped, not cleared again yet */
    __strong NSMutableArray<id<MTLCommandBuffer>> *before; /* run in front of cb; the last one is still open */
    __strong NSMutableArray<NSString *> *groups;      /* open debug groups of cb */
    __strong id<MTLComputeCommandEncoder> check;      /* in the last of `before` */
    __strong id<MTLBuffer> args; uint32_t nargs, cargs; /* checked indirect arguments */
    __unsafe_unretained id<MTLBuffer> run_src; uint32_t run_first, run; /* arguments not given to `check` yet */
    bool wrote_indirect;   /* since the last split, some buffer with INDIRECT usage */
    bool timed;            /* since the last of `waits`, some pass writes timestamps */
    bool waited;           /* cb is the last of `waits`, and no pass has written timestamps since */
    BgnWait *waits; uint32_t nwaits, cwaits;
    char *err;             /* first validation error, reported by wgpuCommandEncoderFinish */
    struct BgnRec *next;
} BgnRec;

typedef struct BgnHeld {
    __unsafe_unretained id<MTLCommandBuffer> cb; /* has its place in the queue; its recording can't finish before it */
    struct BgnHeld *next;
} BgnHeld;

typedef struct BgnSubmission {
    uint64_t index;
    BgnHeld *held;         /* to commit when it has finished; guarded by the device's `life` */
    _Atomic uint32_t remaining;
    BgnRec *recs;
    struct BgnSubmission *next;
} BgnSubmission;

typedef struct BgnChunk {
    __strong id<MTLBuffer> buf;
    uint8_t *ptr;
    uint64_t size, used, last_submit;
    struct BgnChunk *next;
} BgnChunk;

typedef struct {
    WGPUBuffer buffer;     /* referenced */
    WGPUMapMode mode;
    uint64_t offset, size, submit;
    WGPUBufferMapCallbackInfo cb;
    WGPUMapAsyncStatus status;
    const char *message;
} BgnMap;
typedef struct { WGPUQueueWorkDoneCallbackInfo cb; uint64_t submit; } BgnDone;

struct WGPUQueueImpl { BgnObj obj; };

typedef struct { WGPUErrorFilter filter; WGPUErrorType type; char *message; } BgnScope;
typedef struct { uint64_t tag; void *ptr; enum { GRAVE_OBJECT, GRAVE_ID, GRAVE_MTL } what; } BgnGrave;

struct WGPUDeviceImpl {
    _Atomic uint32_t refs;   /* held by the user */
    _Atomic uint32_t inner;  /* live objects and running work, plus one while refs > 0 */
    WGPUInstance instance;
    WGPUDevice next_in_instance;
    char *label;
    __strong id<MTLDevice> mtl;
    __strong id<MTLCommandQueue> mq;
    BgnFeatures features;
    WGPULimits limits;
    WGPUNativeLimits native;
    struct WGPUQueueImpl queue;

    WGPUDeviceLostCallbackInfo lost_cb;
    WGPUUncapturedErrorCallbackInfo error_cb;
    bool has_error_cb, abort_on_lost;
    _Atomic bool lost;           /* no new work is accepted */
    _Atomic bool lost_reported;

    os_unfair_lock err_lock;
    BgnScope *scopes; uint32_t nscopes, cscopes;

    os_unfair_lock life;         /* everything down to `free_recs` */
    uint64_t serial, oldest;     /* last serial given out; oldest one still running */
    uint8_t *epochs;             /* ring: done flag of serial s at s % cepochs */
    uint32_t cepochs;
    BgnGrave *graves; uint32_t grave_head, ngraves, cgraves; /* ring */
    BgnSubmission *running, **running_tail;
    BgnRec *free_recs;
    pthread_mutex_t done_lock;
    pthread_cond_t done_cond;
    _Atomic uint64_t completed;  /* every submission up to here has finished */
    _Atomic(char *) gpu_error;   /* set by a failed command buffer, reported by bgn_deliver */
    _Atomic bool gpu_failed;     /* set after it; results can't be trusted any more */

    pthread_mutex_t qlock;       /* queue timeline: everything down to `dones` */
    _Atomic uint64_t submitted;
    uint64_t timed;              /* last submission that writes timestamps */
    BgnRec *pending;             /* writes that go in front of the next submit */
    uint64_t pending_bytes;
    BgnChunk *chunks, *chunk;    /* all; the one being filled */
    __strong id<MTLBuffer> zeros, scratch;
    BgnMap *maps; uint32_t nmaps, cmaps;
    BgnDone *dones; uint32_t ndones, cdones;

    os_unfair_lock cache_lock;   /* deduplicated state, everything below */
    WGPUBindGroupLayout layouts; /* weak, linked through next */
    __strong NSMutableDictionary *samplers, *depth_states, *libraries;
    __strong id<MTLDepthStencilState> no_depth;
    __strong id<MTLComputePipelineState> check, unwritten; /* indirect.m */
};
void bgn_device_unref_inner(WGPUDevice d);
static inline bool bgn_feature(WGPUDevice d, uint32_t f) { return bgn_has(&d->features, f); }

/* ---- Errors (error.m) ------------------------------------------------------------------------ */
void bgn_report(WGPUDevice d, WGPUErrorType type, char *message /* malloc'd, taken */);
/* "Validation Error ... In FN, label = 'L' ... message" */
void bgn_error(WGPUDevice d, const char *fn, const char *label, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
void bgn_error_typed(WGPUDevice d, WGPUErrorType type, const char *fn, const char *label, const char *fmt, ...) __attribute__((format(printf, 5, 6)));
void bgn_device_lose(WGPUDevice d, WGPUDeviceLostReason reason, const char *message);
/* False, after reporting, when the device no longer works. */
bool bgn_alive(WGPUDevice d, const char *fn, const char *label);
char *bgn_format_text(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* ---- Lifetime and the queue (life.m, queue.m) ------------------------------------------------ */
void bgn_retire(WGPUDevice d, void *obj);     /* BgnObj with no references left */
void bgn_retire_id(WGPUDevice d, id object);  /* a Metal object recorded work may still use */
void bgn_retire_mtl(void *obj);               /* `mtl` of a destroyed buffer or texture; another thread may be recording with it */
uint64_t bgn_epoch_begin(WGPUDevice d);
void bgn_epoch_end(WGPUDevice d, uint64_t serial);
void bgn_free_object(BgnObj *o);              /* runs the destructor */
BgnRec *bgn_rec_new(WGPUDevice d);            /* fresh Metal command buffer and serial */
void bgn_rec_drop(WGPUDevice d, BgnRec *r);   /* never committed */
void bgn_rec_recycle(WGPUDevice d, BgnRec *r);
void bgn_rec_close(BgnRec *r);                /* ends any open blit or compute encoder */
id<MTLBlitCommandEncoder> bgn_rec_blit(BgnRec *r);
void bgn_rec_use_slow(BgnRec *r, BgnObj *o);
/* indirect.m. Both return the offset in r->args of what the call must read instead. */
uint64_t bgn_args_dispatch(BgnRec *r, id<MTLComputeCommandEncoder> e, WGPUBuffer b, uint64_t offset); /* replaces the pipeline and buffers 29 and 30 */
uint64_t bgn_args_draw(BgnRec *r, WGPUBuffer b, uint64_t offset, bool indexed, uint64_t first, uint64_t instances);
void bgn_args_flush(BgnRec *r);
void bgn_zero_unwritten(BgnRec *r, id<MTLBuffer> b, uint64_t offset, uint32_t n); /* resolved timestamps */
void bgn_args_end(BgnRec *r);
void bgn_rec_split(BgnRec *r);                /* continues in a new Metal command buffer */
void bgn_rec_wait_timestamps(BgnRec *r);      /* what follows sees the timestamps of every earlier pass */
static inline void bgn_rec_use(BgnRec *r, void *obj) {
    BgnObj *o = obj;
    if (atomic_load_explicit(&o->mark, memory_order_relaxed) != r->serial) bgn_rec_use_slow(r, o);
}
void bgn_rec_init(BgnRec *r, WGPUTexture t, uint32_t aspects, uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers, uint8_t op);
void bgn_clear_plane(BgnRec *r, WGPUTexture t, uint32_t mip, uint32_t plane); /* of a 3D color texture */
void bgn_flush_discards(BgnRec *r);           /* clears what a later reader could see */

BgnRec *bgn_pending(WGPUDevice d);            /* qlock held */
void bgn_flush_pending(WGPUDevice d);         /* qlock held: commits pending writes on their own */
void bgn_wait_for(WGPUDevice d, uint64_t submission);
void bgn_deliver(WGPUDevice d);               /* runs due map and work-done callbacks, no locks held */
void bgn_queue_free(WGPUDevice d);
/* The validation shared by all copies between linear data and textures. NULL when valid. */
typedef struct { uint32_t bytes_per_row, rows; uint64_t needed; uint32_t aspects, blocks_w, blocks_h; WGPUExtent3D physical; } BgnCopyInfo;
char *bgn_check_linear_copy(WGPUDevice d, const WGPUTexelCopyTextureInfo *t, const WGPUTexelCopyBufferLayout *l, uint64_t size, const WGPUExtent3D *e, bool to_texture, bool queue, BgnCopyInfo *out);
MTLBlitOption bgn_blit_option(WGPUTexture t, uint32_t aspects);

/* Zeroes texture subresources with whatever Metal offers for the format. Closes open encoders. */
void bgn_clear_texture(WGPUDevice d, BgnRec *r, WGPUTexture t, uint32_t aspects, uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers);
/* qlock held: applies one init action to the texture's state, clearing in the pending writes. */
void bgn_apply_init(WGPUDevice d, const BgnInit *i);

/* ---- Resources (resource.m) ------------------------------------------------------------------ */
enum { MAP_NONE = 0, MAP_PENDING = 1, MAP_ACTIVE = 2 };
struct WGPUBufferImpl {
    BgnObj obj;
    __strong id<MTLBuffer> mtl;
    WGPUBufferUsage usage;
    uint64_t size;
    _Atomic uint64_t last_submit;     /* last submission that uses it */
    _Atomic bool pending_write;       /* the pending writes touch it */
    /* guarded by the device's qlock */
    uint8_t map_state;
    WGPUMapMode map_mode;
    uint64_t map_offset, map_size;
    uint8_t *map_ptr;                 /* start of the buffer's bytes as the CPU sees them */
    __strong id<MTLBuffer> map_staging; /* mappedAtCreation without map usage */
};

struct WGPUTextureImpl {
    BgnObj obj;
    __strong id<MTLTexture> mtl;
    WGPUTextureUsage usage;
    WGPUTextureDimension dim;
    WGPUTextureFormat format;
    const BgnFormat *fmt;
    WGPUExtent3D size;
    uint32_t mips, samples;
    WGPUTextureFormat *view_formats; uint32_t nview_formats;
    _Atomic uint32_t uninit;          /* number of subresources still to be zeroed */
    uint8_t *init;                    /* per mip * layers + layer: aspects that hold data; qlock */
    WGPUSurface surface;              /* set for a swapchain image; only a tag, may be gone */
    __strong id<CAMetalDrawable> drawable;
    _Atomic bool rendered;
};
static inline void bgn_rec_wrote(BgnRec *r, WGPUBuffer b) { if (b->usage & WGPUBufferUsage_Indirect) r->wrote_indirect = true; }
static inline uint32_t bgn_layers(WGPUTexture t) { return t->dim == WGPUTextureDimension_3D ? 1 : t->size.depthOrArrayLayers; }
static inline uint32_t bgn_mip(uint32_t v, uint32_t mip) { return MAX2(v >> mip, 1u); }

struct WGPUTextureViewImpl {
    BgnObj obj;
    WGPUTexture tex;                  /* referenced */
    __strong id<MTLTexture> mtl;      /* nil when the texture can only be an attachment */
    WGPUTextureFormat format;
    WGPUTextureViewDimension dim;
    WGPUTextureUsage usage;
    uint32_t aspects, mip, mips, layer, layers;
};

struct WGPUSamplerImpl {
    BgnObj obj;
    __strong id<MTLSamplerState> mtl;
    bool filtering, comparison;
};

struct WGPUQuerySetImpl {
    BgnObj obj;
    WGPUQueryType type;
    uint32_t count;
    __strong id<MTLBuffer> buf;                 /* occlusion: one u64 each */
    __strong id<MTLCounterSampleBuffer> samples; /* timestamps, see bgn_rec_wait_timestamps */
};

/* ---- Bindings and pipelines (binding.m, pipeline.m) ------------------------------------------- */
typedef struct {
    uint32_t binding, count;          /* count 0: not an array */
    uint32_t kind;                    /* BGN_KIND_* */
    WGPUShaderStage vis;
    bool dynamic;
    uint64_t min_size;
    uint32_t sample_type, view_dim, multisampled, format, access;
    uint32_t dyn_index;               /* among the group's dynamic entries */
} BgnBinding;
struct WGPUBindGroupLayoutImpl {
    BgnObj obj;
    BgnBinding *e; uint32_t n;        /* sorted by binding */
    uint32_t ndyn;
    uint32_t nbuf[3], ntex[3], nsmp[3]; /* Metal slots per stage (naga stage numbers) */
    bool exclusive;                   /* made for one automatic pipeline layout */
    WGPUBindGroupLayout next;
};
int bgn_layout_find(WGPUBindGroupLayout l, uint32_t binding);
WGPUBindGroupLayout bgn_layout_make(WGPUDevice d, BgnBinding *e, uint32_t n, bool exclusive, WGPUStringView label);

struct WGPUPipelineLayoutImpl {
    BgnObj obj;
    WGPUBindGroupLayout groups[BGN_MAX_GROUPS]; /* NULL = hole */
    uint32_t ngroups, immediates;
    uint8_t buf[BGN_MAX_GROUPS][3], tex[BGN_MAX_GROUPS][3], smp[BGN_MAX_GROUPS][3]; /* first slot */
    uint8_t sizes_slot[3];
};
WGPUPipelineLayout bgn_pipeline_layout_make(WGPUDevice d, const char *fn, WGPUBindGroupLayout const *groups, uint32_t n, uint32_t immediates, WGPUStringView label);

typedef struct { __unsafe_unretained id<MTLBuffer> mtl; uint64_t offset; uint32_t dyn; /* index or NONE */ } BgnBufBind;
typedef struct { WGPUTextureView view; uint8_t use; } BgnTexUse;
typedef struct { WGPUBuffer buffer; uint8_t use; } BgnBufUse;
typedef struct { uint64_t limit; uint32_t binding, align; } BgnDyn; /* largest valid offset */
struct WGPUBindGroupImpl {
    BgnObj obj;
    WGPUBindGroupLayout layout;       /* referenced */
    BgnBufBind *bufs[3];
    __unsafe_unretained id<MTLTexture> *texs[3];
    __unsafe_unretained id<MTLSamplerState> *smps[3];
    uint64_t *sizes;                  /* per layout entry: bytes bound, 0 for non-buffers */
    BgnDyn *dyn;
    BgnTexUse *tex_uses; uint32_t ntex_uses;   /* referenced */
    BgnBufUse *buf_uses; uint32_t nbuf_uses;   /* referenced */
    WGPUSampler *smp_uses; uint32_t nsmp_uses; /* referenced */
    bool writes, writes_indirect, has_arrays;
    __strong NSMutableArray *arrays;  /* argument buffers */
};
enum { /* what a pass does with a resource */
    USE_SAMPLED = 1, USE_STORAGE_READ = 2, USE_STORAGE_RW = 4, USE_ATTACH_RO = 8, USE_ATTACH = 16,
    USE_UNIFORM = 32, USE_FIXED = 64 /* vertex, index, indirect */, USE_STORAGE_W = 128
};
#define USE_WRITES (USE_STORAGE_RW | USE_STORAGE_W | USE_ATTACH)

struct WGPUShaderModuleImpl {
    BgnObj obj;
    uint64_t handle;
    uint32_t checks;                  /* BGN_TRANSLATE_* */
    uint32_t *words;
    const BgnEntry *entries; uint32_t nentries;
    const BgnGlobal *globals; uint32_t nglobals;
    const BgnOverride *overrides; uint32_t noverrides;
    const BgnIo *ios;
    const uint32_t *uses;
    const BgnPair *pairs; uint32_t npairs;
    const char *strings;
};

typedef struct { uint16_t group, entry; } BgnSizeRef;
enum { BGN_NO_GROUP = 0xff, BGN_VERTEX_BUFFER = 0xfe }; /* a size the shader declares but doesn't use; `entry` is a vertex buffer's index */
typedef struct {
    BgnSizeRef sizes[BGN_BUFFER_SLOTS]; uint32_t nsizes;
    uint32_t tg_sizes[31]; uint32_t ntg; /* 31: as many as Metal has */
    uint32_t wg[3];
    bool uses_immediates;
    uint8_t sizes_slot;
} BgnStageInfo;
typedef struct { uint16_t group, entry; uint64_t size; } BgnLateSize; /* checked when drawing */

struct WGPUComputePipelineImpl {
    BgnObj obj;
    WGPUPipelineLayout layout;        /* referenced */
    __strong id<MTLComputePipelineState> pso;
    BgnStageInfo cs;
    MTLSize wg;
    BgnLateSize *late; uint32_t nlate;
};
typedef struct { uint64_t stride, last_end; bool instance; } BgnVertexLayout;
struct WGPURenderPipelineImpl {
    BgnObj obj;
    WGPUPipelineLayout layout;        /* referenced */
    __strong id<MTLRenderPipelineState> pso;
    __strong id<MTLDepthStencilState> ds;
    BgnStageInfo vs, fs;
    bool has_fs;
    MTLPrimitiveType prim;
    MTLCullMode cull;
    MTLWinding winding;
    MTLTriangleFillMode fill;
    MTLDepthClipMode clip;
    float bias, bias_slope, bias_clamp;
    bool strip;
    WGPUIndexFormat strip_format;
    BgnVertexLayout vb[BGN_MAX_VBUFS]; uint32_t nvb; uint32_t vb_used; /* with attributes */ uint32_t vb_needed; /* must be set, and big enough */
    BgnLateSize *late; uint32_t nlate;
    bool writes_depth, writes_stencil;
    WGPUTextureFormat color[BGN_MAX_COLOR]; uint32_t ncolor;
    WGPUTextureFormat depth;
    uint32_t samples;
};

/* ---- Encoders (encoder.m, render.m, compute.m) ------------------------------------------------ */
struct WGPUCommandBufferImpl { BgnObj obj; BgnRec *rec; };
struct WGPUCommandEncoderImpl {
    BgnObj obj;
    BgnRec *rec;                      /* NULL once finished */
    BgnObj *open;                     /* the pass being recorded */
    bool finished;
    uint32_t debug_depth;
};
/* Records the first error of an encoder; it is reported when the encoder is finished. */
void bgn_rec_error(BgnRec *r, const char *fn, const char *label, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
/* Common start of every encoder-level command. NULL when the command must be ignored. */
BgnRec *bgn_encoder_rec(WGPUCommandEncoder e, const char *fn);
/* True when `o` can be used with this device; records the error otherwise. */
bool bgn_check(BgnRec *r, const char *fn, const void *o);
bool bgn_check_timestamps(BgnRec *r, const char *fn, WGPUDevice d, const WGPUPassTimestampWrites *t);

typedef struct { const void *obj; uint32_t mip, mips, layer, layers, aspects; uint8_t use, seen; } BgnScopeUse; /* seen: all uses of obj so far */
typedef struct { BgnScopeUse *t; uint32_t n, cap; uint32_t *hash, nhash, hashed; uint64_t id, floor; } BgnScopeList;
/* Usage scope tracking: false after recording a conflict. */
void bgn_scope_begin(BgnScopeList *s);
void bgn_scope_end(BgnScopeList *s);
static inline void bgn_scope_free(BgnScopeList *s) { bgn_scope_end(s); free(s->t); free(s->hash); }
bool bgn_scope_texture(BgnScopeList *s, BgnRec *r, const char *fn, WGPUTexture t, uint32_t aspects, uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers, uint8_t use);
bool bgn_scope_buffer(BgnScopeList *s, BgnRec *r, const char *fn, WGPUBuffer b, uint8_t use);

typedef struct {                      /* what the Metal encoder currently has bound for one stage */
    const void *buf[BGN_BUFFER_SLOTS]; uint64_t off[BGN_BUFFER_SLOTS];
    const void *tex[BGN_TEXTURE_SLOTS];
    const void *smp[BGN_SAMPLER_SLOTS];
    uint32_t sizes[BGN_BUFFER_SLOTS]; uint32_t nsizes; uint8_t sizes_slot;
} BgnSlots;
typedef struct {                      /* bind groups and immediates as the API sees them */
    WGPUBindGroup bg[BGN_MAX_GROUPS];
    uint32_t dyn[BGN_MAX_GROUPS][16];
    WGPUPipelineLayout layout;        /* the one `applied` is for */
    WGPUBindGroup applied[BGN_MAX_GROUPS];
    uint32_t dirty;                   /* DIRTY_* */
    uint8_t imm[BGN_MAX_IMMEDIATES];
} BgnBindings;
/* `mtl` stays usable while recording even if the buffer is destroyed meanwhile; submitting is what fails then. */
typedef struct { WGPUBuffer b; __unsafe_unretained id<MTLBuffer> mtl; uint64_t offset, size; } BgnVertexBinding;
#define DIRTY_GROUPS 0xffu
enum { DIRTY_IMM = 1 << 8, DIRTY_PIPE = 1 << 9, DIRTY_VB = 1 << 10, DIRTY_IB = 1 << 11 };
/* Lists a bind group's resources in the recording. */
bool bgn_use_group(BgnRec *r, const char *fn, WGPUBindGroup g);
bool bgn_scope_group(BgnScopeList *s, BgnRec *r, const char *fn, WGPUBindGroup g);
/* Lists a buffer after checking that it is usable and has `need` among its usages. */
bool bgn_use_buffer(BgnRec *r, const char *fn, WGPUBuffer b, WGPUBufferUsage need, const char *need_name);
bool bgn_set_group(BgnBindings *b, BgnRec *r, const char *fn, uint32_t index, WGPUBindGroup g, size_t n, const uint32_t *offsets);
bool bgn_set_immediates(BgnBindings *b, BgnRec *r, const char *fn, WGPUPipelineLayout l, uint32_t offset, const void *data, size_t size);
void bgn_layout_changed(BgnBindings *b, WGPUPipelineLayout l);
/* Checks that every group the layout needs is bound and compatible, and late buffer sizes. */
bool bgn_check_groups(BgnBindings *b, BgnRec *r, const char *fn, WGPUPipelineLayout l, const BgnLateSize *late, uint32_t nlate);

struct WGPUComputePassEncoderImpl {
    BgnObj obj;
    WGPUCommandEncoder parent;        /* referenced */
    BgnRec *rec;                      /* NULL once ended */
    bool end_error;                   /* another End is an error: it was called, or the pass never began */
    __unsafe_unretained id<MTLComputeCommandEncoder> enc;
    WGPUComputePipeline pipe;
    uint32_t debug_depth;
    BgnScopeList scope;
    bool timed;                       /* has a Metal encoder of its own for its timestamps */
    BgnSlots s;
    BgnBindings b;
};

typedef struct {                      /* render pass or bundle attachment signature */
    WGPUTextureFormat color[BGN_MAX_COLOR]; uint32_t ncolor;
    WGPUTextureFormat depth;
    uint32_t samples;
} BgnTargets;

struct WGPURenderPassEncoderImpl {    /* also the validation state of a bundle encoder (enc nil) */
    BgnObj obj;
    WGPUCommandEncoder parent;        /* referenced */
    BgnRec *rec;                      /* NULL once ended */
    bool end_error;                   /* another End is an error: it was called, or the pass never began */
    __strong id<MTLRenderCommandEncoder> enc;
    BgnTargets targets;
    bool depth_ro, stencil_ro;
    uint32_t width, height;
    WGPURenderPipeline pipe;
    BgnVertexBinding vb[BGN_MAX_VBUFS];
    WGPUBuffer ib; __unsafe_unretained id<MTLBuffer> ib_mtl; uint64_t ib_offset, ib_size; WGPUIndexFormat ib_format;
    uint64_t vertex_limit, instance_limit, index_limit;
    uint32_t vertex_slot, instance_slot;
    uint32_t debug_depth;
    WGPUQuerySet occlusion; uint32_t query; uint8_t *query_used;
    BgnScopeList scope;
    struct { WGPUTextureView view; uint32_t slice; bool discard; uint32_t aspects; } att[2 * BGN_MAX_COLOR + 2];
    uint32_t natt;
    /* last values given to Metal */
    __unsafe_unretained id<MTLRenderPipelineState> m_pso;
    __unsafe_unretained id<MTLDepthStencilState> m_ds;
    uint8_t m_cull, m_wind, m_fill, m_clip;
    float m_bias[3];
    uint32_t m_stencil;
    BgnSlots s[2];
    BgnBindings b;
};
/* Why this device can't bind the storage texture, if it can't. */
char *bgn_storage_problem(WGPUDevice d, const BgnBinding *e);
void bgn_render_state_init(WGPURenderPassEncoder p);

typedef struct BgnCmd BgnCmd;
struct WGPURenderBundleImpl {
    BgnObj obj;
    BgnTargets targets;
    bool depth_ro, stencil_ro;
    BgnCmd *cmds; uint32_t ncmds;
    uint8_t *data;
    BgnObj **used; uint32_t nused;    /* referenced */
};
struct WGPURenderBundleEncoderImpl {
    BgnObj obj;
    WGPURenderPassEncoder state;
    BgnRec rec;                       /* only used, err; never a Metal command buffer */
    bool depth_ro, stencil_ro, finished;
    BgnCmd *cmds; uint32_t ncmds, ccmds;
    uint8_t *data; uint32_t ndata, cdata;
    uint32_t nref;                    /* entries of rec.used that are referenced */
};

struct WGPUSurfaceImpl {
    BgnObj obj;
    pthread_mutex_t lock;
    __strong CAMetalLayer *layer;
    WGPUDevice device;                /* configured with, counted in inner */
    WGPUSurfaceConfiguration config;
    WGPUTextureFormat view_formats[8]; uint32_t nview_formats;
    WGPUTexture current;              /* acquired and not presented, referenced */
};

/* Destructors, called by bgn_free_object. */
void bgn_buffer_free(WGPUBuffer b);
void bgn_texture_free(WGPUTexture t);
void bgn_view_free(WGPUTextureView v);
void bgn_sampler_free(WGPUSampler s);
void bgn_query_set_free(WGPUQuerySet q);
void bgn_bind_group_free(WGPUBindGroup g);
void bgn_bind_group_layout_free(WGPUBindGroupLayout l);
void bgn_pipeline_layout_free(WGPUPipelineLayout l);
void bgn_shader_module_free(WGPUShaderModule m);
void bgn_render_pipeline_free(WGPURenderPipeline p);
void bgn_compute_pipeline_free(WGPUComputePipeline p);
void bgn_bundle_free(WGPURenderBundle b);
void bgn_bundle_encoder_free(WGPURenderBundleEncoder e);
void bgn_command_encoder_free(WGPUCommandEncoder e);
void bgn_command_buffer_free(WGPUCommandBuffer c);
void bgn_render_pass_free(WGPURenderPassEncoder p);
void bgn_compute_pass_free(WGPUComputePassEncoder p);
void bgn_surface_free(WGPUSurface s);
void bgn_adapter_free(WGPUAdapter a);
#endif
