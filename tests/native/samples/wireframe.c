/* Port of webgpu-samples/sample/wireframe (unmodified upstream WGSL).
 * Exercises depthBias/depthBiasSlopeScale, vertex-stage storage-buffer vertex pulling,
 * and barycentric fwidth() antialiased wireframe overlay with alpha blending and discard. */
#include "../common/bt.h"

#define NUM_OBJECTS 100u
#define PI 3.14159265358979323846f

typedef struct {
    WGPUBuffer vb; /* Vertex | Storage (pos3, norm3 = 6 floats per vert) */
    WGPUBuffer ib; /* Index  | Storage (uint32 indices) */
    uint32_t index_count;
} Model;

typedef struct {
    float uni[36]; /* mat4 wvp (16), mat4 world (16), vec4 color (4) */
    WGPUBuffer ubo;
    WGPUBindGroup lit_bg;
    WGPUBindGroup wire_bg;
    Model *model;
} Obj;

static BtMat4 mat4_translate(float x, float y, float z) {
    return (BtMat4){{1,0,0,0, 0,1,0,0, 0,0,1,0, x,y,z,1}};
}
static BtMat4 mat4_rotate_x(float a) {
    float c = cosf(a), s = sinf(a);
    return (BtMat4){{1,0,0,0, 0,c,s,0, 0,-s,c,0, 0,0,0,1}};
}
static BtMat4 mat4_rotate_y(float a) {
    float c = cosf(a), s = sinf(a);
    return (BtMat4){{c,0,-s,0, 0,1,0,0, s,0,c,0, 0,0,0,1}};
}

static Model upload_model(Bt *bt, const char *label, const float *v, uint32_t nv, const uint32_t *idx, uint32_t ni) {
    return (Model){
        .vb = bt_buffer(bt, label, (uint64_t)nv * 6 * sizeof(float),
                        WGPUBufferUsage_Vertex | WGPUBufferUsage_Storage, v),
        .ib = bt_buffer(bt, label, (uint64_t)ni * sizeof(uint32_t),
                        WGPUBufferUsage_Index | WGPUBufferUsage_Storage, idx),
        .index_count = ni,
    };
}

static Model make_box(Bt *bt, float s) {
    static const float dirs[6][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    static const int faces[6][3] = {{5,2,0},{4,2,1},{0,5,2},{0,4,3},{0,2,4},{1,2,5}};
    float v[24 * 6];
    uint32_t idx[36];
    int vo = 0, io = 0;
    for (int f = 0; f < 6; f++) {
        const float *t = dirs[faces[f][0]], *b = dirs[faces[f][1]], *n = dirs[faces[f][2]];
        for (int u = 0; u < 2; u++) for (int w = 0; w < 2; w++) {
            float su = u ? s : -s, sw = w ? s : -s;
            for (int k = 0; k < 3; k++) v[vo++] = s * n[k] + su * t[k] + sw * b[k];
            for (int k = 0; k < 3; k++) v[vo++] = n[k];
        }
        uint32_t base = (uint32_t)(f * 4);
        idx[io++] = base + 0; idx[io++] = base + 2; idx[io++] = base + 1;
        idx[io++] = base + 2; idx[io++] = base + 3; idx[io++] = base + 1;
    }
    return upload_model(bt, "box", v, 24, idx, 36);
}

static Model make_sphere(Bt *bt, int segs, int rings, float radius) {
    int nv = (segs + 1) * (rings + 1);
    float *v = malloc((size_t)nv * 6 * sizeof(float));
    uint32_t *idx = malloc((size_t)segs * (size_t)rings * 6 * sizeof(uint32_t));
    int vo = 0, io = 0;
    for (int iy = 0; iy <= rings; iy++) {
        float t = (float)iy / (float)rings * PI;
        float st = sinf(t), ct = cosf(t);
        for (int ix = 0; ix <= segs; ix++) {
            float p = (float)ix / (float)segs * 2.0f * PI;
            float nx = st * cosf(p), ny = ct, nz = st * sinf(p);
            v[vo++] = radius * nx; v[vo++] = radius * ny; v[vo++] = radius * nz;
            v[vo++] = nx; v[vo++] = ny; v[vo++] = nz;
        }
    }
    int st = segs + 1;
    for (int iy = 0; iy < rings; iy++) for (int ix = 0; ix < segs; ix++) {
        uint32_t a = (uint32_t)(iy * st + ix), b = a + 1, c = a + (uint32_t)st, d = c + 1;
        idx[io++] = a; idx[io++] = b; idx[io++] = c;
        idx[io++] = b; idx[io++] = d; idx[io++] = c;
    }
    Model m = upload_model(bt, "sphere", v, (uint32_t)nv, idx, (uint32_t)io);
    free(v); free(idx);
    return m;
}

static Model make_torus(Bt *bt, int rseg, int bseg, float R, float r) {
    int nv = (rseg + 1) * (bseg + 1);
    float *v = malloc((size_t)nv * 6 * sizeof(float));
    uint32_t *idx = malloc((size_t)rseg * (size_t)bseg * 6 * sizeof(uint32_t));
    int vo = 0, io = 0;
    for (int i = 0; i <= rseg; i++) {
        float u = (float)i / (float)rseg * 2.0f * PI;
        float cu = cosf(u), su = sinf(u);
        for (int j = 0; j <= bseg; j++) {
            float w = (float)j / (float)bseg * 2.0f * PI;
            float cw = cosf(w), sw = sinf(w);
            float rr = R + r * cw;
            v[vo++] = rr * cu; v[vo++] = r * sw; v[vo++] = rr * su;
            v[vo++] = cw * cu; v[vo++] = sw; v[vo++] = cw * su;
        }
    }
    int st = bseg + 1;
    for (int i = 0; i < rseg; i++) for (int j = 0; j < bseg; j++) {
        uint32_t a = (uint32_t)(i * st + j), b = a + 1, c = a + (uint32_t)st, d = c + 1;
        idx[io++] = a; idx[io++] = b; idx[io++] = c;
        idx[io++] = b; idx[io++] = d; idx[io++] = c;
    }
    Model m = upload_model(bt, "torus", v, (uint32_t)nv, idx, (uint32_t)io);
    free(v); free(idx);
    return m;
}

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1280, 720, 36, 1);
    Bt bt = bt_open();

    WGPUShaderModule lit_mod = bt_shader_file(&bt, "wireframe/solidColorLit.wgsl");
    WGPUShaderModule wire_mod = bt_shader_file(&bt, "wireframe/wireframe.wgsl");

    WGPUBindGroupLayoutEntry lit_entry = {
        .binding = 0, .visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment,
        .buffer = {.type = WGPUBufferBindingType_Uniform},
    };
    WGPUBindGroupLayout lit_bgl = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){
        .entryCount = 1, .entries = &lit_entry});
    WGPUPipelineLayout lit_pl = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){
        .bindGroupLayoutCount = 1, .bindGroupLayouts = &lit_bgl});

    WGPUVertexAttribute attrs[2] = {
        {.format = WGPUVertexFormat_Float32x3, .offset = 0, .shaderLocation = 0},
        {.format = WGPUVertexFormat_Float32x3, .offset = 3 * sizeof(float), .shaderLocation = 1},
    };
    WGPUVertexBufferLayout vbl = {
        .arrayStride = 6 * sizeof(float), .stepMode = WGPUVertexStepMode_Vertex,
        .attributeCount = 2, .attributes = attrs,
    };
    WGPUColorTargetState lit_ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState lit_fs = {.module = lit_mod, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &lit_ct};
    WGPUDepthStencilState lit_ds = {
        .format = WGPUTextureFormat_Depth24Plus,
        .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Less,
        .stencilReadMask = 0xFFFFFFFFu, .stencilWriteMask = 0xFFFFFFFFu,
        .depthBias = 1, .depthBiasSlopeScale = 0.5f,
    };
    WGPURenderPipeline lit_pipe = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("lit"), .layout = lit_pl,
        .vertex = {.module = lit_mod, .entryPoint = bt_sv("vs"), .bufferCount = 1, .buffers = &vbl},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList, .cullMode = WGPUCullMode_Back},
        .depthStencil = &lit_ds, .multisample = {.count = 1, .mask = ~0u}, .fragment = &lit_fs,
    });

    WGPUBlendState wire_blend = {
        .color = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_One, .dstFactor = WGPUBlendFactor_OneMinusSrcAlpha},
        .alpha = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_One, .dstFactor = WGPUBlendFactor_OneMinusSrcAlpha},
    };
    WGPUColorTargetState wire_ct = {
        .format = WGPUTextureFormat_RGBA8Unorm, .blend = &wire_blend, .writeMask = WGPUColorWriteMask_All,
    };
    WGPUFragmentState wire_fs = {
        .module = wire_mod, .entryPoint = bt_sv("fsBarycentricCoordinateBasedLines"),
        .targetCount = 1, .targets = &wire_ct,
    };
    WGPUDepthStencilState wire_ds = {
        .format = WGPUTextureFormat_Depth24Plus,
        .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_LessEqual,
        .stencilReadMask = 0xFFFFFFFFu, .stencilWriteMask = 0xFFFFFFFFu,
    };
    WGPURenderPipeline wire_pipe = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("barycentric wireframe"),
        .vertex = {.module = wire_mod, .entryPoint = bt_sv("vsIndexedU32BarycentricCoordinateBasedLines")},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
        .depthStencil = &wire_ds, .multisample = {.count = 1, .mask = ~0u}, .fragment = &wire_fs,
    });
    WGPUBindGroupLayout wire_bgl = wgpuRenderPipelineGetBindGroupLayout(wire_pipe, 0);

    Model models[3] = {
        make_box(&bt, 12.0f),
        make_sphere(&bt, 12, 8, 15.0f),
        make_torus(&bt, 14, 10, 14.0f, 6.0f),
    };

    struct { uint32_t stride; float thickness, alpha_thresh, pad; } line_u = {6u, 2.0f, 0.35f, 0.0f};
    WGPUBuffer line_ubo = bt_buffer(&bt, "line ubo", sizeof line_u, WGPUBufferUsage_Uniform, &line_u);

    Obj *objs = calloc(NUM_OBJECTS, sizeof(Obj));
    uint32_t rng = 0x00F00BAAu;
    for (uint32_t i = 0; i < NUM_OBJECTS; i++) {
        objs[i].model = &models[i % 3];
        objs[i].uni[32] = 0.15f + 0.70f * bt_randf(&rng);
        objs[i].uni[33] = 0.15f + 0.70f * bt_randf(&rng);
        objs[i].uni[34] = 0.15f + 0.70f * bt_randf(&rng);
        objs[i].uni[35] = 1.0f;
        objs[i].ubo = bt_buffer(&bt, "obj ubo", sizeof objs[i].uni, WGPUBufferUsage_Uniform, objs[i].uni);
        objs[i].lit_bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
            .layout = lit_bgl, .entryCount = 1,
            .entries = &(WGPUBindGroupEntry){.binding = 0, .buffer = objs[i].ubo, .size = sizeof objs[i].uni}});
        WGPUBindGroupEntry we[4] = {
            {.binding = 0, .buffer = objs[i].ubo, .size = sizeof objs[i].uni},
            {.binding = 1, .buffer = objs[i].model->vb, .size = WGPU_WHOLE_SIZE},
            {.binding = 2, .buffer = objs[i].model->ib, .size = WGPU_WHOLE_SIZE},
            {.binding = 3, .buffer = line_ubo, .size = sizeof line_u},
        };
        objs[i].wire_bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
            .layout = wire_bgl, .entryCount = 4, .entries = we});
    }

    WGPUTexture color_tex = bt_texture(&bt, "color", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView color_view = wgpuTextureCreateView(color_tex, NULL);
    WGPUTexture depth_tex = bt_texture(&bt, "depth", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_Depth24Plus, WGPUTextureUsage_RenderAttachment);
    WGPUTextureView depth_view = wgpuTextureCreateView(depth_tex, NULL);

    float aspect = (float)a.width / (float)a.height;
    BtMat4 proj = bt_perspective(60.0f * PI / 180.0f, aspect, 0.1f, 1000.0f);
    const float eye[3] = {-220, 0, 220}, at[3] = {0, 0, 0}, up[3] = {0, 1, 0};
    BtMat4 vp = bt_mul(proj, bt_look_at(eye, at, up));

    double cpu_sum = 0.0, t_wall0 = bt_now_ms();
    for (uint32_t f = 0; f < a.frames; f++) {
        double t0 = bt_now_ms();
        float time = (float)(f + 1) * 0.05f;

        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPURenderPassColorAttachment ca = {
            .view = color_view, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
            .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0.3, 0.3, 0.3, 1.0},
        };
        WGPURenderPassDepthStencilAttachment da = {
            .view = depth_view, .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Store, .depthClearValue = 1.0f,
        };
        WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
            .colorAttachmentCount = 1, .colorAttachments = &ca, .depthStencilAttachment = &da});

        wgpuRenderPassEncoderSetPipeline(rp, lit_pipe);
        for (uint32_t i = 0; i < NUM_OBJECTS; i++) {
            float fi = (float)i;
            BtMat4 w = mat4_translate(0, 0, sinf(fi * 3.721f + time * 0.1f) * 160.0f);
            w = bt_mul(w, mat4_rotate_x(fi * 4.567f));
            w = bt_mul(w, mat4_rotate_y(fi * 2.967f));
            w = bt_mul(w, mat4_translate(0, 0, sinf(fi * 9.721f + time * 0.1f) * 160.0f));
            w = bt_mul(w, mat4_rotate_x(time * 0.53f + fi));
            BtMat4 wvp = bt_mul(vp, w);
            memcpy(objs[i].uni, wvp.m, 64);
            memcpy(objs[i].uni + 16, w.m, 64);
            wgpuQueueWriteBuffer(bt.queue, objs[i].ubo, 0, objs[i].uni, sizeof objs[i].uni);

            wgpuRenderPassEncoderSetVertexBuffer(rp, 0, objs[i].model->vb, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetIndexBuffer(rp, objs[i].model->ib, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetBindGroup(rp, 0, objs[i].lit_bg, 0, NULL);
            wgpuRenderPassEncoderDrawIndexed(rp, objs[i].model->index_count, 1, 0, 0, 0);
        }

        wgpuRenderPassEncoderSetPipeline(rp, wire_pipe);
        for (uint32_t i = 0; i < NUM_OBJECTS; i++) {
            wgpuRenderPassEncoderSetBindGroup(rp, 0, objs[i].wire_bg, 0, NULL);
            wgpuRenderPassEncoderDraw(rp, objs[i].model->index_count, 1, 0, 0);
        }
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

    wgpuTextureViewRelease(depth_view); wgpuTextureRelease(depth_tex);
    wgpuTextureViewRelease(color_view); wgpuTextureRelease(color_tex);
    for (uint32_t i = 0; i < NUM_OBJECTS; i++) {
        wgpuBindGroupRelease(objs[i].wire_bg); wgpuBindGroupRelease(objs[i].lit_bg); wgpuBufferRelease(objs[i].ubo);
    }
    free(objs);
    wgpuBufferRelease(line_ubo);
    for (int i = 0; i < 3; i++) { wgpuBufferRelease(models[i].ib); wgpuBufferRelease(models[i].vb); }
    wgpuBindGroupLayoutRelease(wire_bgl); wgpuRenderPipelineRelease(wire_pipe);
    wgpuRenderPipelineRelease(lit_pipe); wgpuPipelineLayoutRelease(lit_pl); wgpuBindGroupLayoutRelease(lit_bgl);
    wgpuShaderModuleRelease(wire_mod); wgpuShaderModuleRelease(lit_mod);
    return bt_finish(&bt, "wireframe", &a, cpu_sum / a.frames, wall_total / a.frames, a.frames * (2ull * NUM_OBJECTS), 0);
}
