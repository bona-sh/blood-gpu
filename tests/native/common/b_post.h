/* HDR image -> bloom -> tone-mapped rgba8 target, with scenes/b_post.wgsl. */
#ifndef B_POST_H
#define B_POST_H
#include "b_util.h"
#define B_POST_LEVELS 6
typedef struct {
    WGPUTexture target;                     /* RGBA8Unorm, RenderAttachment | CopySrc */
    WGPUTextureView target_view;
    WGPUComputePipeline down_first, down, up;
    WGPURenderPipeline final;
    WGPUBindGroup g_down[B_POST_LEVELS], g_up[B_POST_LEVELS - 1], g_final;
    uint32_t width, height;
    uint64_t dispatches;
} BPost;
BPost b_post_create(Bt *bt, WGPUTextureView hdr, uint32_t w, uint32_t h, float exposure, float bloom, float vignette, float saturation);
void b_post_run(BPost *p, WGPUCommandEncoder e);
void b_post_save(Bt *bt, BPost *p, const BtArgs *a);
#endif
