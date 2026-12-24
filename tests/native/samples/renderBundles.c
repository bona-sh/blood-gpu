/* Port of webgpu-samples/sample/renderBundles (unmodified upstream WGSL).
 * Generates deterministic procedural Saturn planet & moon textures and executes a WGPURenderBundle. */
#include "../common/bt.h"

#define ASTEROID_COUNT 2000u
#define PI 3.14159265358979323846f

typedef struct {
    WGPUBuffer vb;
    WGPUBuffer ib;
    uint32_t index_count;
} SphereGeo;

typedef struct {
    SphereGeo *geo;
    WGPUBuffer ubo;
    WGPUBindGroup bg;
} Renderable;

static BtMat4 mat4_id(void) { return (BtMat4){{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}}; }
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
static BtMat4 mat4_rotate_z(float a) {
    float c = cosf(a), s = sinf(a);
    return (BtMat4){{c,s,0,0, -s,c,0,0, 0,0,1,0, 0,0,0,1}};
}

static SphereGeo create_sphere(Bt *bt, float radius, int wseg, int hseg, float randomness, uint32_t *rng) {
    int nv = (wseg + 1) * (hseg + 1);
    float *verts = malloc((size_t)nv * 8 * sizeof(float));
    uint16_t *indices = malloc((size_t)wseg * (size_t)hseg * 6 * sizeof(uint16_t));
    int vo = 0, io = 0;
    for (int iy = 0; iy <= hseg; iy++) {
        float v = (float)iy / (float)hseg;
        float u_off = iy == 0 ? 0.5f / (float)wseg : (iy == hseg ? -0.5f / (float)wseg : 0.0f);
        float first[3] = {0, 0, 0}, cur[3] = {0, 0, 0};
        for (int ix = 0; ix <= wseg; ix++) {
            float u = (float)ix / (float)wseg;
            if (ix == wseg) {
                cur[0] = first[0]; cur[1] = first[1]; cur[2] = first[2];
            } else if (ix == 0 || (iy != 0 && iy != hseg)) {
                float rr = radius + (bt_randf(rng) - 0.5f) * 2.0f * randomness * radius;
                cur[0] = -rr * cosf(u * 2.0f * PI) * sinf(v * PI);
                cur[1] =  rr * cosf(v * PI);
                cur[2] =  rr * sinf(u * 2.0f * PI) * sinf(v * PI);
                if (ix == 0) { first[0] = cur[0]; first[1] = cur[1]; first[2] = cur[2]; }
            }
            float len = sqrtf(cur[0]*cur[0] + cur[1]*cur[1] + cur[2]*cur[2]);
            if (len < 1e-6f) len = 1.0f;
            verts[vo++] = cur[0]; verts[vo++] = cur[1]; verts[vo++] = cur[2];
            verts[vo++] = cur[0] / len; verts[vo++] = cur[1] / len; verts[vo++] = cur[2] / len;
            verts[vo++] = u + u_off; verts[vo++] = 1.0f - v;
        }
    }
    int stride = wseg + 1;
    for (int iy = 0; iy < hseg; iy++) {
        for (int ix = 0; ix < wseg; ix++) {
            uint16_t a = (uint16_t)(iy * stride + ix + 1);
            uint16_t b = (uint16_t)(iy * stride + ix);
            uint16_t c = (uint16_t)((iy + 1) * stride + ix);
            uint16_t d = (uint16_t)((iy + 1) * stride + ix + 1);
            if (iy != 0) { indices[io++] = a; indices[io++] = b; indices[io++] = d; }
            if (iy != hseg - 1) { indices[io++] = b; indices[io++] = c; indices[io++] = d; }
        }
    }
    SphereGeo g = {
        .vb = bt_buffer(bt, "sphere vb", (uint64_t)nv * 8 * sizeof(float), WGPUBufferUsage_Vertex, verts),
        .ib = bt_buffer(bt, "sphere ib", (uint64_t)io * sizeof(uint16_t), WGPUBufferUsage_Index, indices),
        .index_count = (uint32_t)io,
    };
    free(verts); free(indices);
    return g;
}

static WGPUTexture make_planet_texture(Bt *bt) {
    const uint32_t w = 256, h = 128;
    uint8_t *px = malloc((size_t)w * h * 4);
    for (uint32_t y = 0; y < h; y++) {
        float v = (float)y / (float)h;
        for (uint32_t x = 0; x < w; x++) {
            float u = (float)x / (float)w;
            float swirl = 0.015f * sinf(u * 2.0f * PI * 3.0f + v * 14.0f);
            float lat = v + swirl;
            float band = 0.5f + 0.30f * sinf(lat * 26.0f) + 0.20f * cosf(lat * 52.0f + 1.0f);
            float polar = fabsf(v - 0.5f) * 2.0f;
            float r = (0.82f + 0.16f * band) * (1.0f - 0.25f * polar);
            float g = (0.68f + 0.20f * band) * (1.0f - 0.20f * polar);
            float b = (0.45f + 0.18f * band) * (1.0f - 0.05f * polar);
            size_t i = ((size_t)y * w + x) * 4;
            px[i + 0] = (uint8_t)(fminf(fmaxf(r, 0.0f), 1.0f) * 255.0f);
            px[i + 1] = (uint8_t)(fminf(fmaxf(g, 0.0f), 1.0f) * 255.0f);
            px[i + 2] = (uint8_t)(fminf(fmaxf(b, 0.0f), 1.0f) * 255.0f);
            px[i + 3] = 255;
        }
    }
    WGPUTexture t = bt_texture(bt, "planet", w, h, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm,
        WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst);
    WGPUTexelCopyTextureInfo dst = {.texture = t, .aspect = WGPUTextureAspect_All};
    WGPUTexelCopyBufferLayout src = {.bytesPerRow = w * 4, .rowsPerImage = h};
    wgpuQueueWriteTexture(bt->queue, &dst, px, (size_t)w * h * 4, &src, &(WGPUExtent3D){w, h, 1});
    free(px);
    return t;
}

static WGPUTexture make_moon_texture(Bt *bt) {
    const uint32_t w = 128, h = 128;
    uint8_t *px = malloc((size_t)w * h * 4);
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            float u = (float)x / (float)w, v = (float)y / (float)h;
            float n = 0.62f + 0.16f * sinf(u * 25.0f) * cosf(v * 25.0f) + 0.10f * sinf((u + v) * 40.0f);
            size_t i = ((size_t)y * w + x) * 4;
            px[i + 0] = (uint8_t)(n * 235.0f);
            px[i + 1] = (uint8_t)(n * 225.0f);
            px[i + 2] = (uint8_t)(n * 210.0f);
            px[i + 3] = 255;
        }
    }
    WGPUTexture t = bt_texture(bt, "moon", w, h, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm,
        WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst);
    WGPUTexelCopyTextureInfo dst = {.texture = t, .aspect = WGPUTextureAspect_All};
    WGPUTexelCopyBufferLayout src = {.bytesPerRow = w * 4, .rowsPerImage = h};
    wgpuQueueWriteTexture(bt->queue, &dst, px, (size_t)w * h * 4, &src, &(WGPUExtent3D){w, h, 1});
    free(px);
    return t;
}

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1280, 720, 36, 1);
    Bt bt = bt_open();

    WGPUShaderModule mod = bt_shader_file(&bt, "renderBundles/mesh.wgsl");

    WGPUVertexAttribute attrs[3] = {
        {.format = WGPUVertexFormat_Float32x3, .offset = 0, .shaderLocation = 0},
        {.format = WGPUVertexFormat_Float32x3, .offset = 3 * sizeof(float), .shaderLocation = 1},
        {.format = WGPUVertexFormat_Float32x2, .offset = 6 * sizeof(float), .shaderLocation = 2},
    };
    WGPUVertexBufferLayout vbl = {
        .arrayStride = 8 * sizeof(float), .stepMode = WGPUVertexStepMode_Vertex,
        .attributeCount = 3, .attributes = attrs,
    };
    WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState frag = {.module = mod, .entryPoint = bt_sv("fragmentMain"), .targetCount = 1, .targets = &ct};
    WGPUDepthStencilState ds = {
        .format = WGPUTextureFormat_Depth24Plus,
        .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Less,
        .stencilReadMask = 0xFFFFFFFFu, .stencilWriteMask = 0xFFFFFFFFu,
    };
    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("renderBundles"),
        .vertex = {.module = mod, .entryPoint = bt_sv("vertexMain"), .bufferCount = 1, .buffers = &vbl},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList, .cullMode = WGPUCullMode_Back},
        .depthStencil = &ds, .multisample = {.count = 1, .mask = ~0u}, .fragment = &frag,
    });

    WGPUTexture planet_tex = make_planet_texture(&bt);
    WGPUTexture moon_tex = make_moon_texture(&bt);
    WGPUTextureView planet_view = wgpuTextureCreateView(planet_tex, NULL);
    WGPUTextureView moon_view = wgpuTextureCreateView(moon_tex, NULL);
    WGPUSampler sampler = wgpuDeviceCreateSampler(bt.device, &(WGPUSamplerDescriptor){
        .magFilter = WGPUFilterMode_Linear, .minFilter = WGPUFilterMode_Linear,
        .lodMaxClamp = 32.0f, .maxAnisotropy = 1,
    });

    WGPUBuffer frame_ubo = bt_buffer(&bt, "frame ubo", sizeof(BtMat4), WGPUBufferUsage_Uniform, NULL);
    WGPUBindGroupLayout bgl0 = wgpuRenderPipelineGetBindGroupLayout(pipeline, 0);
    WGPUBindGroupLayout bgl1 = wgpuRenderPipelineGetBindGroupLayout(pipeline, 1);
    WGPUBindGroup frame_bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = bgl0, .entryCount = 1,
        .entries = &(WGPUBindGroupEntry){.binding = 0, .buffer = frame_ubo, .size = sizeof(BtMat4)}});

    uint32_t rng = 0xB00D1E55u;
    SphereGeo planet_geo = create_sphere(&bt, 1.0f, 32, 16, 0.0f, &rng);
    SphereGeo asteroid_geos[5] = {
        create_sphere(&bt, 0.015f, 8, 6, 0.15f, &rng),
        create_sphere(&bt, 0.020f, 8, 6, 0.15f, &rng),
        create_sphere(&bt, 0.026f, 8, 6, 0.15f, &rng),
        create_sphere(&bt, 0.032f, 8, 6, 0.15f, &rng),
        create_sphere(&bt, 0.045f, 16, 8, 0.15f, &rng),
    };

    uint32_t total = 1 + ASTEROID_COUNT;
    Renderable *items = calloc(total, sizeof(Renderable));
    {
        BtMat4 id = mat4_id();
        items[0].geo = &planet_geo;
        items[0].ubo = bt_buffer(&bt, "planet ubo", sizeof(BtMat4), WGPUBufferUsage_Uniform, &id);
        WGPUBindGroupEntry e[3] = {
            {.binding = 0, .buffer = items[0].ubo, .size = sizeof(BtMat4)},
            {.binding = 1, .sampler = sampler},
            {.binding = 2, .textureView = planet_view},
        };
        items[0].bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
            .layout = bgl1, .entryCount = 3, .entries = e});
    }
    for (uint32_t i = 1; i < total; i++) {
        float rad = bt_randf(&rng) * 1.7f + 1.25f;
        float ang = bt_randf(&rng) * 2.0f * PI;
        float x = sinf(ang) * rad;
        float y = (bt_randf(&rng) - 0.5f) * 0.03f;
        float z = cosf(ang) * rad;
        BtMat4 m = bt_mul(mat4_translate(x, y, z),
                   bt_mul(mat4_rotate_x(bt_randf(&rng) * PI), mat4_rotate_y(bt_randf(&rng) * PI)));
        items[i].geo = &asteroid_geos[i % 5];
        items[i].ubo = bt_buffer(&bt, "ast ubo", sizeof(BtMat4), WGPUBufferUsage_Uniform, &m);
        WGPUBindGroupEntry e[3] = {
            {.binding = 0, .buffer = items[i].ubo, .size = sizeof(BtMat4)},
            {.binding = 1, .sampler = sampler},
            {.binding = 2, .textureView = moon_view},
        };
        items[i].bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
            .layout = bgl1, .entryCount = 3, .entries = e});
    }

    /* Record the entire scene once into a WGPURenderBundle */
    WGPUTextureFormat color_fmt = WGPUTextureFormat_RGBA8Unorm;
    WGPURenderBundleEncoder rbe = wgpuDeviceCreateRenderBundleEncoder(bt.device, &(WGPURenderBundleEncoderDescriptor){
        .label = bt_sv("scene bundle"),
        .colorFormatCount = 1, .colorFormats = &color_fmt,
        .depthStencilFormat = WGPUTextureFormat_Depth24Plus,
        .sampleCount = 1,
    });
    wgpuRenderBundleEncoderSetPipeline(rbe, pipeline);
    wgpuRenderBundleEncoderSetBindGroup(rbe, 0, frame_bg, 0, NULL);
    for (uint32_t i = 0; i < total; i++) {
        wgpuRenderBundleEncoderSetBindGroup(rbe, 1, items[i].bg, 0, NULL);
        wgpuRenderBundleEncoderSetVertexBuffer(rbe, 0, items[i].geo->vb, 0, WGPU_WHOLE_SIZE);
        wgpuRenderBundleEncoderSetIndexBuffer(rbe, items[i].geo->ib, WGPUIndexFormat_Uint16, 0, WGPU_WHOLE_SIZE);
        wgpuRenderBundleEncoderDrawIndexed(rbe, items[i].geo->index_count, 1, 0, 0, 0);
    }
    WGPURenderBundle bundle = wgpuRenderBundleEncoderFinish(rbe, NULL);
    wgpuRenderBundleEncoderRelease(rbe);

    WGPUTexture color_tex = bt_texture(&bt, "color", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView color_view = wgpuTextureCreateView(color_tex, NULL);
    WGPUTexture depth_tex = bt_texture(&bt, "depth", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_Depth24Plus, WGPUTextureUsage_RenderAttachment);
    WGPUTextureView depth_view = wgpuTextureCreateView(depth_tex, NULL);

    float aspect = (float)a.width / (float)a.height;
    BtMat4 proj = bt_perspective(2.0f * PI / 5.0f, aspect, 1.0f, 100.0f);

    double cpu_sum = 0.0, t_wall0 = bt_now_ms();
    for (uint32_t f = 0; f < a.frames; f++) {
        double t0 = bt_now_ms();
        float now = (float)(f + 1) * 0.25f;
        BtMat4 view = mat4_translate(0, 0, -4.0f);
        view = bt_mul(view, mat4_rotate_z(PI * 0.1f));
        view = bt_mul(view, mat4_rotate_x(PI * 0.14f));
        view = bt_mul(view, mat4_rotate_y(now * 0.05f));
        BtMat4 vp = bt_mul(proj, view);
        wgpuQueueWriteBuffer(bt.queue, frame_ubo, 0, &vp, sizeof vp);

        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPURenderPassColorAttachment ca = {
            .view = color_view, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
            .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0, 0, 0, 1},
        };
        WGPURenderPassDepthStencilAttachment da = {
            .view = depth_view, .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Store, .depthClearValue = 1.0f,
        };
        WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
            .colorAttachmentCount = 1, .colorAttachments = &ca, .depthStencilAttachment = &da});
        wgpuRenderPassEncoderExecuteBundles(rp, 1, &bundle);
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
    wgpuRenderBundleRelease(bundle);
    for (uint32_t i = 0; i < total; i++) { wgpuBindGroupRelease(items[i].bg); wgpuBufferRelease(items[i].ubo); }
    free(items);
    for (int i = 0; i < 5; i++) { wgpuBufferRelease(asteroid_geos[i].ib); wgpuBufferRelease(asteroid_geos[i].vb); }
    wgpuBufferRelease(planet_geo.ib); wgpuBufferRelease(planet_geo.vb);
    wgpuBindGroupRelease(frame_bg); wgpuBindGroupLayoutRelease(bgl1); wgpuBindGroupLayoutRelease(bgl0);
    wgpuBufferRelease(frame_ubo); wgpuSamplerRelease(sampler);
    wgpuTextureViewRelease(moon_view); wgpuTextureViewRelease(planet_view);
    wgpuTextureRelease(moon_tex); wgpuTextureRelease(planet_tex);
    wgpuRenderPipelineRelease(pipeline); wgpuShaderModuleRelease(mod);
    return bt_finish(&bt, "renderBundles", &a, cpu_sum / a.frames, wall_total / a.frames, a.frames * (uint64_t)total, 0);
}
