/* Bakes a reflection probe: thousands of draws into each face of an HDR cube map, one blurred mip after another, then
 * balls that reflect it. --samples sets the number of hundreds of boxes. */
#include "../common/a_util.h"

enum { FACE = 256, MIPS = 6, BALLS = 7, LAMPS = 8 };
typedef struct { BtMat4 view_proj; float eye[4]; } Frame;
typedef struct { BtMat4 model; float color[4]; } Item;
typedef struct { uint32_t index; float lod, spread, size; } Face;

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1280, 720, 4, 120);
    Bt bt = bt_open();
    const uint32_t boxes = a.samples * 100, n = boxes + BALLS;
    const WGPUTextureFormat HDR = WGPUTextureFormat_RGBA16Float, DEPTH = WGPUTextureFormat_Depth32Float, SRGB = WGPUTextureFormat_RGBA8Unorm;
    AGeo geo = {0};
    a_geo_add(&geo, a_mesh_box(a_v(0.5f, 0.5f, 0.5f), 0, 0, 1));
    a_geo_add(&geo, a_mesh_sphere(0.5f, 14, 9, 1, 1));
    a_geo_add(&geo, a_mesh_sphere(0.5f, 96, 64, 1, 1));
    a_geo_upload(&bt, &geo);

    /* A room of boxes on a coarse grid, turned by quarters: many of their sides lie in the same plane. */
    uint32_t rng = 77;
    Item *items = calloc(n, sizeof *items);
    for (uint32_t i = 0; i < boxes; i++) {
        AV3 p = a_v((float)(bt_rand(&rng) % 49) * 0.5f - 12, (float)(bt_rand(&rng) % 25) * 0.5f - 6, (float)(bt_rand(&rng) % 49) * 0.5f - 12);
        if (a_dot(p, p) < 30) { float k = 5.6f / (sqrtf(a_dot(p, p)) + 0.01f); p = a_v(roundf(p.x * k * 2) / 2 + 0.5f, roundf(p.y * k * 2) / 2, roundf(p.z * k * 2) / 2); }
        AV3 s = a_v(0.5f * (float)(1 + bt_rand(&rng) % 3), 0.5f * (float)(1 + bt_rand(&rng) % 3), 0.5f * (float)(1 + bt_rand(&rng) % 3));
        items[i] = (Item){a_trs(p, (float)(bt_rand(&rng) % 4) * A_PI / 2, (float)(bt_rand(&rng) % 4) * A_PI / 2, s),
                          {0.2f + 0.8f * bt_randf(&rng), 0.2f + 0.8f * bt_randf(&rng), 0.2f + 0.8f * bt_randf(&rng), bt_rand(&rng) % 40 == 0}};
    }
    for (uint32_t i = 0; i < BALLS; i++) items[boxes + i] = (Item){a_trs(a_v(((float)i - 3) * 1.15f, 0, 0), 0, 0, a_v(1, 1, 1)), {1, 0.95f, 0.9f, (float)i * (MIPS - 1) / (BALLS - 1)}};
    float lamps[LAMPS][8];
    for (int i = 0; i < LAMPS; i++) {
        float t = (float)i * A_PI / 4, h = 1 + 0.5f * sinf(t * 3);
        memcpy(lamps[i], (float[8]){7 * cosf(t), 4 * sinf(t * 2), 7 * sinf(t), 1, 30 * h, 30, 30 * (2 - h), 0}, 32);
    }
    WGPUBuffer item_b = bt_buffer(&bt, "items", n * sizeof *items, WGPUBufferUsage_Storage, items), lamp_b = bt_buffer(&bt, "lamps", sizeof lamps, WGPUBufferUsage_Uniform, lamps);
    free(items);

    const WGPUShaderStage V = WGPUShaderStage_Vertex, F = WGPUShaderStage_Fragment;
    WGPUShaderModule m = a_shader(&bt, "reflection probe", A_LIST(const char *, "reflection_probe.wgsl"));
    WGPUBindGroupLayout frame_l = a_layout(&bt, "frame", A_LIST(WGPUBindGroupLayoutEntry, a_l_uniform(0, V | F, false, sizeof(Frame)), a_l_storage(1, V | F, true), a_l_uniform(2, F, false, sizeof lamps)));
    WGPUBindGroupLayout probe_l = a_layout(&bt, "probe", A_LIST(WGPUBindGroupLayoutEntry, a_l_tex(0, F, WGPUTextureSampleType_Float, WGPUTextureViewDimension_Cube), a_l_sampler(1, F, WGPUSamplerBindingType_Filtering)));
    WGPUBindGroupLayout face_l = a_layout(&bt, "face", A_LIST(WGPUBindGroupLayoutEntry, a_l_uniform(3, F, false, sizeof(Face))));
    WGPUPipelineLayout draw_pl = a_pipeline_layout(&bt, A_LIST(WGPUBindGroupLayout, frame_l)), ball_pl = a_pipeline_layout(&bt, A_LIST(WGPUBindGroupLayout, frame_l, probe_l)), blur_pl = a_pipeline_layout(&bt, A_LIST(WGPUBindGroupLayout, face_l, probe_l));
    WGPUColorTargetState hdr_t = {.format = HDR, .writeMask = WGPUColorWriteMask_All}, out_t = {.format = SRGB, .writeMask = WGPUColorWriteMask_All};
    APipe base = {.label = "boxes", .module = m, .vs = "vs", .fs = "hdr", .layout = draw_pl, .nbuffers = 1, .buffers = &A_VERTEX_LAYOUT, .ntargets = 1, .targets = &hdr_t, .depth = DEPTH, .depth_write = true, .samples = 1};
    WGPURenderPipeline bake_p = a_pipeline(&bt, &base);
    base.fs = "show"; base.targets = &out_t;
    WGPURenderPipeline show_p = a_pipeline(&bt, &base);
    base.fs = "ball"; base.layout = ball_pl;
    WGPURenderPipeline ball_p = a_pipeline(&bt, &base);
    WGPURenderPipeline blur_p = a_pipeline(&bt, &(APipe){.label = "blur", .module = m, .vs = "whole", .fs = "blur", .layout = blur_pl, .ntargets = 1, .targets = &hdr_t, .samples = 1, .cull = WGPUCullMode_None});

    WGPUTexture cube = bt_texture(&bt, "probe", FACE, FACE, 6, MIPS, 1, HDR, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopySrc);
    WGPUTextureView cube_depth = a_view_all(bt_texture(&bt, "probe depth", FACE, FACE, 1, 1, 1, DEPTH, WGPUTextureUsage_RenderAttachment)), depth = a_view_all(bt_texture(&bt, "depth", a.width, a.height, 1, 1, 1, DEPTH, WGPUTextureUsage_RenderAttachment));
    WGPUTexture out = bt_texture(&bt, "output", a.width, a.height, 1, 1, 1, SRGB, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView out_v = a_view_all(out);
    WGPUSampler samp = a_sampler(&bt, WGPUFilterMode_Linear, WGPUAddressMode_ClampToEdge, WGPUCompareFunction_Undefined, 1);
    WGPUBuffer eye_b[7];
    WGPUBindGroup eye_g[7], face_g[6][MIPS], mip_g[MIPS];
    for (int i = 0; i < 7; i++) {
        eye_b[i] = bt_buffer(&bt, "eye", sizeof(Frame), WGPUBufferUsage_Uniform, NULL);
        eye_g[i] = a_group(&bt, "eye", frame_l, A_LIST(WGPUBindGroupEntry, a_e_buf(0, eye_b[i], 0, sizeof(Frame)), a_e_buf(1, item_b, 0, WGPU_WHOLE_SIZE), a_e_buf(2, lamp_b, 0, sizeof lamps)));
    }
    for (uint32_t k = 1; k < MIPS; k++) {
        mip_g[k] = a_group(&bt, "one mip", probe_l, A_LIST(WGPUBindGroupEntry, a_e_view(0, a_view(cube, HDR, WGPUTextureViewDimension_Cube, k - 1, 1, 0, 6)), a_e_sampler(1, samp)));
        for (uint32_t f = 0; f < 6; f++) {
            Face u = {f, 0, 0.02f * (float)(1 << k), (float)(FACE >> k)};
            face_g[f][k] = a_group(&bt, "face", face_l, A_LIST(WGPUBindGroupEntry, a_e_buf(3, bt_buffer(&bt, "face", sizeof u, WGPUBufferUsage_Uniform, &u), 0, sizeof u)));
        }
    }
    WGPUBindGroup probe_g = a_group(&bt, "probe", probe_l, A_LIST(WGPUBindGroupEntry, a_e_view(0, a_view(cube, HDR, WGPUTextureViewDimension_Cube, 0, MIPS, 0, 6)), a_e_sampler(1, samp)));

    static const float to[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}, up[6][3] = {{0, 1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {0, 1, 0}, {0, 1, 0}};
    AFrames fr = {0};
    for (uint32_t frame = 0; frame < a.frames; frame++) {
        a_frame_begin(&bt, &fr);
        float t = (float)frame * 0.37f;
        for (int i = 0; i < 7; i++) {
            float eye[3] = {i < 6 ? 0.3f * sinf(t) : 3.6f * sinf(0.4f + t * 0.1f), i < 6 ? 0.2f * t : 0.9f, i < 6 ? 0 : 4.6f}, at[3] = {0};
            for (int k = 0; k < 3 && i < 6; k++) at[k] = eye[k] + to[i][k];
            Frame f = {.view_proj = bt_mul(bt_perspective(i < 6 ? A_PI / 2 : 0.9f, i < 6 ? 1 : (float)a.width / (float)a.height, 0.05f, 60), bt_look_at(eye, at, i < 6 ? up[i] : (float[]){0, 1, 0})), .eye = {eye[0], eye[1], eye[2], 1}};
            wgpuQueueWriteBuffer(bt.queue, eye_b[i], 0, &f, sizeof f);
        }
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        for (uint32_t i = 0; i < 7; i++) {
            WGPURenderPassColorAttachment c = a_color(i < 6 ? a_view(cube, HDR, WGPUTextureViewDimension_2D, 0, 1, i, 1) : out_v, NULL, WGPULoadOp_Clear, WGPUStoreOp_Store, 0.01, 0.015, 0.03, 1);
            WGPURenderPassDepthStencilAttachment d = {.view = i < 6 ? cube_depth : depth, .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Discard, .depthClearValue = 1};
            if (i == 6) for (uint32_t k = 1; k < MIPS; k++) for (uint32_t f = 0; f < 6; f++) {
                WGPUTextureView v = a_view(cube, HDR, WGPUTextureViewDimension_2D, k, 1, f, 1);
                WGPURenderPassColorAttachment bc = a_color(v, NULL, WGPULoadOp_Clear, WGPUStoreOp_Store, 0, 0, 0, 1);
                WGPURenderPassEncoder r = a_pass(e, "blur", 1, &bc, NULL);
                wgpuRenderPassEncoderSetPipeline(r, blur_p);
                wgpuRenderPassEncoderSetBindGroup(r, 0, face_g[f][k], 0, NULL);
                wgpuRenderPassEncoderSetBindGroup(r, 1, mip_g[k], 0, NULL);
                wgpuRenderPassEncoderDraw(r, 3, 1, 0, 0);
                a_pass_end(r);
                wgpuTextureViewRelease(v);
            }
            WGPURenderPassEncoder r = a_pass(e, i < 6 ? "face" : "view", 1, &c, &d);
            wgpuRenderPassEncoderSetPipeline(r, i < 6 ? bake_p : show_p);
            wgpuRenderPassEncoderSetBindGroup(r, 0, eye_g[i], 0, NULL);
            wgpuRenderPassEncoderSetVertexBuffer(r, 0, geo.vb, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetIndexBuffer(r, geo.ib, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
            for (uint32_t k = 0; k < boxes; k++) { const ASub *s = &geo.sub[k % 5 == 4]; wgpuRenderPassEncoderDrawIndexed(r, s->index_count, 1, s->first_index, s->base_vertex, k); }
            if (i == 6) {
                wgpuRenderPassEncoderSetPipeline(r, ball_p);
                wgpuRenderPassEncoderSetBindGroup(r, 1, probe_g, 0, NULL);
                wgpuRenderPassEncoderDrawIndexed(r, geo.sub[2].index_count, BALLS, geo.sub[2].first_index, geo.sub[2].base_vertex, boxes);
            } else wgpuTextureViewRelease(c.view);
            a_pass_end(r);
        }
        a_frame_end(&bt, &fr, e);
    }
    double cpu, wall;
    a_frames_done(&bt, &fr, &cpu, &wall);
    void *px = bt_read_texture(&bt, out, a.width, a.height, 4);
    bt_save_rgba8(&a, px, a.width, a.height);
    free(px);
    /* the probe itself, every mip of every face, before any rounding to eight bits */
    size_t total = 0, at = 0;
    for (uint32_t k = 0; k < MIPS; k++) total += (size_t)(FACE >> k) * (FACE >> k) * 8 * 6;
    uint8_t *all = malloc(total);
    for (uint32_t k = 0; k < MIPS; k++) for (uint32_t f = 0; f < 6; f++) {
        uint32_t s = FACE >> k;
        WGPUTexture one = bt_texture(&bt, "one face", s, s, 1, 1, 1, HDR, WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc);
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        wgpuCommandEncoderCopyTextureToTexture(e, &(WGPUTexelCopyTextureInfo){.texture = cube, .mipLevel = k, .origin = {0, 0, f}, .aspect = WGPUTextureAspect_All}, &(WGPUTexelCopyTextureInfo){.texture = one, .aspect = WGPUTextureAspect_All}, &(WGPUExtent3D){s, s, 1});
        bt_submit(&bt, e);
        uint8_t *p = bt_read_texture(&bt, one, s, s, 8);
        memcpy(all + at, p, (size_t)s * s * 8);
        at += (size_t)s * s * 8;
        free(p);
        wgpuTextureRelease(one);
    }
    bt_save_raw(&a, "probe", all, total);
    free(all);
    return bt_finish(&bt, "reflection_probe", &a, cpu, wall, (uint64_t)boxes * 7 + 1 + 6 * (MIPS - 1), 0);
}
