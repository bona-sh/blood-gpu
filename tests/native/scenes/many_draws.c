/* CPU stress: 24576 small draws a frame, and each one changes pipeline, bind group, vertex buffer, index buffer
 * and dynamic offset. The numbers to look at are the encoding times per draw. */
#include "../common/a_util.h"

enum { COLS = 192, ROWS = 128, DRAWS = COLS * ROWS, LOOKS = 8, MATERIALS = 32, SHAPES = 8, STRIDE = 256, TEX = 64 };
typedef struct { BtMat4 view_proj; float eye[4], sun[4], time[4]; } Frame;
typedef struct { BtMat4 model; float color[4]; } Draw;

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1920, 1080, 30, 4);
    Bt bt = bt_open();
    const WGPUTextureFormat SRGB = WGPUTextureFormat_RGBA8UnormSrgb, DEPTH = WGPUTextureFormat_Depth32Float;
    const AV3 sun = a_norm(a_v(-0.5f, 0.75f, 0.45f));
    static const float cone[][2] = {{0, -0.5f}, {0.5f, -0.5f}, {0, 0.6f}}, drum[][2] = {{0, -0.42f}, {0.42f, -0.42f}, {0.42f, 0.42f}, {0, 0.42f}}, vase[][2] = {{0, -0.5f}, {0.25f, -0.5f}, {0.45f, -0.1f}, {0.18f, 0.3f}, {0.3f, 0.5f}, {0, 0.44f}};
    AMesh shapes[SHAPES] = {a_mesh_box(a_v(0.4f, 0.4f, 0.4f), 0, 0, 1.25f), a_mesh_sphere(0.5f, 12, 7, 2, 1), a_mesh_lathe(cone, 3, 10, 2, 0, 0, 0), a_mesh_knot(0.42f, 0.13f, 2, 3, 24, 4, 6),
                            a_mesh_lathe(drum, 4, 10, 2, 0, 0, 0), a_mesh_rock(4, 9, 6), a_mesh_lathe(vase, 6, 9, 2, 0, 0, 0), a_mesh_sphere(0.56f, 4, 2, 2, 1)};
    WGPUBuffer vb[SHAPES], ib[SHAPES];
    uint32_t counts[SHAPES];
    uint64_t tris = 0;
    for (int i = 0; i < SHAPES; i++) {
        APacked *p = a_mesh_pack(&shapes[i]);
        uint16_t *ix = malloc((shapes[i].ni + 1) * 2);
        for (uint32_t k = 0; k < shapes[i].ni; k++) ix[k] = (uint16_t)shapes[i].i[k];
        ix[shapes[i].ni] = 0;
        vb[i] = bt_buffer(&bt, "shape vertices", shapes[i].nv * sizeof *p, WGPUBufferUsage_Vertex, p);
        ib[i] = bt_buffer(&bt, "shape indices", shapes[i].ni * 2, WGPUBufferUsage_Index, ix);
        counts[i] = shapes[i].ni;
        free(p); free(ix);
        a_mesh_free(&shapes[i]);
    }

    const WGPUShaderStage V = WGPUShaderStage_Vertex, F = WGPUShaderStage_Fragment;
    WGPUShaderModule m = a_shader(&bt, "many draws", A_LIST(const char *, "many_draws.wgsl"));
    WGPUBindGroupLayout frame_l = a_layout(&bt, "frame", A_LIST(WGPUBindGroupLayoutEntry, a_l_uniform(0, V | F, false, sizeof(Frame))));
    WGPUBindGroupLayout mat_l = a_layout(&bt, "material", A_LIST(WGPUBindGroupLayoutEntry, a_l_uniform(0, F, false, 16), a_l_tex(1, F, WGPUTextureSampleType_Float, WGPUTextureViewDimension_2D), a_l_sampler(2, F, WGPUSamplerBindingType_Filtering)));
    WGPUBindGroupLayout draw_l = a_layout(&bt, "draw", A_LIST(WGPUBindGroupLayoutEntry, a_l_uniform(0, V | F, true, sizeof(Draw))));
    WGPUPipelineLayout pl = a_pipeline_layout(&bt, A_LIST(WGPUBindGroupLayout, frame_l, mat_l, draw_l));
    WGPUColorTargetState ct = {.format = SRGB, .writeMask = WGPUColorWriteMask_All};
    WGPURenderPipeline pipes[LOOKS];
    for (int i = 0; i < LOOKS; i++) {
        WGPUConstantEntry k[4] = {{.key = bt_sv("LOOK"), .value = i}, {.key = bt_sv("GLOSS"), .value = 12 << (i % 4)}, {.key = bt_sv("7"), .value = 4 + i}, {.key = bt_sv("GLOWS"), .value = i == 5}};
        pipes[i] = a_pipeline(&bt, &(APipe){.label = "look", .module = m, .vs = "vs", .fs = "fs", .layout = pl, .nbuffers = 1, .buffers = &A_VERTEX_LAYOUT, .ntargets = 1, .targets = &ct,
                                            .depth = DEPTH, .depth_write = true, .samples = a.samples, .nconst = 4, .constants = k});
    }

    /* one small texture, uniform slice and bind group per material */
    uint32_t rng = 5;
    WGPUBuffer mat_b = bt_buffer(&bt, "materials", MATERIALS * STRIDE, WGPUBufferUsage_Uniform, NULL), frame_b = bt_buffer(&bt, "frame", sizeof(Frame), WGPUBufferUsage_Uniform, NULL), draw_b = bt_buffer(&bt, "draws", DRAWS * STRIDE, WGPUBufferUsage_Uniform, NULL);
    WGPUSampler samp = a_sampler(&bt, WGPUFilterMode_Linear, WGPUAddressMode_Repeat, WGPUCompareFunction_Undefined, 1);
    WGPUBindGroup mats[MATERIALS];
    for (int i = 0; i < MATERIALS; i++) {
        static uint8_t px[TEX * TEX * 4];
        int kind = i % 4, size = 4 << (i / 4 % 3);
        for (int y = 0; y < TEX; y++) for (int x = 0; x < TEX; x++) {
            int on = kind == 0 ? (x / size + y / size) & 1 : kind == 1 ? (x + y) / size & 1 : kind == 2 ? x % (2 * size) < size / 2 || y % (2 * size) < size / 2
                   : (x % 16 - 8) * (x % 16 - 8) + (y % 16 - 8) * (y % 16 - 8) < 30;
            uint8_t v = (uint8_t)((on ? 245 : 120) + (int)(bt_rand(&rng) >> 28) - 8);
            uint8_t *p = &px[(y * TEX + x) * 4];
            p[0] = p[1] = p[2] = v; p[3] = 255;
        }
        const uint32_t mips = 7;
        WGPUTexture t = bt_texture(&bt, "pattern", TEX, TEX, 1, mips, 1, SRGB, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst | WGPUTextureUsage_RenderAttachment);
        wgpuQueueWriteTexture(bt.queue, &(WGPUTexelCopyTextureInfo){.texture = t, .aspect = WGPUTextureAspect_All}, px, sizeof px, &(WGPUTexelCopyBufferLayout){.bytesPerRow = TEX * 4, .rowsPerImage = TEX}, &(WGPUExtent3D){TEX, TEX, 1});
        a_make_mips(&bt, t, SRGB, 1, mips);
        float hue = (float)i / MATERIALS * 6.283f, c[4] = {0.5f + 0.45f * cosf(hue), 0.5f + 0.45f * cosf(hue - 2.1f), 0.5f + 0.45f * cosf(hue + 2.1f), 1};
        wgpuQueueWriteBuffer(bt.queue, mat_b, (uint64_t)i * STRIDE, c, 16);
        mats[i] = a_group(&bt, "material", mat_l, A_LIST(WGPUBindGroupEntry, a_e_buf(0, mat_b, (uint64_t)i * STRIDE, 16), a_e_view(1, a_view_all(t)), a_e_sampler(2, samp)));
    }
    WGPUBindGroup frame_g = a_group(&bt, "frame", frame_l, A_LIST(WGPUBindGroupEntry, a_e_buf(0, frame_b, 0, sizeof(Frame)))), draw_g = a_group(&bt, "draw", draw_l, A_LIST(WGPUBindGroupEntry, a_e_buf(0, draw_b, 0, sizeof(Draw))));

    WGPUTextureView msaa_v = a_view_all(bt_texture(&bt, "color", a.width, a.height, 1, 1, a.samples, SRGB, WGPUTextureUsage_RenderAttachment)), depth_v = a_view_all(bt_texture(&bt, "depth", a.width, a.height, 1, 1, a.samples, DEPTH, WGPUTextureUsage_RenderAttachment));
    WGPUTexture out = bt_texture(&bt, "output", a.width, a.height, 1, 1, 1, SRGB, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView out_v = a_view_all(out);

    uint8_t *staging = calloc(DRAWS, STRIDE);
    double encode_ms = 0, finish_ms = 0;
    AFrames fr = {0};
    for (uint32_t frame = 0; frame < a.frames; frame++) {
        a_frame_begin(&bt, &fr);
        float t = (float)frame / 30;
        AV3 eye = a_v(30 * sinf(0.35f + t * 0.1f), 34, 66), at = a_v(0, -4, 6);
        Frame f = {.time = {t}};
        f.view_proj = bt_mul(bt_perspective(0.85f, (float)a.width / (float)a.height, 1, 400), bt_look_at(&eye.x, &at.x, (float[]){0, 1, 0}));
        memcpy(f.eye, &eye, 12);
        memcpy(f.sun, &sun, 12);
        wgpuQueueWriteBuffer(bt.queue, frame_b, 0, &f, sizeof f);
        for (int i = 0; i < DRAWS; i++) {
            float x = (float)(i % COLS) - COLS / 2 + 0.5f, z = (float)(i / COLS) - 90.5f, d = hypotf(x, z);
            float wave = 3.2f * sinf(d * 0.22f - 2.4f * t) * expf(-d * 0.012f) + 1.1f * sinf(x * 0.13f + t), hue = d * 0.055f - 0.5f * t + 0.6f * atan2f(z, x);
            Draw dr = {.model = a_trs(a_v(x, wave, z), t + (float)i * 0.37f, 0.7f * t + (float)i * 0.11f, a_v(0.95f, 0.95f, 0.95f)),
                       .color = {0.5f + 0.42f * cosf(hue), 0.45f + 0.38f * cosf(hue - 1.9f), 0.5f + 0.45f * cosf(hue + 2.0f), 1}};
            memcpy(staging + (size_t)i * STRIDE, &dr, sizeof dr);
        }
        wgpuQueueWriteBuffer(bt.queue, draw_b, 0, staging, DRAWS * STRIDE);

        double t0 = bt_now_ms();
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        bool ms = a.samples > 1;
        WGPURenderPassColorAttachment ca = a_color(ms ? msaa_v : out_v, ms ? out_v : NULL, WGPULoadOp_Clear, ms ? WGPUStoreOp_Discard : WGPUStoreOp_Store, 0.012, 0.016, 0.035, 1);
        WGPURenderPassDepthStencilAttachment da = {.view = depth_v, .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Discard, .depthClearValue = 1};
        WGPURenderPassEncoder r = a_pass(e, "draws", 1, &ca, &da);
        wgpuRenderPassEncoderSetBindGroup(r, 0, frame_g, 0, NULL);
        for (uint32_t i = 0; i < DRAWS; i++) {
            /* neighbours always differ in pipeline, material, mesh and offset */
            uint32_t k = i + i / COLS * 3, s = (k * 5 + k / LOOKS) % SHAPES, off = i * STRIDE;
            wgpuRenderPassEncoderSetPipeline(r, pipes[k % LOOKS]);
            wgpuRenderPassEncoderSetBindGroup(r, 1, mats[k * 7 % MATERIALS], 0, NULL);
            wgpuRenderPassEncoderSetBindGroup(r, 2, draw_g, 1, &off);
            wgpuRenderPassEncoderSetVertexBuffer(r, 0, vb[s], 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetIndexBuffer(r, ib[s], WGPUIndexFormat_Uint16, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderDrawIndexed(r, counts[s], 1, 0, 0, 0);
            tris += counts[s] / 3;
        }
        a_pass_end(r);
        double t1 = bt_now_ms();
        a_frame_end(&bt, &fr, e);
        if (frame || a.frames == 1) { encode_ms += t1 - t0; finish_ms += bt_now_ms() - t1; }
    }
    double cpu, wall, n = a.frames > 1 ? a.frames - 1 : 1;
    a_frames_done(&bt, &fr, &cpu, &wall);
    void *px = bt_read_texture(&bt, out, a.width, a.height, 4);
    bt_save_rgba8(&a, px, a.width, a.height);
    free(px);
    printf("{\"info\":\"many_draws\",\"draws\":%d,\"triangles_per_frame\":%llu,\"encode_us_per_draw\":%.4f,\"finish_and_submit_us_per_draw\":%.4f,\"us_per_draw\":%.4f}\n", DRAWS, (unsigned long long)(tris / a.frames), encode_ms * 1000 / n / DRAWS, finish_ms * 1000 / n / DRAWS, (encode_ms + finish_ms) * 1000 / n / DRAWS);
    return bt_finish(&bt, "many_draws", &a, cpu, wall, DRAWS, 0);
}
