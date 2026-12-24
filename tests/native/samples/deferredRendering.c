/* Port of webgpu-samples/sample/deferredRendering (unmodified upstream WGSL).
 * Generates a deterministic procedural teapot-like sculptural mesh + ground plane stand-in. */
#include "../common/bt.h"

#define MAX_LIGHTS 1024u
#define NUM_LIGHTS 128u
#define PI 3.14159265358979323846f

typedef struct {
    float *verts; /* pos3, norm3, uv2 (8 floats per vertex) */
    uint16_t *indices;
    uint32_t vcount, vcap;
    uint32_t icount, icap;
} Mesh;

static void mesh_reserve(Mesh *m, uint32_t dv, uint32_t di) {
    if (m->vcount + dv > m->vcap) {
        m->vcap = (m->vcap ? m->vcap * 2 : 1024) + dv;
        m->verts = realloc(m->verts, (size_t)m->vcap * 8 * sizeof(float));
    }
    if (m->icount + di > m->icap) {
        m->icap = (m->icap ? m->icap * 2 : 2048) + di;
        m->indices = realloc(m->indices, (size_t)m->icap * sizeof(uint16_t));
    }
}

static uint16_t mesh_add_v(Mesh *m, float px, float py, float pz, float nx, float ny, float nz, float u, float v) {
    mesh_reserve(m, 1, 0);
    float len = sqrtf(nx * nx + ny * ny + nz * nz);
    if (len > 1e-6f) { nx /= len; ny /= len; nz /= len; }
    float *p = m->verts + (size_t)m->vcount * 8;
    p[0] = px; p[1] = py; p[2] = pz; p[3] = nx; p[4] = ny; p[5] = nz; p[6] = u; p[7] = v;
    return (uint16_t)(m->vcount++);
}

static void mesh_add_tri(Mesh *m, uint16_t a, uint16_t b, uint16_t c) {
    mesh_reserve(m, 0, 3);
    m->indices[m->icount++] = a;
    m->indices[m->icount++] = b;
    m->indices[m->icount++] = c;
}

static void add_lathe(Mesh *m, const float (*prof)[2], int nprof, int segs, float y_off, float scale) {
    uint16_t base = (uint16_t)m->vcount;
    for (int i = 0; i < nprof; i++) {
        float r = prof[i][0] * scale;
        float y = prof[i][1] * scale + y_off;
        int ip = i > 0 ? i - 1 : i;
        int in = i + 1 < nprof ? i + 1 : i;
        float dr = prof[in][0] - prof[ip][0];
        float dy = prof[in][1] - prof[ip][1];
        float nr = dy, ny = -dr;
        if (nr == 0 && ny == 0) { nr = 0; ny = (i == 0) ? -1.0f : 1.0f; }
        for (int s = 0; s <= segs; s++) {
            float a = (float)s / (float)segs * 2.0f * PI;
            float ca = cosf(a), sa = sinf(a);
            float px = r * ca, pz = r * sa;
            mesh_add_v(m, px, y, pz, nr * ca, ny, nr * sa, (float)s / (float)segs, (float)i / (float)(nprof - 1));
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
        path(t0, p0, &rad);
        path(t1, p1, &rad);
        path(t, p, &rad);
        float tan[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
        float tl = sqrtf(tan[0]*tan[0] + tan[1]*tan[1] + tan[2]*tan[2]);
        tan[0] /= tl; tan[1] /= tl; tan[2] /= tl;
        float b[3] = {0, 0, 1};
        float n[3] = {tan[1]*b[2] - tan[2]*b[1], tan[2]*b[0] - tan[0]*b[2], tan[0]*b[1] - tan[1]*b[0]};
        for (int s = 0; s <= sides; s++) {
            float a = (float)s / (float)sides * 2.0f * PI;
            float ca = cosf(a), sa = sinf(a);
            float nx = n[0] * ca + b[0] * sa, ny = n[1] * ca + b[1] * sa, nz = n[2] * ca + b[2] * sa;
            mesh_add_v(m, p[0] + nx * rad, p[1] + ny * rad, p[2] + nz * rad, nx, ny, nz, t, (float)s / (float)sides);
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
    float s = 26.0f;
    p[0] = (0.72f + 0.85f * t + 0.15f * sinf(t * PI)) * s;
    p[1] = 20.0f + (0.65f + 0.85f * t * t + 0.25f * sinf(t * PI)) * s;
    p[2] = 0.0f;
    *r = (0.24f - 0.12f * t) * s;
}

static void handle_path(float t, float p[3], float *r) {
    float s = 26.0f;
    float a = -0.35f * PI + t * 1.45f * PI;
    p[0] = (-0.82f - 0.58f * cosf(a)) * s;
    p[1] = 20.0f + (1.05f + 0.52f * sinf(a)) * s;
    p[2] = 0.0f;
    *r = 0.13f * s;
}

static Mesh build_scene_mesh(void) {
    Mesh m = {0};
    static const float prof[][2] = {
        {0.00f, 0.00f}, {0.62f, 0.00f}, {0.68f, 0.08f}, {0.88f, 0.30f},
        {1.02f, 0.65f}, {1.05f, 1.00f}, {0.95f, 1.32f}, {0.75f, 1.56f},
        {0.62f, 1.68f}, {0.68f, 1.75f}, {0.58f, 1.80f}, {0.42f, 1.94f},
        {0.18f, 2.02f}, {0.08f, 2.08f}, {0.17f, 2.18f}, {0.14f, 2.28f},
        {0.00f, 2.32f},
    };
    add_lathe(&m, prof, (int)(sizeof prof / sizeof prof[0]), 40, 20.0f, 26.0f);
    add_tube(&m, 20, 16, spout_path);
    add_tube(&m, 24, 16, handle_path);

    uint16_t g0 = mesh_add_v(&m, -100, 20, -100, 0, 1, 0, 0, 0);
    uint16_t g1 = mesh_add_v(&m,  100, 20,  100, 0, 1, 0, 1, 1);
    uint16_t g2 = mesh_add_v(&m, -100, 20,  100, 0, 1, 0, 0, 1);
    uint16_t g3 = mesh_add_v(&m,  100, 20, -100, 0, 1, 0, 1, 0);
    mesh_add_tri(&m, g0, g2, g1);
    mesh_add_tri(&m, g0, g1, g3);
    return m;
}

static BtMat4 mat4_translate(float x, float y, float z) {
    return (BtMat4){{1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  x, y, z, 1}};
}
static BtMat4 mat4_transpose(BtMat4 m) {
    BtMat4 r;
    for (int c = 0; c < 4; c++) for (int i = 0; i < 4; i++) r.m[c * 4 + i] = m.m[i * 4 + c];
    return r;
}

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1280, 720, 36, 1);
    Bt bt = bt_open();

    Mesh mesh = build_scene_mesh();
    WGPUBuffer vbuf = bt_buffer(&bt, "model vb", (uint64_t)mesh.vcount * 8 * sizeof(float), WGPUBufferUsage_Vertex, mesh.verts);
    WGPUBuffer ibuf = bt_buffer(&bt, "model ib", (uint64_t)mesh.icount * sizeof(uint16_t), WGPUBufferUsage_Index, mesh.indices);

    WGPUShaderModule vs_gb = bt_shader_file(&bt, "deferredRendering/vertexWriteGBuffers.wgsl");
    WGPUShaderModule fs_gb = bt_shader_file(&bt, "deferredRendering/fragmentWriteGBuffers.wgsl");
    WGPUShaderModule cs_light = bt_shader_file(&bt, "deferredRendering/lightUpdate.wgsl");
    WGPUShaderModule vs_quad = bt_shader_file(&bt, "deferredRendering/vertexTextureQuad.wgsl");
    WGPUShaderModule fs_def = bt_shader_file(&bt, "deferredRendering/fragmentDeferredRendering.wgsl");

    WGPUTexture gb_normal = bt_texture(&bt, "gb normal", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_RGBA16Float, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding);
    WGPUTexture gb_albedo = bt_texture(&bt, "gb albedo", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_BGRA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding);
    WGPUTexture gb_depth = bt_texture(&bt, "gb depth", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_Depth24Plus, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding);
    WGPUTextureView gb_views[3] = {
        wgpuTextureCreateView(gb_normal, NULL),
        wgpuTextureCreateView(gb_albedo, NULL),
        wgpuTextureCreateView(gb_depth, NULL),
    };

    WGPUTexture color_tex = bt_texture(&bt, "color", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView color_view = wgpuTextureCreateView(color_tex, NULL);

    WGPUVertexAttribute attrs[3] = {
        {.format = WGPUVertexFormat_Float32x3, .offset = 0, .shaderLocation = 0},
        {.format = WGPUVertexFormat_Float32x3, .offset = 3 * sizeof(float), .shaderLocation = 1},
        {.format = WGPUVertexFormat_Float32x2, .offset = 6 * sizeof(float), .shaderLocation = 2},
    };
    WGPUVertexBufferLayout vbl = {
        .arrayStride = 8 * sizeof(float), .stepMode = WGPUVertexStepMode_Vertex,
        .attributeCount = 3, .attributes = attrs,
    };
    WGPUColorTargetState gb_cts[2] = {
        {.format = WGPUTextureFormat_RGBA16Float, .writeMask = WGPUColorWriteMask_All},
        {.format = WGPUTextureFormat_BGRA8Unorm, .writeMask = WGPUColorWriteMask_All},
    };
    WGPUFragmentState gb_frag = {.module = fs_gb, .entryPoint = bt_sv("main"), .targetCount = 2, .targets = gb_cts};
    WGPUDepthStencilState gb_ds = {
        .format = WGPUTextureFormat_Depth24Plus,
        .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Less,
        .stencilReadMask = 0xFFFFFFFFu, .stencilWriteMask = 0xFFFFFFFFu,
    };
    WGPURenderPipeline gb_pipe = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("write gbuffers"),
        .vertex = {.module = vs_gb, .entryPoint = bt_sv("main"), .bufferCount = 1, .buffers = &vbl},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList, .cullMode = WGPUCullMode_Back},
        .depthStencil = &gb_ds, .multisample = {.count = 1, .mask = ~0u}, .fragment = &gb_frag,
    });

    WGPUBindGroupLayoutEntry gb_tex_entries[3] = {
        {.binding = 0, .visibility = WGPUShaderStage_Fragment,
         .texture = {.sampleType = WGPUTextureSampleType_UnfilterableFloat, .viewDimension = WGPUTextureViewDimension_2D}},
        {.binding = 1, .visibility = WGPUShaderStage_Fragment,
         .texture = {.sampleType = WGPUTextureSampleType_UnfilterableFloat, .viewDimension = WGPUTextureViewDimension_2D}},
        {.binding = 2, .visibility = WGPUShaderStage_Fragment,
         .texture = {.sampleType = WGPUTextureSampleType_UnfilterableFloat, .viewDimension = WGPUTextureViewDimension_2D}},
    };
    WGPUBindGroupLayout gb_tex_bgl = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){
        .entryCount = 3, .entries = gb_tex_entries});

    WGPUBindGroupLayoutEntry lights_entries[3] = {
        {.binding = 0, .visibility = WGPUShaderStage_Fragment | WGPUShaderStage_Compute,
         .buffer = {.type = WGPUBufferBindingType_ReadOnlyStorage}},
        {.binding = 1, .visibility = WGPUShaderStage_Fragment | WGPUShaderStage_Compute,
         .buffer = {.type = WGPUBufferBindingType_Uniform}},
        {.binding = 2, .visibility = WGPUShaderStage_Fragment,
         .buffer = {.type = WGPUBufferBindingType_Uniform}},
    };
    WGPUBindGroupLayout lights_bgl = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){
        .entryCount = 3, .entries = lights_entries});

    WGPUBindGroupLayout def_bgls[2] = {gb_tex_bgl, lights_bgl};
    WGPUPipelineLayout def_pl = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){
        .bindGroupLayoutCount = 2, .bindGroupLayouts = def_bgls});

    WGPUColorTargetState def_ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState def_frag = {.module = fs_def, .entryPoint = bt_sv("main"), .targetCount = 1, .targets = &def_ct};
    WGPURenderPipeline def_pipe = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("deferred final"), .layout = def_pl,
        .vertex = {.module = vs_quad, .entryPoint = bt_sv("main")},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList, .cullMode = WGPUCullMode_Back},
        .multisample = {.count = 1, .mask = ~0u}, .fragment = &def_frag,
    });

    WGPUComputePipeline light_pipe = bt_compute(&bt, "light update", cs_light, "main", NULL);

    uint32_t cfg_val = NUM_LIGHTS;
    WGPUBuffer config_ubo = bt_buffer(&bt, "config", 4, WGPUBufferUsage_Uniform, &cfg_val);
    WGPUBuffer model_ubo = bt_buffer(&bt, "model", 128, WGPUBufferUsage_Uniform, NULL);
    WGPUBuffer camera_ubo = bt_buffer(&bt, "camera", 128, WGPUBufferUsage_Uniform, NULL);

    const float ext_min[4] = {-50, -30, -50, 0};
    const float ext_max[4] = { 50,  50,  50, 0};
    float ext_data[8] = {ext_min[0], ext_min[1], ext_min[2], 0, ext_max[0], ext_max[1], ext_max[2], 0};
    WGPUBuffer extent_ubo = bt_buffer(&bt, "light extent", sizeof ext_data, WGPUBufferUsage_Uniform, ext_data);

    float *lights_init = malloc(MAX_LIGHTS * 8 * sizeof(float));
    uint32_t rng = 0x13579BDFu;
    for (uint32_t i = 0; i < MAX_LIGHTS; i++) {
        float *l = lights_init + i * 8;
        for (int k = 0; k < 3; k++) l[k] = bt_randf(&rng) * (ext_max[k] - ext_min[k]) + ext_min[k];
        l[3] = 1.0f;
        l[4] = bt_randf(&rng) * 2.0f;
        l[5] = bt_randf(&rng) * 2.0f;
        l[6] = bt_randf(&rng) * 2.0f;
        l[7] = 20.0f;
    }
    WGPUBuffer lights_buf = bt_buffer(&bt, "lights", MAX_LIGHTS * 8 * sizeof(float), WGPUBufferUsage_Storage, lights_init);
    free(lights_init);

    WGPUBindGroupLayout gb_bgl = wgpuRenderPipelineGetBindGroupLayout(gb_pipe, 0);
    WGPUBindGroupEntry scene_entries[2] = {
        {.binding = 0, .buffer = model_ubo, .size = 128},
        {.binding = 1, .buffer = camera_ubo, .size = 128},
    };
    WGPUBindGroup scene_bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = gb_bgl, .entryCount = 2, .entries = scene_entries});

    WGPUBindGroupEntry gb_bg_entries[3] = {
        {.binding = 0, .textureView = gb_views[0]},
        {.binding = 1, .textureView = gb_views[1]},
        {.binding = 2, .textureView = gb_views[2]},
    };
    WGPUBindGroup gb_tex_bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = gb_tex_bgl, .entryCount = 3, .entries = gb_bg_entries});

    WGPUBindGroupEntry lights_bg_entries[3] = {
        {.binding = 0, .buffer = lights_buf, .size = WGPU_WHOLE_SIZE},
        {.binding = 1, .buffer = config_ubo, .size = 4},
        {.binding = 2, .buffer = camera_ubo, .size = 128},
    };
    WGPUBindGroup lights_bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = lights_bgl, .entryCount = 3, .entries = lights_bg_entries});

    WGPUBindGroupLayout cs_bgl = wgpuComputePipelineGetBindGroupLayout(light_pipe, 0);
    WGPUBindGroupEntry cs_entries[3] = {
        {.binding = 0, .buffer = lights_buf, .size = WGPU_WHOLE_SIZE},
        {.binding = 1, .buffer = config_ubo, .size = 4},
        {.binding = 2, .buffer = extent_ubo, .size = sizeof ext_data},
    };
    WGPUBindGroup lights_cs_bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = cs_bgl, .entryCount = 3, .entries = cs_entries});

    BtMat4 model_mat = mat4_translate(0.0f, -45.0f, 0.0f);
    BtMat4 normal_mat = mat4_transpose(bt_inverse(model_mat));
    wgpuQueueWriteBuffer(bt.queue, model_ubo, 0, &model_mat, 64);
    wgpuQueueWriteBuffer(bt.queue, model_ubo, 64, &normal_mat, 64);

    float aspect = (float)a.width / (float)a.height;
    BtMat4 proj = bt_perspective(2.0f * PI / 5.0f, aspect, 1.0f, 2000.0f);
    const float origin[3] = {0, 0, 0}, up[3] = {0, 1, 0};

    double cpu_sum = 0.0, t_wall0 = bt_now_ms();
    for (uint32_t f = 0; f < a.frames; f++) {
        double t0 = bt_now_ms();
        float rad = PI * ((float)(f + 1) * 0.015f);
        float c = cosf(rad), s = sinf(rad);
        float eye[3] = {-100.0f * s, 50.0f, -100.0f * c};
        BtMat4 vp = bt_mul(proj, bt_look_at(eye, origin, up));
        BtMat4 inv_vp = bt_inverse(vp);
        wgpuQueueWriteBuffer(bt.queue, camera_ubo, 0, &vp, 64);
        wgpuQueueWriteBuffer(bt.queue, camera_ubo, 64, &inv_vp, 64);

        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        {
            WGPURenderPassColorAttachment cas[2] = {
                {.view = gb_views[0], .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
                 .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0, 0, 1, 1}},
                {.view = gb_views[1], .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
                 .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0, 0, 0, 1}},
            };
            WGPURenderPassDepthStencilAttachment da = {
                .view = gb_views[2], .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Store, .depthClearValue = 1.0f,
            };
            WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
                .colorAttachmentCount = 2, .colorAttachments = cas, .depthStencilAttachment = &da});
            wgpuRenderPassEncoderSetPipeline(rp, gb_pipe);
            wgpuRenderPassEncoderSetBindGroup(rp, 0, scene_bg, 0, NULL);
            wgpuRenderPassEncoderSetVertexBuffer(rp, 0, vbuf, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetIndexBuffer(rp, ibuf, WGPUIndexFormat_Uint16, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderDrawIndexed(rp, mesh.icount, 1, 0, 0, 0);
            wgpuRenderPassEncoderEnd(rp);
            wgpuRenderPassEncoderRelease(rp);
        }
        {
            WGPUComputePassEncoder cp = wgpuCommandEncoderBeginComputePass(enc, NULL);
            wgpuComputePassEncoderSetPipeline(cp, light_pipe);
            wgpuComputePassEncoderSetBindGroup(cp, 0, lights_cs_bg, 0, NULL);
            wgpuComputePassEncoderDispatchWorkgroups(cp, (MAX_LIGHTS + 63) / 64, 1, 1);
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
            wgpuRenderPassEncoderSetPipeline(rp, def_pipe);
            wgpuRenderPassEncoderSetBindGroup(rp, 0, gb_tex_bg, 0, NULL);
            wgpuRenderPassEncoderSetBindGroup(rp, 1, lights_bg, 0, NULL);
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

    free(mesh.verts); free(mesh.indices);
    wgpuBindGroupRelease(lights_cs_bg); wgpuBindGroupLayoutRelease(cs_bgl);
    wgpuBindGroupRelease(lights_bg); wgpuBindGroupRelease(gb_tex_bg);
    wgpuBindGroupRelease(scene_bg); wgpuBindGroupLayoutRelease(gb_bgl);
    wgpuBufferRelease(lights_buf); wgpuBufferRelease(extent_ubo);
    wgpuBufferRelease(camera_ubo); wgpuBufferRelease(model_ubo); wgpuBufferRelease(config_ubo);
    wgpuComputePipelineRelease(light_pipe); wgpuRenderPipelineRelease(def_pipe); wgpuRenderPipelineRelease(gb_pipe);
    wgpuPipelineLayoutRelease(def_pl); wgpuBindGroupLayoutRelease(lights_bgl); wgpuBindGroupLayoutRelease(gb_tex_bgl);
    wgpuTextureViewRelease(color_view); wgpuTextureRelease(color_tex);
    for (int i = 0; i < 3; i++) wgpuTextureViewRelease(gb_views[i]);
    wgpuTextureRelease(gb_depth); wgpuTextureRelease(gb_albedo); wgpuTextureRelease(gb_normal);
    wgpuShaderModuleRelease(fs_def); wgpuShaderModuleRelease(vs_quad);
    wgpuShaderModuleRelease(cs_light); wgpuShaderModuleRelease(fs_gb); wgpuShaderModuleRelease(vs_gb);
    wgpuBufferRelease(ibuf); wgpuBufferRelease(vbuf);
    return bt_finish(&bt, "deferredRendering", &a, cpu_sum / a.frames, wall_total / a.frames, a.frames * 2ull, a.frames);
}
