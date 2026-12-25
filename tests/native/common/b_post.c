#include "b_post.h"

static uint32_t level(uint32_t v, uint32_t mip) { v >>= mip; return v ? v : 1; }

BPost b_post_create(Bt *bt, WGPUTextureView hdr, uint32_t w, uint32_t h, float exposure, float bloom, float vignette, float saturation) {
    BPost p = {.width = w, .height = h};
    WGPUShaderModule m = bt_shader_file(bt, "b_post.wgsl");
    p.down_first = bt_compute(bt, "bloom first", m, "down_first", NULL);
    p.down = bt_compute(bt, "bloom down", m, "down", NULL);
    p.up = bt_compute(bt, "bloom up", m, "up", NULL);
    p.final = b_fullscreen(bt, "tone map", m, "post_vs", "post_fs", WGPUTextureFormat_RGBA8Unorm);
    wgpuShaderModuleRelease(m);
    WGPUTextureUsage us = WGPUTextureUsage_StorageBinding | WGPUTextureUsage_TextureBinding;
    WGPUTexture chain[2];
    WGPUTextureView v[2][B_POST_LEVELS];
    for (int c = 0; c < 2; c++) {
        chain[c] = bt_texture(bt, c ? "bloom up" : "bloom down", level(w, 1), level(h, 1), 1, B_POST_LEVELS, 1, WGPUTextureFormat_RGBA16Float, us);
        for (uint32_t i = 0; i < B_POST_LEVELS; i++) v[c][i] = b_view(chain[c], WGPUTextureViewDimension_2D, i, 1, 0, 1);
    }
    WGPUSampler s = b_sampler(bt, WGPUAddressMode_ClampToEdge, WGPUFilterMode_Linear, 1);
    p.target = bt_texture(bt, "target", w, h, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    p.target_view = wgpuTextureCreateView(p.target, NULL);
    WGPUBuffer u = bt_buffer(bt, "post", 16, WGPUBufferUsage_Uniform, (float[]){exposure, bloom, vignette, saturation});
    for (int i = 0; i < B_POST_LEVELS; i++)
        p.g_down[i] = B_CGROUP(bt, i ? p.down : p.down_first, 0, B_TEX(0, i ? v[0][i - 1] : hdr), B_SAMP(1, s), B_TEX(2, v[0][i]));
    for (int i = 0; i < B_POST_LEVELS - 1; i++)
        p.g_up[i] = B_CGROUP(bt, p.up, 0, B_TEX(0, v[0][i]), B_SAMP(1, s), B_TEX(2, v[1][i]), B_TEX(3, i == B_POST_LEVELS - 2 ? v[0][i + 1] : v[1][i + 1]));
    p.g_final = B_RGROUP(bt, p.final, 0, B_TEX(0, hdr), B_SAMP(1, s), B_TEX(3, v[1][0]), B_BUF(4, u));
    for (int i = 0; i < 2 * B_POST_LEVELS; i++) wgpuTextureViewRelease(v[i / B_POST_LEVELS][i % B_POST_LEVELS]);
    return p;
}

void b_post_run(BPost *p, WGPUCommandEncoder e) {
    for (uint32_t i = 0; i < B_POST_LEVELS; i++)
        b_dispatch(e, i ? p->down : p->down_first, &p->g_down[i], 1, (level(p->width, i + 1) + 7) / 8, (level(p->height, i + 1) + 7) / 8, 1);
    for (uint32_t i = B_POST_LEVELS - 1; i-- > 0;)
        b_dispatch(e, p->up, &p->g_up[i], 1, (level(p->width, i + 1) + 7) / 8, (level(p->height, i + 1) + 7) / 8, 1);
    p->dispatches += 2 * B_POST_LEVELS - 1;
    WGPURenderPassEncoder r = b_begin_color(e, p->target_view, WGPULoadOp_Clear);
    wgpuRenderPassEncoderSetPipeline(r, p->final);
    wgpuRenderPassEncoderSetBindGroup(r, 0, p->g_final, 0, NULL);
    wgpuRenderPassEncoderDraw(r, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(r);
    wgpuRenderPassEncoderRelease(r);
}

void b_post_save(Bt *bt, BPost *p, const BtArgs *a) {
    void *px = bt_read_texture(bt, p->target, p->width, p->height, 4);
    bt_save_rgba8(a, px, p->width, p->height);
    free(px);
}
