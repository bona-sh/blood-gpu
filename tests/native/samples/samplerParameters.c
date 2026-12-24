/* Port of webgpu-samples/sample/samplerParameters (unmodified upstream WGSL).
 * Exercises pipeline override constants, 4-level custom colored mipmaps, linear/anisotropic
 * sampler filtering, setViewport grid, firstInstance, and vertex-stage storage buffers. */
#include "../common/bt.h"

#define MIP_LEVELS 4u
#define TEX_BASE_SIZE 16u
#define GRID_SIZE 4u
#define PI 3.14159265358979323846f

static BtMat4 mat4_id(void) { return (BtMat4){{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}}; }
static BtMat4 mat4_translate(float x, float y, float z) {
    return (BtMat4){{1,0,0,0, 0,1,0,0, 0,0,1,0, x,y,z,1}};
}
static BtMat4 mat4_scale(float x, float y, float z) {
    return (BtMat4){{x,0,0,0, 0,y,0,0, 0,0,z,0, 0,0,0,1}};
}
static BtMat4 mat4_rotate_x(float a) {
    float c = cosf(a), s = sinf(a);
    return (BtMat4){{1,0,0,0, 0,c,s,0, 0,-s,c,0, 0,0,0,1}};
}
static BtMat4 mat4_rotate_z(float a) {
    float c = cosf(a), s = sinf(a);
    return (BtMat4){{c,s,0,0, -s,c,0,0, 0,0,1,0, 0,0,0,1}};
}

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1280, 720, 36, 1);
    Bt bt = bt_open();

    WGPUShaderModule sq_mod = bt_shader_file(&bt, "samplerParameters/texturedSquare.wgsl");
    WGPUShaderModule show_mod = bt_shader_file(&bt, "samplerParameters/showTexture.wgsl");

    /* Fit the 4x4 square grid centered inside the 1280x720 offscreen canvas */
    uint32_t board = a.width < a.height ? a.width : a.height;
    uint32_t off_x = (a.width - board) / 2;
    uint32_t off_y = (a.height - board) / 2;
    uint32_t vp_stride = board / GRID_SIZE;
    uint32_t vp_size = vp_stride - 4;

    /* 4-level differently colored checkerboard mipmap (matching samplerParameters/main.ts) */
    WGPUTexture checker = bt_texture(&bt, "checkerboard", TEX_BASE_SIZE, TEX_BASE_SIZE, 1, MIP_LEVELS, 1,
        WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_CopyDst | WGPUTextureUsage_TextureBinding);
    static const uint8_t kColors[MIP_LEVELS][4] = {
        {255, 255, 255, 255}, /* mip 0: white */
        { 30, 136, 229, 255}, /* mip 1: blue */
        {255, 193,   7, 255}, /* mip 2: yellow */
        {216,  27,  96, 255}, /* mip 3: pink */
    };
    for (uint32_t mip = 0; mip < MIP_LEVELS; mip++) {
        uint32_t sz = 1u << (MIP_LEVELS - mip);
        uint8_t *data = malloc((size_t)sz * sz * 4);
        for (uint32_t y = 0; y < sz; y++) {
            for (uint32_t x = 0; x < sz; x++) {
                const uint8_t *c = ((x + y) & 1) ? kColors[mip] : (const uint8_t[4]){0, 0, 0, 255};
                memcpy(data + ((size_t)y * sz + x) * 4, c, 4);
            }
        }
        WGPUTexelCopyTextureInfo dst = {.texture = checker, .mipLevel = mip, .aspect = WGPUTextureAspect_All};
        WGPUTexelCopyBufferLayout src = {.bytesPerRow = sz * 4, .rowsPerImage = sz};
        wgpuQueueWriteTexture(bt.queue, &dst, data, (size_t)sz * sz * 4, &src, &(WGPUExtent3D){sz, sz, 1});
        free(data);
    }
    WGPUTextureView checker_view = wgpuTextureCreateView(checker, NULL);

    WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};

    WGPUFragmentState show_fs = {.module = show_mod, .entryPoint = bt_sv("fmain"), .targetCount = 1, .targets = &ct};
    WGPURenderPipeline show_pipe = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("showTexture"),
        .vertex = {.module = show_mod, .entryPoint = bt_sv("vmain")},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
        .multisample = {.count = 1, .mask = ~0u},
        .fragment = &show_fs,
    });
    WGPUBindGroupLayout show_bgl = wgpuRenderPipelineGetBindGroupLayout(show_pipe, 0);
    WGPUBindGroup show_bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = show_bgl, .entryCount = 1,
        .entries = &(WGPUBindGroupEntry){.binding = 0, .textureView = checker_view}});

    WGPUConstantEntry sq_consts[2] = {
        {.key = bt_sv("kTextureBaseSize"), .value = (double)TEX_BASE_SIZE},
        {.key = bt_sv("kViewportSize"), .value = (double)vp_size},
    };
    WGPUFragmentState sq_fs = {.module = sq_mod, .entryPoint = bt_sv("fmain"), .targetCount = 1, .targets = &ct};
    WGPURenderPipeline sq_pipe = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("texturedSquare"),
        .vertex = {.module = sq_mod, .entryPoint = bt_sv("vmain"), .constantCount = 2, .constants = sq_consts},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
        .multisample = {.count = 1, .mask = ~0u},
        .fragment = &sq_fs,
    });
    WGPUBindGroupLayout sq_bgl = wgpuRenderPipelineGetBindGroupLayout(sq_pipe, 0);

    /* 15 transform matrices matching samplerParameters/main.ts */
    const float row_scales[4] = {2.0f, 1.0f, 0.9f, 0.3f};
    BtMat4 mats[15];
    for (int i = 0; i < 15; i++) {
        float sc = row_scales[i / 4];
        BtMat4 base;
        switch (i % 4) {
            case 0: base = mat4_rotate_z(PI / 16.0f); break;
            case 1: base = mat4_id(); break;
            case 2: base = mat4_rotate_x(-PI * 0.3f); break;
            default: base = mat4_rotate_x(-PI * 0.42f); break;
        }
        mats[i] = bt_mul(base, mat4_scale(sc, sc, 1.0f));
    }
    WGPUBuffer mat_buf = bt_buffer(&bt, "matrices", sizeof mats, WGPUBufferUsage_Storage, mats);

    WGPUBuffer cfg_buf = bt_buffer(&bt, "config", 128, WGPUBufferUsage_Uniform, NULL);
    const float cam_dist = 3.0f;
    BtMat4 vp = bt_mul(bt_perspective(2.0f * atanf(1.0f / cam_dist), 1.0f, 0.1f, 100.0f),
                       mat4_translate(0.0f, 0.0f, -cam_dist));
    wgpuQueueWriteBuffer(bt.queue, cfg_buf, 0, &vp, sizeof vp);

    WGPUSampler sampler = wgpuDeviceCreateSampler(bt.device, &(WGPUSamplerDescriptor){
        .addressModeU = WGPUAddressMode_Repeat,
        .addressModeV = WGPUAddressMode_Repeat,
        .magFilter = WGPUFilterMode_Linear,
        .minFilter = WGPUFilterMode_Linear,
        .mipmapFilter = WGPUMipmapFilterMode_Linear,
        .lodMinClamp = 0.0f,
        .lodMaxClamp = 4.0f,
        .maxAnisotropy = 4,
    });
    WGPUBindGroupEntry sq_entries[4] = {
        {.binding = 0, .buffer = cfg_buf, .size = 128},
        {.binding = 1, .buffer = mat_buf, .size = sizeof mats},
        {.binding = 2, .sampler = sampler},
        {.binding = 3, .textureView = checker_view},
    };
    WGPUBindGroup sq_bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = sq_bgl, .entryCount = 4, .entries = sq_entries});

    WGPUTexture color_tex = bt_texture(&bt, "color", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView color_view = wgpuTextureCreateView(color_tex, NULL);

    double cpu_sum = 0.0, t_wall0 = bt_now_ms();
    for (uint32_t f = 0; f < a.frames; f++) {
        double t0 = bt_now_ms();
        float t = (float)(f + 1) * 0.05f;
        /* Use flangeLogSize = 3.0 (flange = 3.5) with repeat addressing to fill viewports with rich mipmap transitions */
        float cfg_tail[4] = {cosf(t) * 0.1f, sinf(t) * 0.1f, 3.5f, 0.0f};
        wgpuQueueWriteBuffer(bt.queue, cfg_buf, 64, cfg_tail, sizeof cfg_tail);

        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPURenderPassColorAttachment ca = {
            .view = color_view, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
            .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0.2, 0.2, 0.2, 1.0},
        };
        WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
            .colorAttachmentCount = 1, .colorAttachments = &ca});

        wgpuRenderPassEncoderSetPipeline(rp, sq_pipe);
        wgpuRenderPassEncoderSetBindGroup(rp, 0, sq_bg, 0, NULL);
        for (uint32_t i = 0; i < 15; i++) {
            float vx = (float)(off_x + vp_stride * (i % GRID_SIZE) + 2);
            float vy = (float)(off_y + vp_stride * (i / GRID_SIZE) + 2);
            wgpuRenderPassEncoderSetViewport(rp, vx, vy, (float)vp_size, (float)vp_size, 0.0f, 1.0f);
            wgpuRenderPassEncoderDraw(rp, 6, 1, 0, i);
        }

        /* Bottom-right cell: show all 4 mip levels directly via textureLoad */
        wgpuRenderPassEncoderSetPipeline(rp, show_pipe);
        wgpuRenderPassEncoderSetBindGroup(rp, 0, show_bg, 0, NULL);
        float lx = (float)(off_x + (GRID_SIZE - 1) * vp_stride + 2);
        float ly = (float)(off_y + (GRID_SIZE - 1) * vp_stride + 2);
        float s0 = (float)vp_size * 0.62f;
        float s1 = s0 * 0.5f, s2 = s1 * 0.5f, s3 = s2 * 0.5f;
        wgpuRenderPassEncoderSetViewport(rp, lx, ly, s0, s0, 0.0f, 1.0f);
        wgpuRenderPassEncoderDraw(rp, 6, 1, 0, 0);
        wgpuRenderPassEncoderSetViewport(rp, lx + s0, ly, s1, s1, 0.0f, 1.0f);
        wgpuRenderPassEncoderDraw(rp, 6, 1, 0, 1);
        wgpuRenderPassEncoderSetViewport(rp, lx + s0, ly + s1, s2, s2, 0.0f, 1.0f);
        wgpuRenderPassEncoderDraw(rp, 6, 1, 0, 2);
        wgpuRenderPassEncoderSetViewport(rp, lx + s0, ly + s1 + s2, s3, s3, 0.0f, 1.0f);
        wgpuRenderPassEncoderDraw(rp, 6, 1, 0, 3);

        wgpuRenderPassEncoderEnd(rp);
        wgpuRenderPassEncoderRelease(rp);
        bt_submit(&bt, enc);
        cpu_sum += bt_now_ms() - t0;
    }
    bt_wait(&bt);
    double wall_total = bt_now_ms() - t_wall0;

    void *px = bt_read_texture(&bt, color_tex, a.width, a.height, 4);
    bt_save_rgba8(&a, px, a.width, a.height);
    free(px);

    wgpuTextureViewRelease(color_view); wgpuTextureRelease(color_tex);
    wgpuBindGroupRelease(sq_bg); wgpuSamplerRelease(sampler);
    wgpuBufferRelease(cfg_buf); wgpuBufferRelease(mat_buf);
    wgpuBindGroupLayoutRelease(sq_bgl); wgpuRenderPipelineRelease(sq_pipe);
    wgpuBindGroupRelease(show_bg); wgpuBindGroupLayoutRelease(show_bgl); wgpuRenderPipelineRelease(show_pipe);
    wgpuTextureViewRelease(checker_view); wgpuTextureRelease(checker);
    wgpuShaderModuleRelease(show_mod); wgpuShaderModuleRelease(sq_mod);
    return bt_finish(&bt, "samplerParameters", &a, cpu_sum / a.frames, wall_total / a.frames, a.frames * 19ull, 0);
}
