/* Port of webgpu-samples/sample/stencilMask (unmodified upstream WGSL).
 * Renders a 6-face stencil cube portal revealing 7 distinct 3D scenes of procedural primitives. */
#include "../common/bt.h"

#define OBJ_PER_SCENE 80u
#define PI 3.14159265358979323846f

typedef struct {
    WGPUBuffer vb;
    WGPUBuffer ib;
    uint32_t index_count;
} Geometry;

typedef struct {
    float uni[20]; /* mat4 world, vec4 color */
    WGPUBuffer ubo;
    WGPUBindGroup bg;
    Geometry *geo;
} ObjInfo;

typedef struct {
    ObjInfo *objs;
    uint32_t count;
    WGPUBuffer shared_ubo;
    float shared[20]; /* mat4 vp, vec3 lightDir, pad */
} Scene;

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
static BtMat4 mat4_rotate_y(float a) {
    float c = cosf(a), s = sinf(a);
    return (BtMat4){{c,0,-s,0, 0,1,0,0, s,0,c,0, 0,0,0,1}};
}
static BtMat4 mat4_rotate_z(float a) {
    float c = cosf(a), s = sinf(a);
    return (BtMat4){{c,s,0,0, -s,c,0,0, 0,0,1,0, 0,0,0,1}};
}

static void hsl_to_rgba(float h, float s, float l, float out[4]) {
    h = h - floorf(h);
    float c = (1.0f - fabsf(2.0f * l - 1.0f)) * s;
    float x = c * (1.0f - fabsf(fmodf(h * 6.0f, 2.0f) - 1.0f));
    float m = l - c * 0.5f;
    float r = 0, g = 0, b = 0;
    int seg = (int)(h * 6.0f);
    switch (seg) {
        case 0: r = c; g = x; break;
        case 1: r = x; g = c; break;
        case 2: g = c; b = x; break;
        case 3: g = x; b = c; break;
        case 4: r = x; b = c; break;
        default: r = c; b = x; break;
    }
    out[0] = r + m; out[1] = g + m; out[2] = b + m; out[3] = 1.0f;
}

static Geometry upload_geo(Bt *bt, const char *label, const float *v, uint32_t nv, const uint16_t *idx, uint32_t ni) {
    return (Geometry){
        .vb = bt_buffer(bt, label, (uint64_t)nv * 8 * sizeof(float), WGPUBufferUsage_Vertex, v),
        .ib = bt_buffer(bt, label, (uint64_t)ni * sizeof(uint16_t), WGPUBufferUsage_Index, idx),
        .index_count = ni,
    };
}

static Geometry make_plane(Bt *bt) {
    /* 1x1 XZ plane shifted to y = +0.5, normal +Y (matches stencilMask/main.ts) */
    static const float v[4 * 8] = {
        -0.5f, 0.5f, -0.5f,  0, 1, 0,  0, 0,
         0.5f, 0.5f, -0.5f,  0, 1, 0,  1, 0,
        -0.5f, 0.5f,  0.5f,  0, 1, 0,  0, 1,
         0.5f, 0.5f,  0.5f,  0, 1, 0,  1, 1,
    };
    static const uint16_t idx[6] = {0, 2, 1, 2, 3, 1};
    return upload_geo(bt, "plane", v, 4, idx, 6);
}

static Geometry make_cube(Bt *bt) {
    static const float dirs[6][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    static const int faces[6][3] = {{5,2,0},{4,2,1},{0,5,2},{0,4,3},{0,2,4},{1,2,5}};
    float v[24 * 8];
    uint16_t idx[36];
    int vo = 0, io = 0;
    for (int f = 0; f < 6; f++) {
        const float *t = dirs[faces[f][0]], *b = dirs[faces[f][1]], *n = dirs[faces[f][2]];
        for (int u = 0; u < 2; u++) for (int w = 0; w < 2; w++) {
            float su = u ? 0.5f : -0.5f, sw = w ? 0.5f : -0.5f;
            for (int k = 0; k < 3; k++) v[vo++] = 0.5f * n[k] + su * t[k] + sw * b[k];
            for (int k = 0; k < 3; k++) v[vo++] = n[k];
            v[vo++] = (float)u; v[vo++] = (float)w;
        }
        uint16_t base = (uint16_t)(f * 4);
        idx[io++] = base + 0; idx[io++] = base + 2; idx[io++] = base + 1;
        idx[io++] = base + 2; idx[io++] = base + 3; idx[io++] = base + 1;
    }
    return upload_geo(bt, "cube", v, 24, idx, 36);
}

static Geometry make_sphere(Bt *bt, int segs, int rings, float radius) {
    int nv = (segs + 1) * (rings + 1);
    float *v = malloc((size_t)nv * 8 * sizeof(float));
    uint16_t *idx = malloc((size_t)segs * (size_t)rings * 6 * sizeof(uint16_t));
    int vo = 0, io = 0;
    for (int iy = 0; iy <= rings; iy++) {
        float t = (float)iy / (float)rings * PI;
        float st = sinf(t), ct = cosf(t);
        for (int ix = 0; ix <= segs; ix++) {
            float p = (float)ix / (float)segs * 2.0f * PI;
            float nx = st * cosf(p), ny = ct, nz = st * sinf(p);
            v[vo++] = radius * nx; v[vo++] = radius * ny; v[vo++] = radius * nz;
            v[vo++] = nx; v[vo++] = ny; v[vo++] = nz;
            v[vo++] = (float)ix / (float)segs; v[vo++] = (float)iy / (float)rings;
        }
    }
    int st = segs + 1;
    for (int iy = 0; iy < rings; iy++) for (int ix = 0; ix < segs; ix++) {
        uint16_t a = (uint16_t)(iy * st + ix), b = (uint16_t)(a + 1);
        uint16_t c = (uint16_t)(a + st), d = (uint16_t)(c + 1);
        idx[io++] = a; idx[io++] = b; idx[io++] = c;
        idx[io++] = b; idx[io++] = d; idx[io++] = c;
    }
    Geometry g = upload_geo(bt, "sphere", v, (uint32_t)nv, idx, (uint32_t)io);
    free(v); free(idx);
    return g;
}

static Geometry make_torus(Bt *bt, int rseg, int bseg, float R, float r) {
    int nv = (rseg + 1) * (bseg + 1);
    float *v = malloc((size_t)nv * 8 * sizeof(float));
    uint16_t *idx = malloc((size_t)rseg * (size_t)bseg * 6 * sizeof(uint16_t));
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
            v[vo++] = (float)i / (float)rseg; v[vo++] = (float)j / (float)bseg;
        }
    }
    int st = bseg + 1;
    for (int i = 0; i < rseg; i++) for (int j = 0; j < bseg; j++) {
        uint16_t a = (uint16_t)(i * st + j), b = (uint16_t)(a + 1);
        uint16_t c = (uint16_t)(a + st), d = (uint16_t)(c + 1);
        idx[io++] = a; idx[io++] = b; idx[io++] = c;
        idx[io++] = b; idx[io++] = d; idx[io++] = c;
    }
    Geometry g = upload_geo(bt, "torus", v, (uint32_t)nv, idx, (uint32_t)io);
    free(v); free(idx);
    return g;
}

static Geometry make_cone_cyl(Bt *bt, float rbot, float rtop, int segs) {
    /* Side + top/bottom caps */
    int nv = (segs + 1) * 4 + 2;
    float *v = malloc((size_t)nv * 8 * sizeof(float));
    uint16_t *idx = malloc((size_t)segs * 12 * sizeof(uint16_t));
    int vo = 0, io = 0;
    float dr = rbot - rtop, ny = dr / sqrtf(dr * dr + 4.0f), nr = 2.0f / sqrtf(dr * dr + 4.0f);
    for (int i = 0; i <= segs; i++) {
        float a = (float)i / (float)segs * 2.0f * PI;
        float ca = cosf(a), sa = sinf(a);
        v[vo++] = rbot * ca; v[vo++] = -1.0f; v[vo++] = rbot * sa;
        v[vo++] = nr * ca; v[vo++] = ny; v[vo++] = nr * sa;
        v[vo++] = (float)i / (float)segs; v[vo++] = 0;
        v[vo++] = rtop * ca; v[vo++] =  1.0f; v[vo++] = rtop * sa;
        v[vo++] = nr * ca; v[vo++] = ny; v[vo++] = nr * sa;
        v[vo++] = (float)i / (float)segs; v[vo++] = 1;
    }
    for (int i = 0; i < segs; i++) {
        uint16_t a = (uint16_t)(i * 2), b = a + 1, c = a + 2, d = a + 3;
        idx[io++] = a; idx[io++] = b; idx[io++] = c;
        idx[io++] = b; idx[io++] = d; idx[io++] = c;
    }
    /* Bottom & top caps */
    uint16_t bc = (uint16_t)(vo / 8);
    v[vo++] = 0; v[vo++] = -1; v[vo++] = 0; v[vo++] = 0; v[vo++] = -1; v[vo++] = 0; v[vo++] = 0.5f; v[vo++] = 0.5f;
    uint16_t tc = (uint16_t)(vo / 8);
    v[vo++] = 0; v[vo++] =  1; v[vo++] = 0; v[vo++] = 0; v[vo++] =  1; v[vo++] = 0; v[vo++] = 0.5f; v[vo++] = 0.5f;
    uint16_t b0 = (uint16_t)(vo / 8);
    for (int i = 0; i <= segs; i++) {
        float a = (float)i / (float)segs * 2.0f * PI;
        v[vo++] = rbot * cosf(a); v[vo++] = -1; v[vo++] = rbot * sinf(a);
        v[vo++] = 0; v[vo++] = -1; v[vo++] = 0; v[vo++] = 0; v[vo++] = 0;
    }
    uint16_t t0 = (uint16_t)(vo / 8);
    for (int i = 0; i <= segs; i++) {
        float a = (float)i / (float)segs * 2.0f * PI;
        v[vo++] = rtop * cosf(a); v[vo++] = 1; v[vo++] = rtop * sinf(a);
        v[vo++] = 0; v[vo++] = 1; v[vo++] = 0; v[vo++] = 0; v[vo++] = 0;
    }
    for (int i = 0; i < segs; i++) {
        idx[io++] = bc; idx[io++] = (uint16_t)(b0 + i); idx[io++] = (uint16_t)(b0 + i + 1);
        idx[io++] = tc; idx[io++] = (uint16_t)(t0 + i + 1); idx[io++] = (uint16_t)(t0 + i);
    }
    Geometry g = upload_geo(bt, "cone_cyl", v, (uint32_t)(vo / 8), idx, (uint32_t)io);
    free(v); free(idx);
    return g;
}

static Scene make_scene(Bt *bt, WGPUBindGroupLayout bgl, uint32_t count, float hue, Geometry *geo, uint32_t *rng) {
    Scene s = {.count = count};
    s.shared_ubo = bt_buffer(bt, "shared ubo", sizeof s.shared, WGPUBufferUsage_Uniform, NULL);
    s.objs = calloc(count, sizeof(ObjInfo));
    for (uint32_t i = 0; i < count; i++) {
        ObjInfo *o = &s.objs[i];
        o->geo = geo;
        hsl_to_rgba(hue + bt_randf(rng) * 0.2f, 0.7f + bt_randf(rng) * 0.3f, 0.5f + bt_randf(rng) * 0.3f, o->uni + 16);
        o->ubo = bt_buffer(bt, "obj ubo", sizeof o->uni, WGPUBufferUsage_Uniform, o->uni);
        WGPUBindGroupEntry e[2] = {
            {.binding = 0, .buffer = o->ubo, .size = sizeof o->uni},
            {.binding = 1, .buffer = s.shared_ubo, .size = sizeof s.shared},
        };
        o->bg = wgpuDeviceCreateBindGroup(bt->device, &(WGPUBindGroupDescriptor){
            .layout = bgl, .entryCount = 2, .entries = e});
    }
    return s;
}

static void update_mask(Bt *bt, float time, float aspect, Scene *s, const float rot[3]) {
    BtMat4 proj = bt_perspective(30.0f * PI / 180.0f, aspect, 0.5f, 100.0f);
    const float eye[3] = {0, 0, 45}, at[3] = {0, 0, 0}, up[3] = {0, 1, 0};
    BtMat4 vp = bt_mul(proj, bt_look_at(eye, at, up));
    memcpy(s->shared, vp.m, 64);
    float l = sqrtf(1.0f + 64.0f + 100.0f);
    s->shared[16] = 1.0f / l; s->shared[17] = 8.0f / l; s->shared[18] = 10.0f / l; s->shared[19] = 0;
    wgpuQueueWriteBuffer(bt->queue, s->shared_ubo, 0, s->shared, sizeof s->shared);

    BtMat4 w = mat4_id();
    w = bt_mul(w, mat4_rotate_x(time * 0.25f));
    w = bt_mul(w, mat4_rotate_y(time * 0.15f));
    w = bt_mul(w, mat4_rotate_x(rot[0] * PI));
    w = bt_mul(w, mat4_rotate_z(rot[2] * PI));
    w = bt_mul(w, mat4_scale(10, 10, 10));
    memcpy(s->objs[0].uni, w.m, 64);
    wgpuQueueWriteBuffer(bt->queue, s->objs[0].ubo, 0, s->objs[0].uni, sizeof s->objs[0].uni);
}

static void update_scene(Bt *bt, float time, float aspect, Scene *s, bool orbit_cam) {
    BtMat4 proj = bt_perspective(30.0f * PI / 180.0f, aspect, 0.5f, 100.0f);
    float eye[3] = {0, 0, 35};
    if (orbit_cam) {
        float t = time * 0.1f;
        eye[0] = cosf(t) * 35.0f; eye[1] = 4.0f; eye[2] = sinf(t) * 35.0f;
    }
    const float at[3] = {0, 0, 0}, up[3] = {0, 1, 0};
    BtMat4 vp = bt_mul(proj, bt_look_at(eye, at, up));
    memcpy(s->shared, vp.m, 64);
    float l = sqrtf(1.0f + 64.0f + 100.0f);
    s->shared[16] = 1.0f / l; s->shared[17] = 8.0f / l; s->shared[18] = 10.0f / l; s->shared[19] = 0;
    wgpuQueueWriteBuffer(bt->queue, s->shared_ubo, 0, s->shared, sizeof s->shared);

    for (uint32_t i = 0; i < s->count; i++) {
        float fi = (float)i;
        BtMat4 w = mat4_translate(0, 0, sinf(fi * 3.721f + time * 0.1f) * 10.0f);
        w = bt_mul(w, mat4_rotate_x(fi * 4.567f));
        w = bt_mul(w, mat4_rotate_y(fi * 2.967f));
        w = bt_mul(w, mat4_translate(0, 0, sinf(fi * 9.721f + time * 0.1f) * 10.0f));
        w = bt_mul(w, mat4_rotate_x(time * (orbit_cam ? 1.53f : 0.53f) + fi));
        memcpy(s->objs[i].uni, w.m, 64);
        wgpuQueueWriteBuffer(bt->queue, s->objs[i].ubo, 0, s->objs[i].uni, sizeof s->objs[i].uni);
    }
}

static void draw_scene(WGPUCommandEncoder enc, WGPUTextureView color_v, WGPUTextureView ds_v,
                       bool clear_all, WGPURenderPipeline pipe, const Scene *s, uint32_t stencil_ref) {
    WGPURenderPassColorAttachment ca = {
        .view = color_v, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
        .loadOp = clear_all ? WGPULoadOp_Clear : WGPULoadOp_Load,
        .storeOp = WGPUStoreOp_Store, .clearValue = {0.2, 0.2, 0.2, 1.0},
    };
    WGPURenderPassDepthStencilAttachment da = {
        .view = ds_v,
        .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Store, .depthClearValue = 1.0f,
        .stencilLoadOp = clear_all ? WGPULoadOp_Clear : WGPULoadOp_Load,
        .stencilStoreOp = WGPUStoreOp_Store, .stencilClearValue = 0,
    };
    WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
        .colorAttachmentCount = 1, .colorAttachments = &ca, .depthStencilAttachment = &da});
    wgpuRenderPassEncoderSetPipeline(rp, pipe);
    wgpuRenderPassEncoderSetStencilReference(rp, stencil_ref);
    for (uint32_t i = 0; i < s->count; i++) {
        wgpuRenderPassEncoderSetBindGroup(rp, 0, s->objs[i].bg, 0, NULL);
        wgpuRenderPassEncoderSetVertexBuffer(rp, 0, s->objs[i].geo->vb, 0, WGPU_WHOLE_SIZE);
        wgpuRenderPassEncoderSetIndexBuffer(rp, s->objs[i].geo->ib, WGPUIndexFormat_Uint16, 0, WGPU_WHOLE_SIZE);
        wgpuRenderPassEncoderDrawIndexed(rp, s->objs[i].geo->index_count, 1, 0, 0, 0);
    }
    wgpuRenderPassEncoderEnd(rp);
    wgpuRenderPassEncoderRelease(rp);
}

static void free_scene(Scene *s) {
    for (uint32_t i = 0; i < s->count; i++) { wgpuBindGroupRelease(s->objs[i].bg); wgpuBufferRelease(s->objs[i].ubo); }
    free(s->objs);
    wgpuBufferRelease(s->shared_ubo);
}

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1280, 720, 36, 1);
    Bt bt = bt_open();

    WGPUShaderModule mod = bt_shader_file(&bt, "stencilMask/simple-lighting.wgsl");

    WGPUBindGroupLayoutEntry entries[2] = {
        {.binding = 0, .visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment,
         .buffer = {.type = WGPUBufferBindingType_Uniform}},
        {.binding = 1, .visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment,
         .buffer = {.type = WGPUBufferBindingType_Uniform}},
    };
    WGPUBindGroupLayout bgl = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){
        .entryCount = 2, .entries = entries});
    WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){
        .bindGroupLayoutCount = 1, .bindGroupLayouts = &bgl});

    WGPUVertexAttribute attrs[3] = {
        {.format = WGPUVertexFormat_Float32x3, .offset = 0, .shaderLocation = 0},
        {.format = WGPUVertexFormat_Float32x3, .offset = 12, .shaderLocation = 1},
        {.format = WGPUVertexFormat_Float32x2, .offset = 24, .shaderLocation = 2},
    };
    WGPUVertexBufferLayout vbl = {
        .arrayStride = 32, .stepMode = WGPUVertexStepMode_Vertex, .attributeCount = 3, .attributes = attrs,
    };
    WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState frag = {.module = mod, .entryPoint = bt_sv("myFSMain"), .targetCount = 1, .targets = &ct};

    WGPUDepthStencilState ds_set = {
        .format = WGPUTextureFormat_Depth24PlusStencil8,
        .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Less,
        .stencilFront = {.compare = WGPUCompareFunction_Always, .failOp = WGPUStencilOperation_Keep,
                         .depthFailOp = WGPUStencilOperation_Keep, .passOp = WGPUStencilOperation_Replace},
        .stencilBack = {.compare = WGPUCompareFunction_Always, .failOp = WGPUStencilOperation_Keep,
                        .depthFailOp = WGPUStencilOperation_Keep, .passOp = WGPUStencilOperation_Keep},
        .stencilReadMask = 0xFFFFFFFFu, .stencilWriteMask = 0xFFFFFFFFu,
    };
    WGPURenderPipeline set_pipe = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("stencilSet"), .layout = pl,
        .vertex = {.module = mod, .entryPoint = bt_sv("myVSMain"), .bufferCount = 1, .buffers = &vbl},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList, .cullMode = WGPUCullMode_Back},
        .depthStencil = &ds_set, .multisample = {.count = 1, .mask = ~0u}, .fragment = &frag,
    });

    WGPUDepthStencilState ds_mask = ds_set;
    ds_mask.stencilFront.compare = WGPUCompareFunction_Equal;
    ds_mask.stencilFront.passOp = WGPUStencilOperation_Keep;
    WGPURenderPipeline mask_pipe = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("stencilMask"), .layout = pl,
        .vertex = {.module = mod, .entryPoint = bt_sv("myVSMain"), .bufferCount = 1, .buffers = &vbl},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList, .cullMode = WGPUCullMode_Back},
        .depthStencil = &ds_mask, .multisample = {.count = 1, .mask = ~0u}, .fragment = &frag,
    });

    Geometry plane = make_plane(&bt);
    Geometry geos[7] = {
        make_sphere(&bt, 16, 12, 1.0f),
        make_cube(&bt),
        make_torus(&bt, 16, 12, 1.0f, 0.45f),
        make_cone_cyl(&bt, 1.0f, 0.0f, 16),
        make_cone_cyl(&bt, 0.8f, 0.8f, 16),
        make_sphere(&bt, 6, 5, 1.1f),
        make_torus(&bt, 8, 6, 1.0f, 0.45f),
    };

    uint32_t rng = 0x57E4C11u;
    Scene masks[6];
    for (int i = 0; i < 6; i++) masks[i] = make_scene(&bt, bgl, 1, (float)i / 6.0f + 0.5f, &plane, &rng);
    Scene scenes[7];
    for (int i = 0; i < 7; i++) scenes[i] = make_scene(&bt, bgl, OBJ_PER_SCENE, (float)i / 7.0f, &geos[i], &rng);

    WGPUTexture color_tex = bt_texture(&bt, "color", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView color_view = wgpuTextureCreateView(color_tex, NULL);
    WGPUTexture ds_tex = bt_texture(&bt, "ds", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_Depth24PlusStencil8, WGPUTextureUsage_RenderAttachment);
    WGPUTextureView ds_view = wgpuTextureCreateView(ds_tex, NULL);

    static const float rots[6][3] = {
        {0, 0, 0}, {1, 0, 0}, {0, 0, 0.5f}, {0, 0, -0.5f}, {-0.5f, 0, 0}, {0.5f, 0, 0},
    };
    float aspect = (float)a.width / (float)a.height;
    double cpu_sum = 0.0, t_wall0 = bt_now_ms();
    for (uint32_t f = 0; f < a.frames; f++) {
        double t0 = bt_now_ms();
        float time = 1.5f + (float)(f + 1) * 0.08f;
        for (int i = 0; i < 6; i++) update_mask(&bt, time, aspect, &masks[i], rots[i]);
        for (int i = 0; i < 7; i++) update_scene(&bt, time, aspect, &scenes[i], (i & 1) != 0);

        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        for (int i = 0; i < 6; i++)
            draw_scene(enc, color_view, ds_view, i == 0, set_pipe, &masks[i], (uint32_t)(i + 1));
        for (int i = 0; i < 7; i++)
            draw_scene(enc, color_view, ds_view, false, mask_pipe, &scenes[i], (uint32_t)i);
        bt_submit(&bt, enc);
        cpu_sum += bt_now_ms() - t0;
    }
    bt_wait(&bt);
    double wall_total = bt_now_ms() - t_wall0;

    void *px = bt_read_texture(&bt, color_tex, a.width, a.height, 4);
    bt_save_rgba8(&a, px, a.width, a.height);
    free(px);

    wgpuTextureViewRelease(ds_view); wgpuTextureRelease(ds_tex);
    wgpuTextureViewRelease(color_view); wgpuTextureRelease(color_tex);
    for (int i = 0; i < 7; i++) free_scene(&scenes[i]);
    for (int i = 0; i < 6; i++) free_scene(&masks[i]);
    for (int i = 0; i < 7; i++) { wgpuBufferRelease(geos[i].ib); wgpuBufferRelease(geos[i].vb); }
    wgpuBufferRelease(plane.ib); wgpuBufferRelease(plane.vb);
    wgpuRenderPipelineRelease(mask_pipe); wgpuRenderPipelineRelease(set_pipe);
    wgpuPipelineLayoutRelease(pl); wgpuBindGroupLayoutRelease(bgl); wgpuShaderModuleRelease(mod);
    return bt_finish(&bt, "stencilMask", &a, cpu_sum / a.frames, wall_total / a.frames,
                     a.frames * (6ull + 7ull * OBJ_PER_SCENE), 0);
}
