/* FFT ocean at sunset: 3 x 512^2 cascades transformed on the GPU each frame, a displaced mesh of
 * about 1.8 million triangles with 4x MSAA, foam from the folding of the surface, scattering sky.
 * --samples is log2 of the FFT size. */
#include "../common/b_post.h"

typedef struct {
    BtMat4 view_proj, inv_view_proj;
    float eye[4], sun[4], heading[4], wind[4], cascades[3][4];
    uint32_t grid[2];
    float viewport[2];
} Ocean;
#define COLUMNS 1024u
#define ROWS 900u
#define SKY_W 2048u
#define SKY_H 512u
#define SLOT 256u

static WGPUBindGroupLayoutEntry entry(uint32_t binding) { return (WGPUBindGroupLayoutEntry){.binding = binding, .visibility = WGPUShaderStage_Compute}; }

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1920, 1080, 180, 9);
    if (a.samples < 6 || a.samples > 11) { fprintf(stderr, "--samples is log2 of the FFT size, 6 to 11\n"); return 2; }
    const uint32_t log_n = a.samples, n = 1u << log_n, groups = n / 8;
    Bt bt = bt_open();
    WGPUShaderModule m = bt_shader_file(&bt, "ocean.wgsl");
    const WGPUTextureUsage us = WGPUTextureUsage_StorageBinding | WGPUTextureUsage_TextureBinding;
    WGPUTexture spectrum = bt_texture(&bt, "spectrum", n, n, 3, 1, 1, WGPUTextureFormat_RGBA32Float, us);
    WGPUTexture butterflies = bt_texture(&bt, "butterflies", log_n, n, 1, 1, 1, WGPUTextureFormat_RGBA32Float, us);
    WGPUTexture field[2] = {bt_texture(&bt, "field a", n, n, 6, 1, 1, WGPUTextureFormat_RGBA32Float, us),
                            bt_texture(&bt, "field b", n, n, 6, 1, 1, WGPUTextureFormat_RGBA32Float, us)};
    WGPUTexture foam = bt_texture(&bt, "foam", n, n, 3, 1, 1, WGPUTextureFormat_R32Float, us);
    WGPUTexture maps[2] = {bt_texture(&bt, "displacement", n, n, 3, log_n + 1, 1, WGPUTextureFormat_RGBA16Float, us),
                           bt_texture(&bt, "derivatives", n, n, 3, log_n + 1, 1, WGPUTextureFormat_RGBA16Float, us)};
    WGPUTexture sky = bt_texture(&bt, "sky", SKY_W, SKY_H, 1, 1, 1, WGPUTextureFormat_RGBA16Float, us);
    const WGPUTextureViewDimension arr = WGPUTextureViewDimension_2DArray;
    WGPUTextureView v_spectrum = b_view(spectrum, arr, 0, 1, 0, 3), v_butterflies = wgpuTextureCreateView(butterflies, NULL);
    WGPUTextureView v_field[2] = {b_view(field[0], arr, 0, 1, 0, 6), b_view(field[1], arr, 0, 1, 0, 6)};
    WGPUTextureView v_foam = b_view(foam, arr, 0, 1, 0, 3), v_sky = wgpuTextureCreateView(sky, NULL), v_map[2], v_mip[2][12];
    for (int i = 0; i < 2; i++) {
        v_map[i] = b_view(maps[i], arr, 0, 0, 0, 3);
        for (uint32_t l = 0; l <= log_n; l++) v_mip[i][l] = b_view(maps[i], arr, l, 1, 0, 3);
    }
    WGPUSampler wave = b_sampler(&bt, WGPUAddressMode_Repeat, WGPUFilterMode_Linear, 16);
    WGPUSampler sky_sampler = wgpuDeviceCreateSampler(bt.device, &(WGPUSamplerDescriptor){.addressModeU = WGPUAddressMode_Repeat, .addressModeV = WGPUAddressMode_ClampToEdge,
        .addressModeW = WGPUAddressMode_ClampToEdge, .magFilter = WGPUFilterMode_Linear, .minFilter = WGPUFilterMode_Linear, .mipmapFilter = WGPUMipmapFilterMode_Linear, .lodMaxClamp = 32, .maxAnisotropy = 1});
    WGPUBuffer uniform = bt_buffer(&bt, "ocean", sizeof(Ocean), WGPUBufferUsage_Uniform, NULL);

    /* FFT stage parameters, one dynamic-offset slot each. */
    uint8_t slots[22 * SLOT] = {0};
    for (uint32_t s = 0; s < 2 * log_n; s++) memcpy(slots + s * SLOT, (uint32_t[]){s % log_n, s >= log_n}, 8);
    WGPUBuffer stages = bt_buffer(&bt, "stages", sizeof slots, WGPUBufferUsage_Uniform, slots);

    WGPUBindGroupLayoutEntry fe[3] = {entry(4), entry(5), entry(6)};
    fe[0].texture = (WGPUTextureBindingLayout){.sampleType = WGPUTextureSampleType_UnfilterableFloat, .viewDimension = WGPUTextureViewDimension_2D};
    fe[1].texture = (WGPUTextureBindingLayout){.sampleType = WGPUTextureSampleType_UnfilterableFloat, .viewDimension = arr};
    fe[2].storageTexture = (WGPUStorageTextureBindingLayout){.access = WGPUStorageTextureAccess_WriteOnly, .format = WGPUTextureFormat_RGBA32Float, .viewDimension = arr};
    WGPUBindGroupLayout fft_layouts[2] = {
        wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 3, .entries = fe}),
        b_dynamic_uniform_layout(&bt, WGPUShaderStage_Compute, 16)};
    WGPUConstantEntry size = {.key = bt_sv("LOG_SIZE"), .value = log_n};
    WGPUComputePipeline fft = b_compute_const(&bt, "fft", m, "fft_pass", b_pipeline_layout(&bt, fft_layouts, 2), NULL, 0);
    WGPUComputePipeline make_spectrum = b_compute_const(&bt, "spectrum", m, "make_spectrum", NULL, &size, 1);
    WGPUComputePipeline make_butterflies = b_compute_const(&bt, "butterflies", m, "make_butterflies", NULL, &size, 1);
    WGPUComputePipeline evolve = b_compute_const(&bt, "evolve", m, "evolve", NULL, &size, 1);
    WGPUComputePipeline assemble = bt_compute(&bt, "assemble", m, "assemble", NULL);
    WGPUComputePipeline make_mip = bt_compute(&bt, "mip", m, "make_mip", NULL);
    WGPUComputePipeline make_sky = bt_compute(&bt, "sky", m, "make_sky", NULL);

    WGPUBindGroup g_spectrum = B_CGROUP(&bt, make_spectrum, 0, B_BUF(0, uniform), B_TEX(1, v_spectrum));
    WGPUBindGroup g_butterflies = B_CGROUP(&bt, make_butterflies, 0, B_TEX(2, v_butterflies));
    WGPUBindGroup g_evolve = B_CGROUP(&bt, evolve, 0, B_BUF(0, uniform), B_TEX(3, v_spectrum), B_TEX(6, v_field[0]));
    WGPUBindGroup g_fft[2];
    for (int i = 0; i < 2; i++) g_fft[i] = B_GROUP(&bt, fft_layouts[0], B_TEX(4, v_butterflies), B_TEX(5, v_field[i]), B_TEX(6, v_field[1 - i]));
    WGPUBindGroup g_stage = B_GROUP(&bt, fft_layouts[1], B_RANGE(0, stages, 0, 16));
    WGPUBindGroup g_assemble = B_CGROUP(&bt, assemble, 0, B_BUF(0, uniform), B_TEX(5, v_field[0]), B_TEX(7, v_mip[0][0]), B_TEX(8, v_mip[1][0]), B_TEX(9, v_foam));
    WGPUBindGroup g_mip[2][12];
    for (int i = 0; i < 2; i++) for (uint32_t l = 1; l <= log_n; l++) g_mip[i][l] = B_CGROUP(&bt, make_mip, 0, B_TEX(10, v_mip[i][l - 1]), B_TEX(7, v_mip[i][l]));
    WGPUBindGroup g_sky = B_CGROUP(&bt, make_sky, 0, B_BUF(0, uniform), B_TEX(11, v_sky));

    WGPUTexture hdr = bt_texture(&bt, "hdr", a.width, a.height, 1, 1, 1, WGPUTextureFormat_RGBA16Float, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding);
    WGPUTexture msaa = bt_texture(&bt, "hdr msaa", a.width, a.height, 1, 1, 4, WGPUTextureFormat_RGBA16Float, WGPUTextureUsage_RenderAttachment);
    WGPUTexture depth = bt_texture(&bt, "depth", a.width, a.height, 1, 1, 4, WGPUTextureFormat_Depth32Float, WGPUTextureUsage_RenderAttachment);
    WGPUTextureView v_hdr = wgpuTextureCreateView(hdr, NULL), v_msaa = wgpuTextureCreateView(msaa, NULL), v_depth = wgpuTextureCreateView(depth, NULL);
    WGPURenderPipeline draw[2];
    for (int i = 0; i < 2; i++) {
        WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA16Float, .writeMask = WGPUColorWriteMask_All};
        WGPUFragmentState fs = {.module = m, .entryPoint = bt_sv(i ? "water_fs" : "sky_fs"), .targetCount = 1, .targets = &ct};
        WGPUDepthStencilState ds = {.format = WGPUTextureFormat_Depth32Float, .depthWriteEnabled = i ? WGPUOptionalBool_True : WGPUOptionalBool_False,
                                    .depthCompare = i ? WGPUCompareFunction_Less : WGPUCompareFunction_LessEqual, .stencilReadMask = ~0u, .stencilWriteMask = ~0u};
        draw[i] = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){.label = bt_sv(i ? "water" : "sky"),
            .vertex = {.module = m, .entryPoint = bt_sv(i ? "water_vs" : "sky_vs"), .constantCount = i, .constants = &size},
            .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .depthStencil = &ds, .multisample = {.count = 4, .mask = ~0u}, .fragment = &fs});
    }
    WGPUBindGroup g_draw[2] = {
        B_RGROUP(&bt, draw[0], 0, B_BUF(0, uniform), B_TEX(12, v_sky), B_SAMP(13, sky_sampler)),
        B_RGROUP(&bt, draw[1], 0, B_BUF(0, uniform), B_TEX(12, v_sky), B_SAMP(13, sky_sampler), B_TEX(14, v_map[0]), B_TEX(15, v_map[1]), B_SAMP(16, wave))};

    const uint32_t index_count = (COLUMNS - 1) * (ROWS - 1) * 6;
    uint32_t *indices = malloc(index_count * 4ull), *ip = indices;
    for (uint32_t r = 0; r + 1 < ROWS; r++) for (uint32_t c = 0; c + 1 < COLUMNS; c++) {
        uint32_t i = r * COLUMNS + c;
        *ip++ = i; *ip++ = i + 1; *ip++ = i + COLUMNS; *ip++ = i + 1; *ip++ = i + COLUMNS + 1; *ip++ = i + COLUMNS;
    }
    WGPUBuffer ib = bt_buffer(&bt, "indices", index_count * 4ull, WGPUBufferUsage_Index, indices);
    free(indices);
    BPost post = b_post_create(&bt, v_hdr, a.width, a.height, 1.0f, 0.10f, 0.7f, 1.08f);

    double cpu = 0, t0 = bt_now_ms();
    uint64_t dispatches = 0;
    for (uint32_t f = 0; f < a.frames; f++) {
        double c0 = bt_now_ms();
        float t = f / 60.0f, aspect = (float)a.width / a.height, fov = 0.85f;
        Ocean u = {.sun = {0.10f, 0.070f, 1.0f, 24.0f}, .wind = {0.75f, 0.70f, 15.0f, 150000.0f}, .grid = {COLUMNS, ROWS}, .viewport = {(float)a.width, (float)a.height}};
        BVec3 sun = b_norm(b_v3(u.sun[0], u.sun[1], u.sun[2]));
        memcpy(u.sun, &sun, 12);
        float wl = hypotf(u.wind[0], u.wind[1]);
        u.wind[0] /= wl; u.wind[1] /= wl;
        const float patch[3] = {389, 67.3f, 13.1f}, chop[3] = {1.55f, 1.35f, 1.1f}, tau = 6.2831853f;
        for (int i = 0; i < 3; i++) {
            u.cascades[i][0] = patch[i];
            u.cascades[i][1] = i ? 6 * tau / patch[i] : 0.0001f;
            u.cascades[i][2] = i < 2 ? 6 * tau / patch[i + 1] : 1e9f;
            u.cascades[i][3] = chop[i];
        }
        float eye[3] = {0.8f * t, 6.2f + 0.5f * sinf(0.7f * t), 2.5f * t}, at[3] = {eye[0] - 0.13f, eye[1] - 0.065f, eye[2] + 1}, up[3] = {0.02f * sinf(0.5f * t), 1, 0};
        u.view_proj = bt_mul(bt_perspective(fov, aspect, 0.1f, 40000), bt_look_at(eye, at, up));
        u.inv_view_proj = bt_inverse(u.view_proj);
        memcpy(u.eye, eye, 12);
        u.eye[3] = 20 + t;
        float hl = hypotf(at[0] - eye[0], at[2] - eye[2]);
        u.heading[0] = (at[0] - eye[0]) / hl;
        u.heading[1] = (at[2] - eye[2]) / hl;
        u.heading[2] = atanf(tanf(fov / 2) * aspect) * 1.25f;
        u.heading[3] = powf(20000 / 0.4f, 1.0f / (ROWS - 1));
        wgpuQueueWriteBuffer(bt.queue, uniform, 0, &u, sizeof u);

        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        if (!f) {
            b_dispatch(e, make_spectrum, &g_spectrum, 1, groups, groups, 1);
            b_dispatch(e, make_butterflies, &g_butterflies, 1, log_n, n / 64, 1);
            b_dispatch(e, make_sky, &g_sky, 1, SKY_W / 8, SKY_H / 8, 1);
            dispatches += 3;
        }
        b_dispatch(e, evolve, &g_evolve, 1, groups, groups, 1);
        WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
        wgpuComputePassEncoderSetPipeline(c, fft);
        for (uint32_t s = 0; s < 2 * log_n; s++) {
            wgpuComputePassEncoderSetBindGroup(c, 0, g_fft[s & 1], 0, NULL);
            wgpuComputePassEncoderSetBindGroup(c, 1, g_stage, 1, &(uint32_t){s * SLOT});
            wgpuComputePassEncoderDispatchWorkgroups(c, groups, groups, 1);
        }
        wgpuComputePassEncoderEnd(c);
        wgpuComputePassEncoderRelease(c);
        b_dispatch(e, assemble, &g_assemble, 1, groups, groups, 1);
        for (int i = 0; i < 2; i++) for (uint32_t l = 1; l <= log_n; l++) {
            uint32_t g = ((n >> l) + 7) / 8;
            b_dispatch(e, make_mip, &g_mip[i][l], 1, g, g, 1);
        }
        dispatches += 2 + 4 * log_n;

        WGPURenderPassColorAttachment ca = {.view = v_msaa, .resolveTarget = v_hdr, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Discard};
        WGPURenderPassDepthStencilAttachment da = {.view = v_depth, .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Discard, .depthClearValue = 1};
        WGPURenderPassEncoder r = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &ca, .depthStencilAttachment = &da});
        wgpuRenderPassEncoderSetPipeline(r, draw[1]);
        wgpuRenderPassEncoderSetBindGroup(r, 0, g_draw[1], 0, NULL);
        wgpuRenderPassEncoderSetIndexBuffer(r, ib, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
        wgpuRenderPassEncoderDrawIndexed(r, index_count, 1, 0, 0, 0);
        wgpuRenderPassEncoderSetPipeline(r, draw[0]);
        wgpuRenderPassEncoderSetBindGroup(r, 0, g_draw[0], 0, NULL);
        wgpuRenderPassEncoderDraw(r, 3, 1, 0, 0);
        wgpuRenderPassEncoderEnd(r);
        wgpuRenderPassEncoderRelease(r);
        b_post_run(&post, e);
        cpu += bt_now_ms() - c0;
        cpu += b_submit(&bt, e);
    }
    bt_wait(&bt);
    double wall = bt_now_ms() - t0;
    b_post_save(&bt, &post, &a);
    return bt_finish(&bt, "ocean", &a, cpu / a.frames, wall / a.frames, a.frames * 3ull, dispatches + post.dispatches);
}
