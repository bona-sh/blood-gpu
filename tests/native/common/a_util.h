/* Helpers for the engine-like scenes: short descriptors, procedural meshes, frame pacing, post-processing. */
#ifndef A_UTIL_H
#define A_UTIL_H
#include "bt.h"

#define A_PI 3.14159265358979f
/* count, pointer pair from an inline list */
#define A_LIST(T, ...) (sizeof((T[]){__VA_ARGS__}) / sizeof(T)), (T[]){__VA_ARGS__}

/* ---- vectors ---- */
typedef struct { float x, y, z; } AV3;
static inline AV3 a_v(float x, float y, float z) { return (AV3){x, y, z}; }
static inline AV3 a_add(AV3 a, AV3 b) { return a_v(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline AV3 a_sub(AV3 a, AV3 b) { return a_v(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline AV3 a_scale(AV3 a, float s) { return a_v(a.x * s, a.y * s, a.z * s); }
static inline float a_dot(AV3 a, AV3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline AV3 a_cross(AV3 a, AV3 b) { return a_v(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline AV3 a_norm(AV3 a) { float l = sqrtf(a_dot(a, a)); return l > 0 ? a_scale(a, 1 / l) : a_v(0, 1, 0); }
BtMat4 a_identity(void);
/* translate * rotateY(yaw) * rotateX(pitch) * scale */
BtMat4 a_trs(AV3 pos, float yaw, float pitch, AV3 scale);
AV3 a_transform(BtMat4 m, AV3 p);        /* with perspective divide */
/* Six inward planes of a view-projection matrix; a sphere outside any of the first `n` is culled. */
typedef struct { float p[6][4]; } AFrustum;
AFrustum a_frustum(BtMat4 viewproj);
bool a_sphere_visible(const AFrustum *f, AV3 c, float r, int n);

/* ---- meshes ---- */
typedef struct { AV3 p, n; float u, v; AV3 t; float tw; } AVertex;
typedef struct { AVertex *v; uint32_t *i; uint32_t nv, ni, cv, ci; } AMesh;
uint32_t a_mesh_vertex(AMesh *m, AV3 p, AV3 n, float u, float v);
void a_mesh_tri(AMesh *m, uint32_t a, uint32_t b, uint32_t c);
void a_mesh_grid(AMesh *m, uint32_t base, uint32_t cols, uint32_t rows);  /* (cols+1)*(rows+1) vertices, row major */
AMesh a_mesh_sphere(float r, uint32_t slices, uint32_t stacks, float urep, float vrep);
AMesh a_mesh_box(AV3 half, float bevel, uint32_t bevel_steps, float uv_per_unit);
AMesh a_mesh_plane(float half, uint32_t cells, float uv_per_unit);
AMesh a_mesh_knot(float radius, float tube, int p, int q, uint32_t segs, uint32_t sides, float urep);
/* Revolves (radius, height) points about Y. Each profile segment has its own normals, so corners stay sharp.
 * `flutes` > 0 carves that many grooves, `flute_depth` deep, in segments whose mask bit is set. */
AMesh a_mesh_lathe(const float (*profile)[2], uint32_t points, uint32_t slices, float urep, uint32_t flutes, float flute_depth, uint32_t flute_mask);
AMesh a_mesh_rock(uint32_t seed, uint32_t slices, uint32_t stacks);
void a_mesh_append(AMesh *dst, const AMesh *src, BtMat4 xf);
void a_mesh_normals(AMesh *m);    /* smooth normals from the faces */
void a_mesh_tangents(AMesh *m);
float a_mesh_radius(const AMesh *m);
void a_mesh_free(AMesh *m);

/* Vertex as uploaded, 36 bytes: position f32x3, normal snorm16x4, tangent snorm16x4, uv f32x2. */
typedef struct { float p[3]; int16_t n[4], t[4]; float uv[2]; } APacked;
extern const WGPUVertexBufferLayout A_VERTEX_LAYOUT;       /* locations 0..3 */
APacked *a_mesh_pack(const AMesh *m);
enum { A_MAX_SUBS = 320 };
/* Many meshes in one vertex and one index buffer. */
typedef struct { uint32_t first_index, index_count; int32_t base_vertex; float radius; } ASub;
typedef struct { AMesh all; ASub sub[A_MAX_SUBS]; uint32_t count; WGPUBuffer vb, ib; } AGeo;
uint32_t a_geo_add(AGeo *g, AMesh m);         /* takes ownership, computes tangents */
void a_geo_upload(Bt *bt, AGeo *g);

/* ---- short descriptors ---- */
WGPUBindGroupLayoutEntry a_l_uniform(uint32_t b, WGPUShaderStage vis, bool dynamic, uint64_t size);
WGPUBindGroupLayoutEntry a_l_storage(uint32_t b, WGPUShaderStage vis, bool read_only);
WGPUBindGroupLayoutEntry a_l_tex(uint32_t b, WGPUShaderStage vis, WGPUTextureSampleType t, WGPUTextureViewDimension d);
WGPUBindGroupLayoutEntry a_l_store(uint32_t b, WGPUTextureFormat f, WGPUTextureViewDimension d);
WGPUBindGroupLayoutEntry a_l_sampler(uint32_t b, WGPUShaderStage vis, WGPUSamplerBindingType t);
WGPUBindGroupLayout a_layout(Bt *bt, const char *label, size_t n, const WGPUBindGroupLayoutEntry *e);
WGPUPipelineLayout a_pipeline_layout(Bt *bt, size_t n, const WGPUBindGroupLayout *l);
WGPUBindGroupEntry a_e_buf(uint32_t b, WGPUBuffer buf, uint64_t offset, uint64_t size);
WGPUBindGroupEntry a_e_view(uint32_t b, WGPUTextureView v);
WGPUBindGroupEntry a_e_sampler(uint32_t b, WGPUSampler s);
WGPUBindGroup a_group(Bt *bt, const char *label, WGPUBindGroupLayout l, size_t n, const WGPUBindGroupEntry *e);
WGPUTextureView a_view(WGPUTexture t, WGPUTextureFormat f, WGPUTextureViewDimension d, uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers);
WGPUTextureView a_view_all(WGPUTexture t);
WGPUSampler a_sampler(Bt *bt, WGPUFilterMode f, WGPUAddressMode m, WGPUCompareFunction cmp, uint16_t aniso);

typedef struct {
    const char *label; WGPUShaderModule module; const char *vs, *fs; WGPUPipelineLayout layout;   /* fs NULL: depth only */
    size_t nbuffers; const WGPUVertexBufferLayout *buffers;
    size_t ntargets; const WGPUColorTargetState *targets;
    WGPUTextureFormat depth; bool depth_write; WGPUCompareFunction depth_compare;   /* depth 0: none; compare 0: Less */
    const WGPUDepthStencilState *depth_stencil;                                     /* overrides the three above */
    int32_t bias; float bias_slope;
    uint32_t samples; WGPUCullMode cull; WGPUPrimitiveTopology topology;            /* 0: one sample, back, triangle list */
    size_t nconst; const WGPUConstantEntry *constants;
} APipe;
WGPURenderPipeline a_pipeline(Bt *bt, const APipe *p);
/* Joins WGSL files from the scene directory into one module. */
WGPUShaderModule a_shader(Bt *bt, const char *label, size_t n, const char *const *files);

WGPURenderPassColorAttachment a_color(WGPUTextureView v, WGPUTextureView resolve, WGPULoadOp load, WGPUStoreOp store, double r, double g, double b, double al);
WGPURenderPassEncoder a_pass(WGPUCommandEncoder e, const char *label, size_t n, const WGPURenderPassColorAttachment *c, const WGPURenderPassDepthStencilAttachment *d);
void a_pass_end(WGPURenderPassEncoder p);
WGPUComputePassEncoder a_compute_pass(WGPUCommandEncoder e, const char *label);
void a_compute_end(WGPUComputePassEncoder p);
void a_dispatch(WGPUComputePassEncoder p, WGPUComputePipeline pipe, WGPUBindGroup g, uint32_t x, uint32_t y, uint32_t z);

/* ---- frames ---- keeps two frames in flight, like a swap chain would */
typedef struct { WGPUSubmissionIndex ring[2]; uint32_t n; double start, first_done, cpu, frame_start; } AFrames;
void a_frame_begin(Bt *bt, AFrames *f);
void a_frame_end(Bt *bt, AFrames *f, WGPUCommandEncoder e);
/* Waits for the GPU; the first frame is left out of the averages when there is more than one. */
void a_frames_done(Bt *bt, AFrames *f, double *cpu_ms, double *wall_ms);

/* ---- post ---- (a_post.wgsl) */
typedef struct {
    WGPUShaderModule module;
    WGPUBindGroupLayout down_l, up_l, tone_l;
    WGPUComputePipeline down;
    WGPURenderPipeline up, tone;
    WGPUTexture bloom;
    uint32_t mips, w, h;
    WGPUSampler linear;
    WGPUBuffer params;
    WGPUTextureView mip[12];
    WGPUBindGroup down_g[12], up_g[12], tone_g;
} APost;
APost a_post_create(Bt *bt, WGPUTextureView hdr, uint32_t w, uint32_t h, WGPUTextureFormat out, float exposure, float bloom);
/* The bind groups to use with another HDR source of the same size. */
void a_post_source(Bt *bt, const APost *p, WGPUTextureView hdr, WGPUBindGroup *down0, WGPUBindGroup *tone);
void a_post_run(WGPUCommandEncoder e, const APost *p, WGPUBindGroup down0, WGPUBindGroup tone, WGPUTextureView out);
/* Fills mips 1.. of every layer by rendering, sampling through `view_format` (so sRGB averages in linear light). */
void a_make_mips(Bt *bt, WGPUTexture t, WGPUTextureFormat view_format, uint32_t layers, uint32_t mips);
#endif
