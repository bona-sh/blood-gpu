/* Private interface between the Metal runtime (Objective-C) and the shader compiler (Blood).
 *
 * Blood side: pkg/wgpu_native/shader_service.blood, one @export per function here.
 * Every function may be called from any thread. The runtime calls blood_thread_enter() once per
 * thread before the first call, and never calls in with a lock held that a callback could need.
 * All integers are little-endian u32 words unless noted. Strings are UTF-8, not NUL-terminated.
 * A thread with less than 6 MB of free stack must use bgn_shader_stack.h to compile.
 * Blood slices `[T]` / `mut [T]` cross the C ABI as (pointer, size_t length in elements).
 */
#ifndef BGN_SHADER_H
#define BGN_SHADER_H
#include <stddef.h>
#include <stdint.h>

/* ---- Modules ---------------------------------------------------------------------------- */
enum { BGN_SRC_WGSL = 0, BGN_SRC_SPIRV = 1, BGN_SRC_GLSL = 2 };
/* naga stage numbering used everywhere in this header. */
enum { BGN_STAGE_VERTEX = 0, BGN_STAGE_FRAGMENT = 1, BGN_STAGE_COMPUTE = 2 };

/* What the shader may use: the bits of naga 29's `valid::Capabilities`, which wgpu derives from the
 * device's features. A WGSL `enable` that needs a missing one is refused too. */
#define BGN_CAP_IMMEDIATES                    (1ull << 0)
#define BGN_CAP_FLOAT64                       (1ull << 1)
#define BGN_CAP_PRIMITIVE_INDEX               (1ull << 2)
#define BGN_CAP_TEXTURE_BINDING_ARRAY         (1ull << 3)   /* sampled textures and samplers */
#define BGN_CAP_BUFFER_BINDING_ARRAY          (1ull << 4)
#define BGN_CAP_STORAGE_TEXTURE_BINDING_ARRAY (1ull << 5)
#define BGN_CAP_STORAGE_BUFFER_BINDING_ARRAY  (1ull << 6)
#define BGN_CAP_CLIP_DISTANCE                 (1ull << 7)
#define BGN_CAP_STORAGE_16BIT_NORM            (1ull << 9)
#define BGN_CAP_MULTIVIEW                     (1ull << 10)
#define BGN_CAP_EARLY_DEPTH_TEST              (1ull << 11)
#define BGN_CAP_MULTISAMPLED_SHADING          (1ull << 12)
#define BGN_CAP_RAY_QUERY                     (1ull << 13)
#define BGN_CAP_DUAL_SOURCE_BLENDING          (1ull << 14)
#define BGN_CAP_CUBE_ARRAY                    (1ull << 15)
#define BGN_CAP_INT64                         (1ull << 16)
#define BGN_CAP_SUBGROUP                      (1ull << 17)
#define BGN_CAP_SUBGROUP_BARRIER              (1ull << 18)
#define BGN_CAP_SUBGROUP_VERTEX               (1ull << 19)
#define BGN_CAP_INT64_ATOMIC_MIN_MAX          (1ull << 20)
#define BGN_CAP_INT64_ATOMIC_ALL_OPS          (1ull << 21)
#define BGN_CAP_FLOAT32_ATOMIC                (1ull << 22)
#define BGN_CAP_TEXTURE_ATOMIC                (1ull << 23)
#define BGN_CAP_TEXTURE_INT64_ATOMIC          (1ull << 24)
#define BGN_CAP_FLOAT16                       (1ull << 26)
#define BGN_CAP_TEXTURE_EXTERNAL              (1ull << 27)
#define BGN_CAP_FLOAT16_IN_FLOAT32            (1ull << 28)
#define BGN_CAP_BARYCENTRICS                  (1ull << 29)
#define BGN_CAP_NON_UNIFORM_TEXTURE_ARRAY         (1ull << 32)
#define BGN_CAP_NON_UNIFORM_BUFFER_ARRAY          (1ull << 33)
#define BGN_CAP_NON_UNIFORM_STORAGE_TEXTURE_ARRAY (1ull << 34)
#define BGN_CAP_NON_UNIFORM_STORAGE_BUFFER_ARRAY  (1ull << 35)
#define BGN_CAP_COOPERATIVE_MATRIX            (1ull << 36)
#define BGN_CAP_PER_VERTEX                    (1ull << 37)
#define BGN_CAP_DRAW_INDEX                    (1ull << 39)
#define BGN_CAP_MEMORY_COHERENT               (1ull << 41)
#define BGN_CAP_MEMORY_VOLATILE               (1ull << 42)

/* Parse and validate. `stage` is only read for GLSL. Always returns a non-zero result handle;
 * bgn_result_ok() says whether it holds a module or an error message. A module result is
 * reference-free: it stays valid until bgn_result_release(), and may be read by many threads. */
uint64_t bgn_module_create(uint32_t source_kind, uint32_t stage, uint64_t capabilities, const uint8_t *src, size_t src_len);

/* ---- Results (used by both module_create and translate) ----------------------------------- */
uint32_t bgn_result_ok(uint64_t result);            /* 1 = success, 0 = error or stale handle */
uint64_t bgn_result_text_len(uint64_t result);      /* error text, or MSL source for translate */
uint64_t bgn_result_text_copy(uint64_t result, uint8_t *out, size_t out_len);  /* bytes copied */
uint64_t bgn_result_words_len(uint64_t result);     /* reflection words, see below */
uint64_t bgn_result_words_copy(uint64_t result, uint32_t *out, size_t out_len);/* words copied */
void     bgn_result_release(uint64_t result);

/* ---- Module reflection words ---------------------------------------------------------------
 * [0] version (1)            [1] entry count E       [2] global count G   [3] override count O
 * [4] io count I             [5] use count U         [6] string byte count S
 * [7] pair count P
 * then E*BgnEntry, G*BgnGlobal, O*BgnOverride, I*BgnIo, U*u32 (index into globals), P*BgnPair,
 * then S string bytes padded to a word. String offsets are byte offsets into that blob. */
#define BGN_REFLECT_VERSION 1u
#define BGN_REFLECT_HEADER_WORDS 8u

typedef struct {
    uint32_t name_off, name_len, stage;
    uint32_t workgroup[3];           /* compute; before overrides are applied, 0 if overridden */
    uint32_t first_io, io_count;     /* into the io array */
    uint32_t first_use, use_count;   /* globals this entry point reaches, through calls too */
    uint32_t flags;                  /* BGN_ENTRY_* */
} BgnEntry;
enum { BGN_ENTRY_WRITES_DEPTH = 1, BGN_ENTRY_WRITES_SAMPLE_MASK = 2, BGN_ENTRY_USES_IMMEDIATES = 4 };
#define BGN_ENTRY_BUILTIN_INPUTS 8       /* from this bit on, one for each inter-stage variable that the built-in inputs of a fragment stage take */

typedef struct {
    uint32_t name_off, name_len;
    uint32_t group, binding;         /* 0xffffffff for an immediate-data (push constant) global */
    uint32_t kind;                   /* BGN_KIND_* */
    uint32_t min_size;               /* bytes a bound buffer must have (runtime array counts 1) */
    uint32_t has_runtime_array;      /* arrayLength / bounds checks need the bound size */
    uint32_t view_dimension;         /* WGPUTextureViewDimension value */
    uint32_t sample_type;            /* WGPUTextureSampleType value; Float means filterable
                                        only if used with a filtering sampler, see flags */
    uint32_t multisampled;
    uint32_t storage_format;         /* WGPUTextureFormat value */
    uint32_t storage_access;         /* WGPUStorageTextureAccess value */
    uint32_t array_count;            /* binding_array<T, N>: N, 0xffffffff runtime, 0 not one */
    uint32_t flags;                  /* BGN_GLOBAL_* */
} BgnGlobal;
enum {
    BGN_KIND_UNIFORM = 1, BGN_KIND_STORAGE_READ = 2, BGN_KIND_STORAGE_READ_WRITE = 3,
    BGN_KIND_TEXTURE = 4, BGN_KIND_STORAGE_TEXTURE = 5, BGN_KIND_SAMPLER = 6,
    BGN_KIND_COMPARISON_SAMPLER = 7, BGN_KIND_IMMEDIATES = 8, BGN_KIND_ACCELERATION_STRUCTURE = 9
};
enum { BGN_GLOBAL_SAMPLED_WITH_FILTERING = 1 };  /* textureSample* on it, not only textureLoad */

typedef struct {
    uint32_t name_off, name_len;
    uint32_t id;                     /* @id(n), or 0xffffffff */
    uint32_t type;                   /* 0 bool, 1 i32, 2 u32, 3 f32, 4 f16 */
    uint32_t has_default;
} BgnOverride;

typedef struct {
    uint32_t is_output, location;
    uint32_t scalar;                 /* 1 sint, 2 uint, 3 float */
    uint32_t components;             /* 1..4 */
    uint32_t interpolation;          /* 0 perspective, 1 linear, 2 flat */
    uint32_t sampling;               /* 0 default/center, 1 centroid, 2 sample, 3 first, 4 either */
    uint32_t blend_src;              /* 0 or 1; 0xffffffff when absent */
} BgnIo;

typedef struct { uint32_t entry, texture, sampler; } BgnPair; /* the entry point samples this global with that one */

/* ---- Translation to Metal ------------------------------------------------------------------
 * `req` is a word stream:
 * [0] stage   [1] flags (BGN_TRANSLATE_*)   [2] Metal language version (major << 8 | minor)
 * [3] sizes buffer slot (0xffffffff none)   [4] immediates buffer slot (0xffffffff none)
 * [5] binding count B   [6] constant count C
 * then B * { group, binding, buffer_slot, texture_slot, sampler_slot, writable, array_count }
 *      (unused slots 0xffffffff; a binding array takes only a buffer slot, for an argument buffer
 *      of array_count resource IDs),
 * then C * { key_off, key_len, value_lo, value_hi }   value is an f64 bit pattern; the key is an
 *      override's @id in decimal if it has one, otherwise its name.
 * With BGN_TRANSLATE_VERTEX_PULLING the rest, one per vertex buffer:
 *      { buffer_slot, stride, step (0 constant, 1 vertex, 2 instance), attribute count A },
 *      A * { location, offset, WGPUVertexFormat }.
 *      Strides, offsets of attributes of 4 bytes or more, and the buffer's bound offset must be multiples of 4;
 *      a constant buffer's stride is its size and may be any. */
enum {
    BGN_TRANSLATE_BOUNDS_CHECKS = 1,       /* what wgpu does by default: indexing, buffers
                                              and image loads clamp to the last element */
    BGN_TRANSLATE_LOOP_BOUNDS = 2,
    BGN_TRANSLATE_ZERO_WORKGROUP = 4,
    BGN_TRANSLATE_POINT_SIZE = 8,          /* vertex stage of a point-list pipeline */
    BGN_TRANSLATE_VERTEX_PULLING = 16,     /* the function reads the vertex buffers itself, as wgpu's
                                              do; indices past the end give zeros, not [[stage_in]] */
    BGN_TRANSLATE_VOLATILE_LOOPS = 32      /* with LOOP_BOUNDS: the slower guard, for a shader whose
                                              usual text crashes Apple's compiler */
};
uint64_t bgn_translate(uint64_t module,
                       const uint8_t *entry, size_t entry_len,
                       const uint32_t *req, size_t req_words,
                       const uint8_t *strings, size_t strings_len);
/* On success the text is the MSL source and the words are:
 * [0] function name length in bytes N   [1..3] workgroup size (after overrides)
 * [4] sizes count Z   [5] threadgroup memory count T   [6] flags (BGN_OUT_*)   [7] reserved
 * then Z * { group, binding }: what the runtime writes in the sizes buffer, one u32 byte size
 *      each, in this order; a group of 0xffffffff is a variable the shader doesn't use, any size,
 *      and 0xfffffffe the vertex buffer in slot `binding`,
 * then T * { byte size }: for setThreadgroupMemoryLength at index 0..T-1, already 16-aligned,
 * then the function name bytes padded to a word. */
enum { BGN_OUT_NEEDS_SIZES = 1, BGN_OUT_USES_IMMEDIATES = 2 };

/* ---- Runtime hooks the Blood cdylib header declares ---------------------------------------- */
int32_t blood_thread_enter(void);
void    blood_thread_leave(void);
#endif
