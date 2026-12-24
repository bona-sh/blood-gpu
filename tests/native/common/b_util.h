/* Extra helpers for the compute and simulation scenes. */
#ifndef B_UTIL_H
#define B_UTIL_H
#include "bt.h"

#define B_COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define B_BUF(n, b) {.binding = (n), .buffer = (b), .size = WGPU_WHOLE_SIZE}
#define B_RANGE(n, b, o, s) {.binding = (n), .buffer = (b), .offset = (o), .size = (s)}
#define B_TEX(n, v) {.binding = (n), .textureView = (v)}
#define B_SAMP(n, s) {.binding = (n), .sampler = (s)}
/* B_GROUP(&bt, layout, B_BUF(0, x), B_TEX(1, y), ...) */
#define B_GROUP(bt, layout, ...) \
    b_group(bt, layout, (WGPUBindGroupEntry[]){__VA_ARGS__}, sizeof((WGPUBindGroupEntry[]){__VA_ARGS__}) / sizeof(WGPUBindGroupEntry))
/* Same, for group `g` of a pipeline whose layout is automatic. */
#define B_CGROUP(bt, pipe, g, ...) \
    b_cgroup(bt, pipe, g, (WGPUBindGroupEntry[]){__VA_ARGS__}, sizeof((WGPUBindGroupEntry[]){__VA_ARGS__}) / sizeof(WGPUBindGroupEntry))
#define B_RGROUP(bt, pipe, g, ...) \
    b_rgroup(bt, pipe, g, (WGPUBindGroupEntry[]){__VA_ARGS__}, sizeof((WGPUBindGroupEntry[]){__VA_ARGS__}) / sizeof(WGPUBindGroupEntry))

WGPUBindGroup b_group(Bt *bt, WGPUBindGroupLayout l, const WGPUBindGroupEntry *e, size_t n);
WGPUBindGroup b_cgroup(Bt *bt, WGPUComputePipeline p, uint32_t g, const WGPUBindGroupEntry *e, size_t n);
WGPUBindGroup b_rgroup(Bt *bt, WGPURenderPipeline p, uint32_t g, const WGPUBindGroupEntry *e, size_t n);

/* Layout holding one uniform buffer at binding 0 that takes a dynamic offset. */
WGPUBindGroupLayout b_dynamic_uniform_layout(Bt *bt, WGPUShaderStage stages, uint64_t size);
WGPUPipelineLayout b_pipeline_layout(Bt *bt, const WGPUBindGroupLayout *l, size_t n);

/* Submits and lets at most three submissions wait on the GPU. With BT_TIMING=1 in the environment
 * every submission is waited for, and the slowest one is reported on stderr at exit.
 * Returns the milliseconds spent finishing and submitting, without the waiting: wgpu records at finish. */
double b_submit(Bt *bt, WGPUCommandEncoder enc);

WGPUTexture b_texture3d(Bt *bt, const char *label, uint32_t w, uint32_t h, uint32_t d, WGPUTextureFormat f, WGPUTextureUsage usage);
/* mips or layers == 0: all that remain. */
WGPUTextureView b_view(WGPUTexture t, WGPUTextureViewDimension dim, uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers);
WGPUSampler b_sampler(Bt *bt, WGPUAddressMode address, WGPUFilterMode filter, uint16_t anisotropy);
WGPUComputePipeline b_compute_const(Bt *bt, const char *label, WGPUShaderModule m, const char *entry, WGPUPipelineLayout l,
                                    const WGPUConstantEntry *constants, size_t n);
/* One triangle over the whole target, no vertex buffers, no depth. */
WGPURenderPipeline b_fullscreen(Bt *bt, const char *label, WGPUShaderModule m, const char *vs, const char *fs, WGPUTextureFormat f);
WGPURenderPassEncoder b_begin_color(WGPUCommandEncoder e, WGPUTextureView v, WGPULoadOp load);
/* Compute pass with one pipeline, groups 0..n-1 and one dispatch. */
void b_dispatch(WGPUCommandEncoder e, WGPUComputePipeline p, const WGPUBindGroup *g, uint32_t n, uint32_t x, uint32_t y, uint32_t z);

typedef struct { float x, y, z; } BVec3;
static inline BVec3 b_v3(float x, float y, float z) { return (BVec3){x, y, z}; }
static inline BVec3 b_add(BVec3 a, BVec3 b) { return b_v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline BVec3 b_sub(BVec3 a, BVec3 b) { return b_v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline BVec3 b_scale(BVec3 a, float s) { return b_v3(a.x * s, a.y * s, a.z * s); }
static inline float b_dot(BVec3 a, BVec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline BVec3 b_cross(BVec3 a, BVec3 b) { return b_v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline BVec3 b_norm(BVec3 a) { float l = sqrtf(b_dot(a, a)); return l > 0 ? b_scale(a, 1 / l) : b_v3(0, 1, 0); }
#endif
