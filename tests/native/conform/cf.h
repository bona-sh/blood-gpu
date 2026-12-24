/* API conformance: every check prints "group/name: outcome", with names and outcomes that don't
 * depend on time, addresses or error wording, so two libraries can be compared with diff. */
#ifndef CF_H
#define CF_H
#include "../common/bt.h"

typedef struct { const char *name; void (*fn)(uint32_t i); uint32_t count; /* 0 means 1 */ } CfCheck;
typedef struct {
    const char *name; const CfCheck *checks; uint32_t count;
    bool plain;       /* the device gets no optional features and default limits, new for every check */
} CfGroup;
#define CF_GROUP(ID, LIST, PLAIN) const CfGroup ID = {.name = &#ID[3], .checks = LIST, .count = sizeof LIST / sizeof LIST[0], .plain = PLAIN}

extern Bt g;                                   /* the device under test */
/* Opens a device. `all`: every feature and limit the adapter has. */
WGPUDevice cf_open_device(bool all);
/* Any other device. Prints the status under "request"; NULL when refused. */
WGPUDevice cf_request(WGPUDeviceDescriptor d);
bool cf_has(uint32_t feature);

/* ---- Output ---- */
void cf_name(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   /* names the running check; a crash is reported under it */
/* "group/name/sub: text", then the errors raised since the last line. sub may be NULL. */
void cf_out(const char *sub, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void cf_hex(const char *sub, const void *data, size_t bytes);               /* all of it when short, else a hash and the start */
void cf_floats(const char *sub, const float *v, size_t n);
void cf_expect(const char *sub, const void *got, const void *want, size_t bytes);
void cf_near(const char *sub, const float *got, const float *want, size_t n, float tolerance);
/* Errors raised since the last call or line: "none", "validation", "out-of-memory"... */
const char *cf_errors(void);
/* For checks that expect trouble: cf_at() before each call, then cf_result() prints one line saying
 * which calls raised errors ("validation at finish"). A crash is reported with the place too. */
void cf_at(const char *place);
void cf_result(void);
bool cf_pending_errors(void);                  /* errors waiting to be reported */
bool cf_failed(void);                          /* any error since the last call; clears them */

/* ---- Objects ---- */
enum { CF_BUF = 0x3fc };                       /* every buffer usage except mapping */
WGPUBuffer cf_buf(uint64_t size, const void *data);
WGPUTexture cf_tex(uint32_t w, uint32_t h, uint32_t layers, uint32_t mips, WGPUTextureFormat f, WGPUTextureUsage usage);
WGPUTextureView cf_view(WGPUTexture t, WGPUTextureViewDimension dim, WGPUTextureAspect aspect, uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers);
void cf_write(WGPUTexture t, uint32_t mip, uint32_t x, uint32_t y, uint32_t z, WGPUTextureAspect aspect, const void *data, uint32_t row, uint32_t rows, uint32_t w, uint32_t h, uint32_t d);
/* Tightly packed readback of any region; `row` is the bytes of one row (of blocks). */
uint8_t *cf_read(WGPUTexture t, WGPUTextureAspect aspect, uint32_t mip, uint32_t x, uint32_t y, uint32_t z, uint32_t w, uint32_t h, uint32_t d, uint32_t row, uint32_t rows);
WGPUSampler cf_sampler(WGPUFilterMode f, WGPUAddressMode a, WGPUCompareFunction c);
#define CF_BIND_BUF(N, B) {.binding = N, .buffer = B, .size = WGPU_WHOLE_SIZE}
#define CF_BIND_VIEW(N, V) {.binding = N, .textureView = V}
#define CF_BIND_SAMPLER(N, S) {.binding = N, .sampler = S}
WGPUBindGroup cf_group(WGPUBindGroupLayout layout, const WGPUBindGroupEntry *e, size_t n);
/* Runs entry point "main" with bind group 0 = e[0..n]. False, and nothing submitted, when something above raised an error. */
bool cf_run(const char *wgsl, const WGPUBindGroupEntry *e, size_t n, uint32_t x, uint32_t y, uint32_t z);

/* ---- Rendering ---- */
typedef struct {
    const char *wgsl;
    const char *vs, *fs;                       /* "vs"/"fs" by default; fs "" for no fragment stage */
    WGPUTextureFormat color[4];                /* color[0] is rgba8unorm by default */
    uint32_t ncolor;                           /* 1 by default; ~0u for none */
    const WGPUBlendState *blend;
    WGPUColorWriteMask mask; bool mask_none;
    WGPUPrimitiveTopology topology; WGPUIndexFormat strip; WGPUFrontFace front; WGPUCullMode cull; bool unclipped;
    const WGPUChainedStruct *primitive_next;
    const WGPUDepthStencilState *ds;
    uint32_t samples, sample_mask; bool a2c;   /* sample_mask 0 means all */
    const WGPUVertexBufferLayout *vb; uint32_t nvb;
    WGPUPipelineLayout layout;
    const WGPUConstantEntry *vs_constants, *fs_constants; uint32_t nvs_constants, nfs_constants;
} CfPipe;
WGPURenderPipeline cf_pipe(CfPipe p);

typedef struct {
    uint32_t w, h, samples;
    WGPUTextureFormat format, dsformat;
    WGPUTexture color, resolve, depth;
    WGPUTextureView cview, rview, dview;
    WGPUColor clear; float zclear; uint32_t sclear;
    WGPULoadOp load; WGPUStoreOp store;        /* clear and store by default */
    WGPUQuerySet occlusion; const WGPUPassTimestampWrites *timestamps;
    WGPUCommandEncoder enc;
} CfTarget;
CfTarget cf_target(uint32_t w, uint32_t h, WGPUTextureFormat f, uint32_t samples, WGPUTextureFormat ds);
WGPURenderPassEncoder cf_begin(CfTarget *t);   /* opens t->enc if it isn't open */
void cf_end(CfTarget *t, WGPURenderPassEncoder p);  /* ends the pass and submits */
uint8_t *cf_pixels(CfTarget *t, uint32_t bytes_per_pixel);
void cf_target_free(CfTarget *t);

/* Rectangles in pixels of a `w` x `h` target: the workhorse of the raster checks. */
typedef struct { float x0, y0, x1, y1, z; float c[4]; } CfQuad;
#define CF_QUAD_WGSL \
    "struct Q { @location(0) r: vec4f, @location(1) z: f32, @location(2) c: vec4f }\n" \
    "struct V { @builtin(position) p: vec4f, @location(0) @interpolate(flat) c: vec4f }\n" \
    "@vertex fn vs(@builtin(vertex_index) i: u32, q: Q) -> V {\n" \
    "  let u = array<vec2f, 6>(vec2f(0, 0), vec2f(0, 1), vec2f(1, 0), vec2f(1, 0), vec2f(0, 1), vec2f(1, 1))[i];\n" \
    "  return V(vec4f(mix(q.r.xy, q.r.zw, u), q.z, 1.0), q.c);\n}\n"
#define CF_QUAD_FS "@fragment fn fs(v: V) -> @location(0) vec4f { return v.c; }\n"
extern const WGPUVertexBufferLayout cf_quad_layout;
void cf_quads(WGPURenderPassEncoder p, const CfTarget *t, const CfQuad *q, uint32_t n);

/* ---- Formats ---- */
typedef struct {
    const char *name; WGPUTextureFormat format;
    uint8_t bw, bh, bytes;                     /* block size */
    uint8_t comps; char type;                  /* n unorm, s snorm, u uint, i sint, f float, p packed, c compressed */
    uint32_t feature;                          /* 0 = always there */
} CfFormat;
extern const CfFormat cf_format_table[];
extern const uint32_t cf_format_count;
/* False when the type or format has no decoder. Integers come back as floats too. */
bool cf_decode(const CfFormat *f, const uint8_t *texel, float out[4]);
float cf_half(uint16_t h);
void cf_fill(uint8_t *p, size_t n, uint32_t seed);

extern const CfGroup cf_info, cf_formats, cf_guaranteed, cf_vertex, cf_raster, cf_depth, cf_sampling, cf_copy, cf_buffer, cf_binding,
    cf_draw, cf_query, cf_life, cf_native, cf_surface, cf_negative;
#endif
