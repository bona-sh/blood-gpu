/* Port of webgpu-samples/sample/particles (unmodified upstream WGSL).
 * Generates a deterministic procedural RGBA8 emblem texture stand-in for the probability map. */
#include "../common/bt.h"

#define NUM_PARTICLES 49984u /* multiple of workgroup_size 64 (upstream: 50000) */
#define TEX_SIZE 256u
#define MIP_LEVELS 9u
#define PI 3.14159265358979323846f

static BtMat4 mat4_translate(float x, float y, float z) {
    return (BtMat4){{1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  x, y, z, 1}};
}
static BtMat4 mat4_rotate_x(float a) {
    float c = cosf(a), s = sinf(a);
    return (BtMat4){{1, 0, 0, 0,  0, c, s, 0,  0, -s, c, 0,  0, 0, 0, 1}};
}

static float half_to_float(uint16_t h) {
    uint32_t sign = (uint32_t)(h & 0x8000u) << 16;
    uint32_t exp = (h >> 10) & 0x1Fu;
    uint32_t mant = h & 0x3FFu;
    uint32_t bits;
    if (exp == 0) {
        if (mant == 0) bits = sign;
        else {
            exp = 127 - 14;
            while ((mant & 0x400u) == 0) { mant <<= 1; exp--; }
            mant &= 0x3FFu;
            bits = sign | (exp << 23) | (mant << 13);
        }
    } else if (exp == 31) {
        bits = sign | 0x7F800000u | (mant << 13);
    } else {
        bits = sign | ((exp + 112u) << 23) | (mant << 13);
    }
    float f;
    memcpy(&f, &bits, sizeof f);
    return f;
}

static bool in_tri(float px, float py, float ax, float ay, float bx, float by, float cx, float cy) {
    float d1 = (px - bx) * (ay - by) - (ax - bx) * (py - by);
    float d2 = (px - cx) * (by - cy) - (bx - cx) * (py - cy);
    float d3 = (px - ax) * (cy - ay) - (cx - ax) * (py - ay);
    bool neg = (d1 < 0) || (d2 < 0) || (d3 < 0);
    bool pos = (d1 > 0) || (d2 > 0) || (d3 > 0);
    return !(neg && pos);
}

static uint8_t *make_emblem_texture(uint32_t sz) {
    uint8_t *img = calloc((size_t)sz * sz * 4, 1);
    for (uint32_t y = 0; y < sz; y++) {
        for (uint32_t x = 0; x < sz; x++) {
            float u = ((float)x + 0.5f) / (float)sz;
            float v = ((float)y + 0.5f) / (float)sz;
            /* Stylized multi-triangle geometric WebGPU-like emblem */
            bool t_big  = in_tri(u, v, 0.10f, 0.20f, 0.62f, 0.20f, 0.36f, 0.82f);
            bool t_mid  = in_tri(u, v, 0.42f, 0.80f, 0.68f, 0.22f, 0.90f, 0.80f);
            bool t_top  = in_tri(u, v, 0.56f, 0.20f, 0.88f, 0.20f, 0.72f, 0.54f);
            bool ring   = fabsf(sqrtf((u - 0.5f)*(u - 0.5f) + (v - 0.5f)*(v - 0.5f)) - 0.43f) < 0.025f;
            float r = 0, g = 0, b = 0, al = 0;
            if (ring)  { r = 0.25f; g = 0.75f; b = 1.00f; al = 0.85f; }
            if (t_big) { r = 0.08f + 0.30f * u; g = 0.45f + 0.40f * (1.0f - v); b = 0.95f; al = 1.0f; }
            if (t_mid) { r = 0.95f; g = 0.35f + 0.45f * v; b = 0.20f + 0.40f * u; al = 1.0f; }
            if (t_top) { r = 0.45f; g = 0.95f; b = 0.65f; al = 1.0f; }
            size_t idx = ((size_t)y * sz + x) * 4;
            img[idx + 0] = (uint8_t)(r * 255.0f);
            img[idx + 1] = (uint8_t)(g * 255.0f);
            img[idx + 2] = (uint8_t)(b * 255.0f);
            img[idx + 3] = (uint8_t)(al * 255.0f);
        }
    }
    return img;
}

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1280, 720, 48, 1);
    Bt bt = bt_open();

    WGPUShaderModule part_mod = bt_shader_file(&bt, "particles/particle.wgsl");
    WGPUShaderModule prob_mod = bt_shader_file(&bt, "particles/probabilityMap.wgsl");

    const uint64_t particle_stride = 12 * sizeof(float); /* pos3, life1, color4, vel3, pad1 */
    void *zeros = calloc(NUM_PARTICLES, (size_t)particle_stride);
    WGPUBuffer particles_buf = bt_buffer(&bt, "particles", NUM_PARTICLES * particle_stride,
        WGPUBufferUsage_Vertex | WGPUBufferUsage_Storage, zeros);
    free(zeros);

    WGPUVertexAttribute p_attrs[2] = {
        {.format = WGPUVertexFormat_Float32x3, .offset = 0, .shaderLocation = 0},
        {.format = WGPUVertexFormat_Float32x4, .offset = 4 * sizeof(float), .shaderLocation = 1},
    };
    WGPUVertexAttribute q_attr = {.format = WGPUVertexFormat_Float32x2, .offset = 0, .shaderLocation = 2};
    WGPUVertexBufferLayout vbls[2] = {
        {.arrayStride = particle_stride, .stepMode = WGPUVertexStepMode_Instance, .attributeCount = 2, .attributes = p_attrs},
        {.arrayStride = 2 * sizeof(float), .stepMode = WGPUVertexStepMode_Vertex, .attributeCount = 1, .attributes = &q_attr},
    };
    WGPUBlendState blend = {
        .color = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_SrcAlpha, .dstFactor = WGPUBlendFactor_One},
        .alpha = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_Zero, .dstFactor = WGPUBlendFactor_One},
    };
    WGPUColorTargetState ct = {
        .format = WGPUTextureFormat_RGBA16Float, .blend = &blend, .writeMask = WGPUColorWriteMask_All,
    };
    WGPUFragmentState frag = {.module = part_mod, .entryPoint = bt_sv("fs_main"), .targetCount = 1, .targets = &ct};
    WGPUDepthStencilState ds = {
        .format = WGPUTextureFormat_Depth24Plus,
        .depthWriteEnabled = WGPUOptionalBool_False, .depthCompare = WGPUCompareFunction_Less,
        .stencilReadMask = 0xFFFFFFFFu, .stencilWriteMask = 0xFFFFFFFFu,
    };
    WGPURenderPipeline render_pipe = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("particles render"),
        .vertex = {.module = part_mod, .entryPoint = bt_sv("vs_main"), .bufferCount = 2, .buffers = vbls},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
        .depthStencil = &ds, .multisample = {.count = 1, .mask = ~0u}, .fragment = &frag,
    });

    static const float kQuad[12] = {-1, -1, 1, -1, -1, 1,  -1, 1, 1, -1, 1, 1};
    WGPUBuffer quad_vb = bt_buffer(&bt, "quad", sizeof kQuad, WGPUBufferUsage_Vertex, kQuad);
    WGPUBuffer render_ubo = bt_buffer(&bt, "render ubo", 24 * sizeof(float), WGPUBufferUsage_Uniform, NULL);
    WGPUBindGroupLayout render_bgl = wgpuRenderPipelineGetBindGroupLayout(render_pipe, 0);
    WGPUBindGroup render_bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = render_bgl, .entryCount = 1,
        .entries = &(WGPUBindGroupEntry){.binding = 0, .buffer = render_ubo, .size = 24 * sizeof(float)}});

    /* Procedural emblem texture with full mip chain for probability map */
    WGPUTexture emblem_tex = bt_texture(&bt, "emblem", TEX_SIZE, TEX_SIZE, 1, MIP_LEVELS, 1,
        WGPUTextureFormat_RGBA8Unorm,
        WGPUTextureUsage_TextureBinding | WGPUTextureUsage_StorageBinding | WGPUTextureUsage_CopyDst);
    uint8_t *emblem_px = make_emblem_texture(TEX_SIZE);
    WGPUTexelCopyTextureInfo dst_copy = {.texture = emblem_tex, .aspect = WGPUTextureAspect_All};
    WGPUTexelCopyBufferLayout src_layout = {.bytesPerRow = TEX_SIZE * 4, .rowsPerImage = TEX_SIZE};
    wgpuQueueWriteTexture(bt.queue, &dst_copy, emblem_px, (size_t)TEX_SIZE * TEX_SIZE * 4, &src_layout, &(WGPUExtent3D){TEX_SIZE, TEX_SIZE, 1});
    free(emblem_px);

    /* Generate probability map mip levels 1..MIP_LEVELS-1 using original probabilityMap.wgsl */
    {
        WGPUComputePipeline imp_pipe = bt_compute(&bt, "import_level", prob_mod, "import_level", NULL);
        WGPUComputePipeline exp_pipe = bt_compute(&bt, "export_level", prob_mod, "export_level", NULL);
        uint32_t ubo_val[4] = {TEX_SIZE, 0, 0, 0};
        WGPUBuffer prob_ubo = bt_buffer(&bt, "prob ubo", sizeof ubo_val, WGPUBufferUsage_Uniform, ubo_val);
        WGPUBuffer buf_a = bt_buffer(&bt, "prob a", (uint64_t)TEX_SIZE * TEX_SIZE * 4, WGPUBufferUsage_Storage, NULL);
        WGPUBuffer buf_b = bt_buffer(&bt, "prob b", (uint64_t)TEX_SIZE * TEX_SIZE * 4, WGPUBufferUsage_Storage, NULL);
        WGPUBindGroupLayout imp_bgl = wgpuComputePipelineGetBindGroupLayout(imp_pipe, 0);
        WGPUBindGroupLayout exp_bgl = wgpuComputePipelineGetBindGroupLayout(exp_pipe, 0);

        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        for (uint32_t level = 0; level < MIP_LEVELS; level++) {
            uint32_t lw = TEX_SIZE >> level;
            uint32_t lh = TEX_SIZE >> level;
            WGPUTextureView mv = wgpuTextureCreateView(emblem_tex, &(WGPUTextureViewDescriptor){
                .format = WGPUTextureFormat_RGBA8Unorm,
                .dimension = WGPUTextureViewDimension_2D,
                .baseMipLevel = level, .mipLevelCount = 1,
                .baseArrayLayer = 0, .arrayLayerCount = 1,
                .aspect = WGPUTextureAspect_All,
            });
            WGPUBindGroupEntry entries[4] = {
                {.binding = 0, .buffer = prob_ubo, .size = sizeof ubo_val},
                {.binding = 1, .buffer = (level & 1) ? buf_a : buf_b, .size = WGPU_WHOLE_SIZE},
                {.binding = 2, .buffer = (level & 1) ? buf_b : buf_a, .size = WGPU_WHOLE_SIZE},
                {.binding = 3, .textureView = mv},
            };
            WGPUBindGroup bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
                .layout = (level == 0) ? imp_bgl : exp_bgl, .entryCount = 4, .entries = entries});
            WGPUComputePassEncoder cp = wgpuCommandEncoderBeginComputePass(enc, NULL);
            wgpuComputePassEncoderSetPipeline(cp, (level == 0) ? imp_pipe : exp_pipe);
            wgpuComputePassEncoderSetBindGroup(cp, 0, bg, 0, NULL);
            wgpuComputePassEncoderDispatchWorkgroups(cp, (lw + 63) / 64, lh, 1);
            wgpuComputePassEncoderEnd(cp);
            wgpuComputePassEncoderRelease(cp);
            wgpuBindGroupRelease(bg);
            wgpuTextureViewRelease(mv);
        }
        bt_submit(&bt, enc);
        wgpuBindGroupLayoutRelease(exp_bgl); wgpuBindGroupLayoutRelease(imp_bgl);
        wgpuBufferRelease(buf_b); wgpuBufferRelease(buf_a); wgpuBufferRelease(prob_ubo);
        wgpuComputePipelineRelease(exp_pipe); wgpuComputePipelineRelease(imp_pipe);
    }

    WGPUComputePipeline sim_pipe = bt_compute(&bt, "simulate", part_mod, "simulate", NULL);
    WGPUBuffer sim_ubo = bt_buffer(&bt, "sim ubo", 32, WGPUBufferUsage_Uniform, NULL);
    WGPUTextureView emblem_view = wgpuTextureCreateView(emblem_tex, NULL);
    WGPUBindGroupLayout sim_bgl = wgpuComputePipelineGetBindGroupLayout(sim_pipe, 0);
    WGPUBindGroupEntry sim_entries[3] = {
        {.binding = 0, .buffer = sim_ubo, .size = 32},
        {.binding = 1, .buffer = particles_buf, .size = WGPU_WHOLE_SIZE},
        {.binding = 2, .textureView = emblem_view},
    };
    WGPUBindGroup sim_bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = sim_bgl, .entryCount = 3, .entries = sim_entries});

    WGPUTexture hdr_tex = bt_texture(&bt, "hdr", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_RGBA16Float, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView hdr_view = wgpuTextureCreateView(hdr_tex, NULL);
    WGPUTexture depth_tex = bt_texture(&bt, "depth", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_Depth24Plus, WGPUTextureUsage_RenderAttachment);
    WGPUTextureView depth_view = wgpuTextureCreateView(depth_tex, NULL);

    float aspect = (float)a.width / (float)a.height;
    BtMat4 proj = bt_perspective(2.0f * PI / 5.0f, aspect, 1.0f, 100.0f);
    BtMat4 view = bt_mul(mat4_translate(0, 0, -3.0f), mat4_rotate_x(-0.2f * PI));
    BtMat4 mvp = bt_mul(proj, view);
    float render_params[24] = {
        mvp.m[0], mvp.m[1], mvp.m[2], mvp.m[3],
        mvp.m[4], mvp.m[5], mvp.m[6], mvp.m[7],
        mvp.m[8], mvp.m[9], mvp.m[10], mvp.m[11],
        mvp.m[12], mvp.m[13], mvp.m[14], mvp.m[15],
        view.m[0], view.m[4], view.m[8], 0.0f,
        view.m[1], view.m[5], view.m[9], 0.0f,
    };
    wgpuQueueWriteBuffer(bt.queue, render_ubo, 0, render_params, sizeof render_params);

    uint32_t rng = 0x517CC1B7u;
    double cpu_sum = 0.0, t_wall0 = bt_now_ms();
    for (uint32_t f = 0; f < a.frames; f++) {
        double t0 = bt_now_ms();
        struct { float dt, bright; uint32_t pad[2]; uint32_t seed[4]; } su = {
            .dt = 0.04f, .bright = 1.0f, .pad = {0, 0},
            .seed = {bt_rand(&rng), bt_rand(&rng), bt_rand(&rng), bt_rand(&rng)},
        };
        wgpuQueueWriteBuffer(bt.queue, sim_ubo, 0, &su, sizeof su);

        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        {
            WGPUComputePassEncoder cp = wgpuCommandEncoderBeginComputePass(enc, NULL);
            wgpuComputePassEncoderSetPipeline(cp, sim_pipe);
            wgpuComputePassEncoderSetBindGroup(cp, 0, sim_bg, 0, NULL);
            wgpuComputePassEncoderDispatchWorkgroups(cp, NUM_PARTICLES / 64, 1, 1);
            wgpuComputePassEncoderEnd(cp);
            wgpuComputePassEncoderRelease(cp);
        }
        {
            WGPURenderPassColorAttachment ca = {
                .view = hdr_view, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
                .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0, 0, 0, 1},
            };
            WGPURenderPassDepthStencilAttachment da = {
                .view = depth_view, .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Store, .depthClearValue = 1.0f,
            };
            WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
                .colorAttachmentCount = 1, .colorAttachments = &ca, .depthStencilAttachment = &da});
            wgpuRenderPassEncoderSetPipeline(rp, render_pipe);
            wgpuRenderPassEncoderSetBindGroup(rp, 0, render_bg, 0, NULL);
            wgpuRenderPassEncoderSetVertexBuffer(rp, 0, particles_buf, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetVertexBuffer(rp, 1, quad_vb, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderDraw(rp, 6, NUM_PARTICLES, 0, 0);
            wgpuRenderPassEncoderEnd(rp);
            wgpuRenderPassEncoderRelease(rp);
        }
        bt_submit(&bt, enc);
        cpu_sum += bt_now_ms() - t0;
    }
    bt_wait(&bt);
    double wall_total = bt_now_ms() - t_wall0;

    /* Readback RGBA16Float HDR target and clamp to RGBA8 (standard tone-mapping display) */
    uint16_t *f16 = bt_read_texture(&bt, hdr_tex, a.width, a.height, 8);
    size_t npix = (size_t)a.width * a.height;
    uint8_t *rgba = malloc(npix * 4);
    for (size_t i = 0; i < npix * 4; i++) {
        float v = half_to_float(f16[i]);
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        rgba[i] = (uint8_t)(v * 255.0f + 0.5f);
    }
    bt_save_rgba8(&a, rgba, a.width, a.height);
    free(rgba);
    free(f16);

    wgpuTextureViewRelease(depth_view); wgpuTextureRelease(depth_tex);
    wgpuTextureViewRelease(hdr_view); wgpuTextureRelease(hdr_tex);
    wgpuBindGroupRelease(sim_bg); wgpuBindGroupLayoutRelease(sim_bgl);
    wgpuTextureViewRelease(emblem_view); wgpuTextureRelease(emblem_tex);
    wgpuBufferRelease(sim_ubo); wgpuComputePipelineRelease(sim_pipe);
    wgpuBindGroupRelease(render_bg); wgpuBindGroupLayoutRelease(render_bgl);
    wgpuBufferRelease(render_ubo); wgpuBufferRelease(quad_vb);
    wgpuRenderPipelineRelease(render_pipe); wgpuBufferRelease(particles_buf);
    wgpuShaderModuleRelease(prob_mod); wgpuShaderModuleRelease(part_mod);
    return bt_finish(&bt, "particles", &a, cpu_sum / a.frames, wall_total / a.frames, a.frames, a.frames + MIP_LEVELS);
}
