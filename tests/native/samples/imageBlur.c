/* Port of webgpu-samples/sample/imageBlur (unmodified upstream WGSL).
 * Generates a deterministic procedural high-contrast test pattern stand-in. */
#include "../common/bt.h"

#define SRC_W 512u
#define SRC_H 512u
#define TILE_DIM 128u
#define FILTER_SIZE 15u
#define ITERATIONS 2u

static uint8_t *make_test_image(uint32_t w, uint32_t h) {
    uint8_t *img = malloc((size_t)w * h * 4);
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            float u = (float)x / (float)w;
            float v = (float)y / (float)h;
            float dx = u - 0.5f, dy = v - 0.5f;
            float dist = sqrtf(dx * dx + dy * dy);
            int chk = ((x / 32) + (y / 32)) & 1;
            float r = chk ? 0.88f : 0.12f;
            float g = chk ? 0.35f + 0.55f * u : 0.18f + 0.45f * v;
            float b = chk ? 0.20f + 0.65f * v : 0.72f - 0.40f * u;
            if (dist < 0.36f) {
                float ring = sinf(dist * 75.0f);
                r = 0.5f + 0.5f * ring;
                g = 0.5f + 0.5f * cosf(atan2f(dy, dx) * 6.0f);
                b = 0.25f + 0.70f * (1.0f - dist / 0.36f);
            }
            if (fabsf(dx) < 0.04f || fabsf(dy) < 0.04f) {
                r = 0.98f; g = 0.95f; b = 0.18f;
            }
            size_t idx = ((size_t)y * w + x) * 4;
            img[idx + 0] = (uint8_t)(fminf(fmaxf(r, 0.0f), 1.0f) * 255.0f);
            img[idx + 1] = (uint8_t)(fminf(fmaxf(g, 0.0f), 1.0f) * 255.0f);
            img[idx + 2] = (uint8_t)(fminf(fmaxf(b, 0.0f), 1.0f) * 255.0f);
            img[idx + 3] = 255;
        }
    }
    return img;
}

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1280, 720, 36, 1);
    Bt bt = bt_open();

    WGPUShaderModule blur_mod = bt_shader_file(&bt, "imageBlur/blur.wgsl");
    WGPUShaderModule quad_mod = bt_shader_file(&bt, "imageBlur/fullscreenTexturedQuad.wgsl");

    WGPUComputePipeline blur_pipe = bt_compute(&bt, "blur", blur_mod, "main", NULL);

    WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState frag = {.module = quad_mod, .entryPoint = bt_sv("frag_main"), .targetCount = 1, .targets = &ct};
    WGPURenderPipeline quad_pipe = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("fullscreenQuad"),
        .vertex = {.module = quad_mod, .entryPoint = bt_sv("vert_main")},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
        .multisample = {.count = 1, .mask = ~0u},
        .fragment = &frag,
    });

    WGPUSampler sampler = wgpuDeviceCreateSampler(bt.device, &(WGPUSamplerDescriptor){
        .magFilter = WGPUFilterMode_Linear, .minFilter = WGPUFilterMode_Linear,
        .lodMaxClamp = 32.0f, .maxAnisotropy = 1,
    });

    uint8_t *img = make_test_image(SRC_W, SRC_H);
    WGPUTexture src_tex = bt_texture(&bt, "src", SRC_W, SRC_H, 1, 1, 1,
        WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst);
    WGPUTexelCopyTextureInfo dst_copy = {.texture = src_tex, .aspect = WGPUTextureAspect_All};
    WGPUTexelCopyBufferLayout src_layout = {.bytesPerRow = SRC_W * 4, .rowsPerImage = SRC_H};
    wgpuQueueWriteTexture(bt.queue, &dst_copy, img, (size_t)SRC_W * SRC_H * 4, &src_layout, &(WGPUExtent3D){SRC_W, SRC_H, 1});
    free(img);

    WGPUTexture ping[2];
    WGPUTextureView ping_view[2];
    for (int i = 0; i < 2; i++) {
        ping[i] = bt_texture(&bt, "ping", SRC_W, SRC_H, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm,
            WGPUTextureUsage_CopyDst | WGPUTextureUsage_StorageBinding | WGPUTextureUsage_TextureBinding);
        ping_view[i] = wgpuTextureCreateView(ping[i], NULL);
    }
    WGPUTextureView src_view = wgpuTextureCreateView(src_tex, NULL);

    uint32_t zero = 0, one = 1;
    WGPUBuffer buf0 = bt_buffer(&bt, "flip0", 4, WGPUBufferUsage_Uniform, &zero);
    WGPUBuffer buf1 = bt_buffer(&bt, "flip1", 4, WGPUBufferUsage_Uniform, &one);

    uint32_t block_dim = TILE_DIM - FILTER_SIZE;
    uint32_t params_val[2] = {FILTER_SIZE + 1, block_dim};
    WGPUBuffer params_buf = bt_buffer(&bt, "params", sizeof params_val, WGPUBufferUsage_Uniform, params_val);

    WGPUBindGroupLayout cs_bgl0 = wgpuComputePipelineGetBindGroupLayout(blur_pipe, 0);
    WGPUBindGroupLayout cs_bgl1 = wgpuComputePipelineGetBindGroupLayout(blur_pipe, 1);

    WGPUBindGroupEntry c0_entries[2] = {
        {.binding = 0, .sampler = sampler},
        {.binding = 1, .buffer = params_buf, .size = sizeof params_val},
    };
    WGPUBindGroup bg_const = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = cs_bgl0, .entryCount = 2, .entries = c0_entries});

    WGPUBindGroupEntry g0[3] = {
        {.binding = 1, .textureView = src_view},
        {.binding = 2, .textureView = ping_view[0]},
        {.binding = 3, .buffer = buf0, .size = 4},
    };
    WGPUBindGroupEntry g1[3] = {
        {.binding = 1, .textureView = ping_view[0]},
        {.binding = 2, .textureView = ping_view[1]},
        {.binding = 3, .buffer = buf1, .size = 4},
    };
    WGPUBindGroupEntry g2[3] = {
        {.binding = 1, .textureView = ping_view[1]},
        {.binding = 2, .textureView = ping_view[0]},
        {.binding = 3, .buffer = buf0, .size = 4},
    };
    WGPUBindGroup bg0 = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = cs_bgl1, .entryCount = 3, .entries = g0});
    WGPUBindGroup bg1 = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = cs_bgl1, .entryCount = 3, .entries = g1});
    WGPUBindGroup bg2 = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = cs_bgl1, .entryCount = 3, .entries = g2});

    WGPUBindGroupLayout quad_bgl = wgpuRenderPipelineGetBindGroupLayout(quad_pipe, 0);
    WGPUBindGroupEntry qe[2] = {
        {.binding = 0, .sampler = sampler},
        {.binding = 1, .textureView = ping_view[1]},
    };
    WGPUBindGroup quad_bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = quad_bgl, .entryCount = 2, .entries = qe});

    WGPUTexture color_tex = bt_texture(&bt, "color", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView color_view = wgpuTextureCreateView(color_tex, NULL);

    uint32_t gx = (SRC_W + block_dim - 1) / block_dim;
    uint32_t gy = (SRC_H + 3) / 4;
    uint32_t gx2 = (SRC_H + block_dim - 1) / block_dim;
    uint32_t gy2 = (SRC_W + 3) / 4;

    double cpu_sum = 0.0, t_wall0 = bt_now_ms();
    for (uint32_t f = 0; f < a.frames; f++) {
        double t0 = bt_now_ms();
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        {
            WGPUComputePassEncoder cp = wgpuCommandEncoderBeginComputePass(enc, NULL);
            wgpuComputePassEncoderSetPipeline(cp, blur_pipe);
            wgpuComputePassEncoderSetBindGroup(cp, 0, bg_const, 0, NULL);

            wgpuComputePassEncoderSetBindGroup(cp, 1, bg0, 0, NULL);
            wgpuComputePassEncoderDispatchWorkgroups(cp, gx, gy, 1);

            wgpuComputePassEncoderSetBindGroup(cp, 1, bg1, 0, NULL);
            wgpuComputePassEncoderDispatchWorkgroups(cp, gx2, gy2, 1);

            for (uint32_t it = 1; it < ITERATIONS; it++) {
                wgpuComputePassEncoderSetBindGroup(cp, 1, bg2, 0, NULL);
                wgpuComputePassEncoderDispatchWorkgroups(cp, gx, gy, 1);
                wgpuComputePassEncoderSetBindGroup(cp, 1, bg1, 0, NULL);
                wgpuComputePassEncoderDispatchWorkgroups(cp, gx2, gy2, 1);
            }
            wgpuComputePassEncoderEnd(cp);
            wgpuComputePassEncoderRelease(cp);
        }
        {
            WGPURenderPassColorAttachment ca = {
                .view = color_view, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
                .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0, 0, 0, 1},
            };
            WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
                .colorAttachmentCount = 1, .colorAttachments = &ca});
            wgpuRenderPassEncoderSetPipeline(rp, quad_pipe);
            wgpuRenderPassEncoderSetBindGroup(rp, 0, quad_bg, 0, NULL);
            wgpuRenderPassEncoderDraw(rp, 6, 1, 0, 0);
            wgpuRenderPassEncoderEnd(rp);
            wgpuRenderPassEncoderRelease(rp);
        }
        bt_submit(&bt, enc);
        cpu_sum += bt_now_ms() - t0;
    }
    bt_wait(&bt);
    double wall_total = bt_now_ms() - t_wall0;

    void *px = bt_read_texture(&bt, color_tex, a.width, a.height, 4);
    bt_save_rgba8(&a, px, a.width, a.height);
    free(px);

    wgpuTextureViewRelease(color_view); wgpuTextureRelease(color_tex);
    wgpuBindGroupRelease(quad_bg); wgpuBindGroupLayoutRelease(quad_bgl);
    wgpuBindGroupRelease(bg2); wgpuBindGroupRelease(bg1); wgpuBindGroupRelease(bg0); wgpuBindGroupRelease(bg_const);
    wgpuBindGroupLayoutRelease(cs_bgl1); wgpuBindGroupLayoutRelease(cs_bgl0);
    wgpuBufferRelease(params_buf); wgpuBufferRelease(buf1); wgpuBufferRelease(buf0);
    wgpuTextureViewRelease(src_view); wgpuTextureRelease(src_tex);
    for (int i = 0; i < 2; i++) { wgpuTextureViewRelease(ping_view[i]); wgpuTextureRelease(ping[i]); }
    wgpuSamplerRelease(sampler);
    wgpuRenderPipelineRelease(quad_pipe); wgpuComputePipelineRelease(blur_pipe);
    wgpuShaderModuleRelease(quad_mod); wgpuShaderModuleRelease(blur_mod);
    return bt_finish(&bt, "imageBlur", &a, cpu_sum / a.frames, wall_total / a.frames, a.frames, a.frames * (ITERATIONS * 2ull));
}
