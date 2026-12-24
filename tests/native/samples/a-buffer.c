/* Port of webgpu-samples/sample/a-buffer (unmodified upstream WGSL).
 * Order-independent transparency using fragment atomics, read-write storage buffers,
 * dynamic uniform offsets, and multipass scissor slicing on a procedural teapot mesh. */
#include "../common/bt.h"

#define NUM_SLICES 2u
#define AVG_LAYERS 4u
#define PI 3.14159265358979323846f

typedef struct {
    float *pos; /* pos3 (3 floats per vertex) */
    uint16_t *indices;
    uint32_t vcount, vcap;
    uint32_t icount, icap;
} Mesh;

static void mesh_reserve(Mesh *m, uint32_t dv, uint32_t di) {
    if (m->vcount + dv > m->vcap) {
        m->vcap = (m->vcap ? m->vcap * 2 : 1024) + dv;
        m->pos = realloc(m->pos, (size_t)m->vcap * 3 * sizeof(float));
    }
    if (m->icount + di > m->icap) {
        m->icap = (m->icap ? m->icap * 2 : 2048) + di;
        m->indices = realloc(m->indices, (size_t)m->icap * sizeof(uint16_t));
    }
}

static uint16_t mesh_add_v(Mesh *m, float x, float y, float z) {
    mesh_reserve(m, 1, 0);
    float *p = m->pos + (size_t)m->vcount * 3;
    p[0] = x; p[1] = y; p[2] = z;
    return (uint16_t)(m->vcount++);
}

static void mesh_add_tri(Mesh *m, uint16_t a, uint16_t b, uint16_t c) {
    mesh_reserve(m, 0, 3);
    m->indices[m->icount++] = a;
    m->indices[m->icount++] = b;
    m->indices[m->icount++] = c;
}

static void add_lathe(Mesh *m, const float (*prof)[2], int nprof, int segs, float scale) {
    uint16_t base = (uint16_t)m->vcount;
    for (int i = 0; i < nprof; i++) {
        float r = prof[i][0] * scale;
        float y = (prof[i][1] - 1.0f) * scale;
        for (int s = 0; s <= segs; s++) {
            float a = (float)s / (float)segs * 2.0f * PI;
            mesh_add_v(m, r * cosf(a), y, r * sinf(a));
        }
    }
    int stride = segs + 1;
    for (int i = 0; i < nprof - 1; i++) {
        for (int s = 0; s < segs; s++) {
            uint16_t a = (uint16_t)(base + i * stride + s);
            uint16_t b = (uint16_t)(base + i * stride + s + 1);
            uint16_t c = (uint16_t)(base + (i + 1) * stride + s);
            uint16_t d = (uint16_t)(base + (i + 1) * stride + s + 1);
            mesh_add_tri(m, a, c, b);
            mesh_add_tri(m, b, c, d);
        }
    }
}

static void add_tube(Mesh *m, int steps, int sides, void (*path)(float t, float p[3], float *r)) {
    uint16_t base = (uint16_t)m->vcount;
    for (int i = 0; i <= steps; i++) {
        float t = (float)i / (float)steps;
        float p[3], p0[3], p1[3], rad = 1.0f;
        float t0 = t > 0.005f ? t - 0.005f : 0.0f;
        float t1 = t < 0.995f ? t + 0.005f : 1.0f;
        path(t0, p0, &rad); path(t1, p1, &rad); path(t, p, &rad);
        float tan[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
        float tl = sqrtf(tan[0]*tan[0] + tan[1]*tan[1] + tan[2]*tan[2]);
        tan[0] /= tl; tan[1] /= tl; tan[2] /= tl;
        float b[3] = {0, 0, 1};
        float n[3] = {tan[1]*b[2] - tan[2]*b[1], tan[2]*b[0] - tan[0]*b[2], tan[0]*b[1] - tan[1]*b[0]};
        for (int s = 0; s <= sides; s++) {
            float a = (float)s / (float)sides * 2.0f * PI;
            float ca = cosf(a), sa = sinf(a);
            float nx = n[0]*ca + b[0]*sa, ny = n[1]*ca + b[1]*sa, nz = n[2]*ca + b[2]*sa;
            mesh_add_v(m, p[0] + nx * rad, p[1] + ny * rad, p[2] + nz * rad);
        }
    }
    int stride = sides + 1;
    for (int i = 0; i < steps; i++) {
        for (int s = 0; s < sides; s++) {
            uint16_t a = (uint16_t)(base + i * stride + s);
            uint16_t b = (uint16_t)(base + i * stride + s + 1);
            uint16_t c = (uint16_t)(base + (i + 1) * stride + s);
            uint16_t d = (uint16_t)(base + (i + 1) * stride + s + 1);
            mesh_add_tri(m, a, c, b);
            mesh_add_tri(m, b, c, d);
        }
    }
}

static void spout_path(float t, float p[3], float *r) {
    float s = 9.5f;
    p[0] = (0.72f + 0.85f * t + 0.15f * sinf(t * PI)) * s;
    p[1] = (-0.35f + 0.85f * t * t + 0.25f * sinf(t * PI)) * s;
    p[2] = 0.0f;
    *r = (0.24f - 0.12f * t) * s;
}

static void handle_path(float t, float p[3], float *r) {
    float s = 9.5f;
    float a = -0.35f * PI + t * 1.45f * PI;
    p[0] = (-0.82f - 0.58f * cosf(a)) * s;
    p[1] = (0.05f + 0.52f * sinf(a)) * s;
    p[2] = 0.0f;
    *r = 0.13f * s;
}

static Mesh build_teapot(void) {
    Mesh m = {0};
    static const float prof[][2] = {
        {0.00f, 0.00f}, {0.62f, 0.00f}, {0.68f, 0.08f}, {0.88f, 0.30f},
        {1.02f, 0.65f}, {1.05f, 1.00f}, {0.95f, 1.32f}, {0.75f, 1.56f},
        {0.62f, 1.68f}, {0.68f, 1.75f}, {0.58f, 1.80f}, {0.42f, 1.94f},
        {0.18f, 2.02f}, {0.08f, 2.08f}, {0.17f, 2.18f}, {0.14f, 2.28f},
        {0.00f, 2.32f},
    };
    add_lathe(&m, prof, (int)(sizeof prof / sizeof prof[0]), 28, 9.5f);
    add_tube(&m, 14, 12, spout_path);
    add_tube(&m, 16, 12, handle_path);
    return m;
}

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1280, 720, 36, 1);
    Bt bt = bt_open();

    WGPULimits limits = {0};
    wgpuDeviceGetLimits(bt.device, &limits);
    uint32_t ubo_align = limits.minUniformBufferOffsetAlignment ? limits.minUniformBufferOffsetAlignment : 256u;

    Mesh mesh = build_teapot();
    WGPUBuffer vbuf = bt_buffer(&bt, "teapot vb", (uint64_t)mesh.vcount * 3 * sizeof(float), WGPUBufferUsage_Vertex, mesh.pos);
    WGPUBuffer ibuf = bt_buffer(&bt, "teapot ib", (uint64_t)mesh.icount * sizeof(uint16_t), WGPUBufferUsage_Index, mesh.indices);

    WGPUShaderModule op_mod = bt_shader_file(&bt, "a-buffer/opaque.wgsl");
    WGPUShaderModule tr_mod = bt_shader_file(&bt, "a-buffer/translucent.wgsl");
    WGPUShaderModule co_mod = bt_shader_file(&bt, "a-buffer/composite.wgsl");

    const uint64_t ubo_size = 80; /* mat4x4f (64) + maxStorableFragments (4) + targetWidth (4) + pad (8) */
    WGPUBuffer uniform_buf = bt_buffer(&bt, "uniforms", ubo_size, WGPUBufferUsage_Uniform, NULL);

    WGPUVertexAttribute pos_attr = {.format = WGPUVertexFormat_Float32x3, .offset = 0, .shaderLocation = 0};
    WGPUVertexBufferLayout vbl = {
        .arrayStride = 3 * sizeof(float), .stepMode = WGPUVertexStepMode_Vertex,
        .attributeCount = 1, .attributes = &pos_attr,
    };

    /* 1. Opaque pipeline */
    WGPUColorTargetState op_ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState op_fs = {.module = op_mod, .entryPoint = bt_sv("main_fs"), .targetCount = 1, .targets = &op_ct};
    WGPUDepthStencilState op_ds = {
        .format = WGPUTextureFormat_Depth24Plus,
        .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Less,
        .stencilReadMask = 0xFFFFFFFFu, .stencilWriteMask = 0xFFFFFFFFu,
    };
    WGPURenderPipeline op_pipe = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("opaque"),
        .vertex = {.module = op_mod, .entryPoint = bt_sv("main_vs"), .bufferCount = 1, .buffers = &vbl},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
        .depthStencil = &op_ds, .multisample = {.count = 1, .mask = ~0u}, .fragment = &op_fs,
    });
    WGPUBindGroupLayout op_bgl = wgpuRenderPipelineGetBindGroupLayout(op_pipe, 0);
    WGPUBindGroup op_bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = op_bgl, .entryCount = 1,
        .entries = &(WGPUBindGroupEntry){.binding = 0, .buffer = uniform_buf, .size = 64}});

    /* 2. Translucent pipeline (writeMask = None, writes into fragment storage linked list) */
    WGPUBindGroupLayoutEntry tr_entries[5] = {
        {.binding = 0, .visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment,
         .buffer = {.type = WGPUBufferBindingType_Uniform}},
        {.binding = 1, .visibility = WGPUShaderStage_Fragment, .buffer = {.type = WGPUBufferBindingType_Storage}},
        {.binding = 2, .visibility = WGPUShaderStage_Fragment, .buffer = {.type = WGPUBufferBindingType_Storage}},
        {.binding = 3, .visibility = WGPUShaderStage_Fragment,
         .texture = {.sampleType = WGPUTextureSampleType_UnfilterableFloat, .viewDimension = WGPUTextureViewDimension_2D}},
        {.binding = 4, .visibility = WGPUShaderStage_Fragment,
         .buffer = {.type = WGPUBufferBindingType_Uniform, .hasDynamicOffset = WGPU_TRUE}},
    };
    WGPUBindGroupLayout tr_bgl = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){
        .entryCount = 5, .entries = tr_entries});
    WGPUPipelineLayout tr_pl = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){
        .bindGroupLayoutCount = 1, .bindGroupLayouts = &tr_bgl});
    WGPUColorTargetState tr_ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_None};
    WGPUFragmentState tr_fs = {.module = tr_mod, .entryPoint = bt_sv("main_fs"), .targetCount = 1, .targets = &tr_ct};
    WGPURenderPipeline tr_pipe = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("translucent"), .layout = tr_pl,
        .vertex = {.module = tr_mod, .entryPoint = bt_sv("main_vs"), .bufferCount = 1, .buffers = &vbl},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
        .multisample = {.count = 1, .mask = ~0u}, .fragment = &tr_fs,
    });

    /* 3. Composite pipeline */
    WGPUBindGroupLayoutEntry co_entries[4] = {
        {.binding = 0, .visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment,
         .buffer = {.type = WGPUBufferBindingType_Uniform}},
        {.binding = 1, .visibility = WGPUShaderStage_Fragment, .buffer = {.type = WGPUBufferBindingType_Storage}},
        {.binding = 2, .visibility = WGPUShaderStage_Fragment, .buffer = {.type = WGPUBufferBindingType_Storage}},
        {.binding = 3, .visibility = WGPUShaderStage_Fragment,
         .buffer = {.type = WGPUBufferBindingType_Uniform, .hasDynamicOffset = WGPU_TRUE}},
    };
    WGPUBindGroupLayout co_bgl = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){
        .entryCount = 4, .entries = co_entries});
    WGPUPipelineLayout co_pl = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){
        .bindGroupLayoutCount = 1, .bindGroupLayouts = &co_bgl});
    WGPUBlendState co_blend = {
        .color = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_One, .dstFactor = WGPUBlendFactor_OneMinusSrcAlpha},
        .alpha = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_One, .dstFactor = WGPUBlendFactor_Zero},
    };
    WGPUColorTargetState co_ct = {.format = WGPUTextureFormat_RGBA8Unorm, .blend = &co_blend, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState co_fs = {.module = co_mod, .entryPoint = bt_sv("main_fs"), .targetCount = 1, .targets = &co_ct};
    WGPURenderPipeline co_pipe = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("composite"), .layout = co_pl,
        .vertex = {.module = co_mod, .entryPoint = bt_sv("main_vs")},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
        .multisample = {.count = 1, .mask = ~0u}, .fragment = &co_fs,
    });

    WGPUTexture color_tex = bt_texture(&bt, "color", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView color_view = wgpuTextureCreateView(color_tex, NULL);
    WGPUTexture depth_tex = bt_texture(&bt, "depth", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_Depth24Plus, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding);
    WGPUTextureView depth_view = wgpuTextureCreateView(depth_tex, NULL);

    uint32_t slice_h = (a.height + NUM_SLICES - 1) / NUM_SLICES;
    uint32_t max_frags = AVG_LAYERS * a.width * slice_h;
    /* WGSL LinkedListElement has align 16 (due to vec4f), stride = 32 bytes. */
    uint64_t ll_size = (uint64_t)max_frags * 32ull;
    WGPUBuffer ll_buf = bt_buffer(&bt, "linkedList", ll_size, WGPUBufferUsage_Storage, NULL);

    uint64_t heads_count = 1ull + (uint64_t)a.width * slice_h;
    uint64_t heads_bytes = heads_count * sizeof(uint32_t);
    WGPUBuffer heads_buf = bt_buffer(&bt, "heads", heads_bytes, WGPUBufferUsage_Storage, NULL);
    uint32_t *heads_init_data = malloc((size_t)heads_bytes);
    heads_init_data[0] = 0u; /* numFragments starts at 0 */
    for (uint64_t i = 1; i < heads_count; i++) heads_init_data[i] = 0xFFFFFFFFu;
    WGPUBuffer heads_init = bt_buffer(&bt, "headsInit", heads_bytes, WGPUBufferUsage_CopySrc, heads_init_data);
    free(heads_init_data);

    uint8_t *slice_info_data = calloc(NUM_SLICES, ubo_align);
    for (uint32_t s = 0; s < NUM_SLICES; s++) {
        int32_t sy = (int32_t)(s * slice_h);
        memcpy(slice_info_data + (size_t)s * ubo_align, &sy, sizeof sy);
    }
    WGPUBuffer slice_ubo = bt_buffer(&bt, "sliceInfo", (uint64_t)NUM_SLICES * ubo_align, WGPUBufferUsage_Uniform, slice_info_data);
    free(slice_info_data);

    WGPUBindGroupEntry tr_bg_entries[5] = {
        {.binding = 0, .buffer = uniform_buf, .size = ubo_size},
        {.binding = 1, .buffer = heads_buf, .size = WGPU_WHOLE_SIZE},
        {.binding = 2, .buffer = ll_buf, .size = WGPU_WHOLE_SIZE},
        {.binding = 3, .textureView = depth_view},
        {.binding = 4, .buffer = slice_ubo, .size = ubo_align},
    };
    WGPUBindGroup tr_bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = tr_bgl, .entryCount = 5, .entries = tr_bg_entries});

    WGPUBindGroupEntry co_bg_entries[4] = {
        {.binding = 0, .buffer = uniform_buf, .size = ubo_size},
        {.binding = 1, .buffer = heads_buf, .size = WGPU_WHOLE_SIZE},
        {.binding = 2, .buffer = ll_buf, .size = WGPU_WHOLE_SIZE},
        {.binding = 3, .buffer = slice_ubo, .size = ubo_align},
    };
    WGPUBindGroup co_bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = co_bgl, .entryCount = 4, .entries = co_bg_entries});

    float aspect = (float)a.width / (float)a.height;
    BtMat4 proj = bt_perspective(2.0f * PI / 5.0f, aspect, 1.0f, 2000.0f);
    const float origin[3] = {0, 0, 0}, up[3] = {0, 1, 0};

    double cpu_sum = 0.0, t_wall0 = bt_now_ms();
    for (uint32_t f = 0; f < a.frames; f++) {
        double t0 = bt_now_ms();
        float rad = PI * ((float)(f + 1) * 0.007f);
        float c = cosf(rad), s = sinf(rad);
        float eye[3] = {-100.0f * s, 12.0f, -100.0f * c};
        BtMat4 vp = bt_mul(proj, bt_look_at(eye, origin, up));
        struct { BtMat4 vp; uint32_t max_frags, width, pad[2]; } u = {vp, max_frags, a.width, {0, 0}};
        wgpuQueueWriteBuffer(bt.queue, uniform_buf, 0, &u, sizeof u);

        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        {
            WGPURenderPassColorAttachment ca = {
                .view = color_view, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
                .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0, 0, 0, 1},
            };
            WGPURenderPassDepthStencilAttachment da = {
                .view = depth_view, .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Store, .depthClearValue = 1.0f,
            };
            WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
                .colorAttachmentCount = 1, .colorAttachments = &ca, .depthStencilAttachment = &da});
            wgpuRenderPassEncoderSetPipeline(rp, op_pipe);
            wgpuRenderPassEncoderSetBindGroup(rp, 0, op_bg, 0, NULL);
            wgpuRenderPassEncoderSetVertexBuffer(rp, 0, vbuf, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetIndexBuffer(rp, ibuf, WGPUIndexFormat_Uint16, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderDrawIndexed(rp, mesh.icount, 8, 0, 0, 0);
            wgpuRenderPassEncoderEnd(rp);
            wgpuRenderPassEncoderRelease(rp);
        }
        for (uint32_t sl = 0; sl < NUM_SLICES; sl++) {
            wgpuCommandEncoderCopyBufferToBuffer(enc, heads_init, 0, heads_buf, 0, heads_bytes);
            uint32_t sy = sl * slice_h;
            uint32_t sh = (sy + slice_h <= a.height) ? slice_h : (a.height - sy);
            uint32_t dyn_off = sl * ubo_align;
            {
                WGPURenderPassColorAttachment ca = {
                    .view = color_view, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
                    .loadOp = WGPULoadOp_Load, .storeOp = WGPUStoreOp_Store,
                };
                WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
                    .colorAttachmentCount = 1, .colorAttachments = &ca});
                wgpuRenderPassEncoderSetScissorRect(rp, 0, sy, a.width, sh);
                wgpuRenderPassEncoderSetPipeline(rp, tr_pipe);
                wgpuRenderPassEncoderSetBindGroup(rp, 0, tr_bg, 1, &dyn_off);
                wgpuRenderPassEncoderSetVertexBuffer(rp, 0, vbuf, 0, WGPU_WHOLE_SIZE);
                wgpuRenderPassEncoderSetIndexBuffer(rp, ibuf, WGPUIndexFormat_Uint16, 0, WGPU_WHOLE_SIZE);
                wgpuRenderPassEncoderDrawIndexed(rp, mesh.icount, 8, 0, 0, 0);
                wgpuRenderPassEncoderEnd(rp);
                wgpuRenderPassEncoderRelease(rp);
            }
            {
                WGPURenderPassColorAttachment ca = {
                    .view = color_view, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
                    .loadOp = WGPULoadOp_Load, .storeOp = WGPUStoreOp_Store,
                };
                WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
                    .colorAttachmentCount = 1, .colorAttachments = &ca});
                wgpuRenderPassEncoderSetScissorRect(rp, 0, sy, a.width, sh);
                wgpuRenderPassEncoderSetPipeline(rp, co_pipe);
                wgpuRenderPassEncoderSetBindGroup(rp, 0, co_bg, 1, &dyn_off);
                wgpuRenderPassEncoderDraw(rp, 6, 1, 0, 0);
                wgpuRenderPassEncoderEnd(rp);
                wgpuRenderPassEncoderRelease(rp);
            }
        }
        bt_submit(&bt, enc);
        cpu_sum += bt_now_ms() - t0;
    }
    bt_wait(&bt);
    double wall_total = bt_now_ms() - t_wall0;

    void *px = bt_read_texture(&bt, color_tex, a.width, a.height, 4);
    bt_save_rgba8(&a, px, a.width, a.height);
    free(px);

    free(mesh.pos); free(mesh.indices);
    wgpuBindGroupRelease(co_bg); wgpuBindGroupRelease(tr_bg); wgpuBindGroupRelease(op_bg);
    wgpuBufferRelease(slice_ubo); wgpuBufferRelease(heads_init); wgpuBufferRelease(heads_buf); wgpuBufferRelease(ll_buf);
    wgpuTextureViewRelease(depth_view); wgpuTextureRelease(depth_tex);
    wgpuTextureViewRelease(color_view); wgpuTextureRelease(color_tex);
    wgpuRenderPipelineRelease(co_pipe); wgpuRenderPipelineRelease(tr_pipe); wgpuRenderPipelineRelease(op_pipe);
    wgpuPipelineLayoutRelease(co_pl); wgpuPipelineLayoutRelease(tr_pl);
    wgpuBindGroupLayoutRelease(co_bgl); wgpuBindGroupLayoutRelease(tr_bgl); wgpuBindGroupLayoutRelease(op_bgl);
    wgpuBufferRelease(uniform_buf);
    wgpuShaderModuleRelease(co_mod); wgpuShaderModuleRelease(tr_mod); wgpuShaderModuleRelease(op_mod);
    wgpuBufferRelease(ibuf); wgpuBufferRelease(vbuf);
    return bt_finish(&bt, "a-buffer", &a, cpu_sum / a.frames, wall_total / a.frames, a.frames * (1ull + 2ull * NUM_SLICES), 0);
}
