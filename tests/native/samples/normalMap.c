/* Port of webgpu-samples/sample/normalMap (unmodified upstream WGSL).
 * Generates deterministic procedural brick/spiral albedo, normal, and height maps. */
#include "../common/bt.h"

#define TEX_SZ 256u
#define PI 3.14159265358979323846f

static BtMat4 mat4_rotate_y(float a) {
    float c = cosf(a), s = sinf(a);
    return (BtMat4){{c, 0, -s, 0,  0, 1, 0, 0,  s, 0, c, 0,  0, 0, 0, 1}};
}

static void transform_point(const BtMat4 *m, const float p[3], float out[3]) {
    float w = m->m[3]*p[0] + m->m[7]*p[1] + m->m[11]*p[2] + m->m[15];
    out[0] = (m->m[0]*p[0] + m->m[4]*p[1] + m->m[8]*p[2] + m->m[12]) / w;
    out[1] = (m->m[1]*p[0] + m->m[5]*p[1] + m->m[9]*p[2] + m->m[13]) / w;
    out[2] = (m->m[2]*p[0] + m->m[6]*p[1] + m->m[10]*p[2] + m->m[14]) / w;
}

/* Analytic relief heightfield (0 = top surface, 1 = deepest cavity, matching normalMap.wgsl depth convention). */
static float sample_depth_field(float u, float v) {
    /* Embossed brick pattern + carved central spiral */
    float bu = u * 4.0f, bv = v * 8.0f;
    int row = (int)floorf(bv);
    float fu = bu + (row & 1 ? 0.5f : 0.0f);
    fu -= floorf(fu);
    float fv = bv - floorf(bv);
    float mu = fminf(fu, 1.0f - fu);
    float mv = fminf(fv, 1.0f - fv);
    float mortar_u = mu < 0.06f ? 1.0f - mu / 0.06f : 0.0f;
    float mortar_v = mv < 0.08f ? 1.0f - mv / 0.08f : 0.0f;
    float d = fmaxf(mortar_u, mortar_v) * 0.65f;

    float dx = u - 0.5f, dy = v - 0.5f;
    float r = sqrtf(dx * dx + dy * dy);
    if (r < 0.36f) {
        float ang = atan2f(dy, dx);
        float sp = 0.5f + 0.5f * sinf(r * 38.0f - ang * 2.0f);
        float blend = 1.0f - r / 0.36f;
        blend = blend * blend * (3.0f - 2.0f * blend);
        d = d * (1.0f - blend) + (0.15f + 0.70f * sp) * blend;
    }
    return d;
}

static void generate_surface_textures(uint8_t *albedo, uint8_t *normal, uint8_t *depth, uint32_t sz) {
    float eps = 1.0f / (float)sz;
    for (uint32_t y = 0; y < sz; y++) {
        for (uint32_t x = 0; x < sz; x++) {
            float u = ((float)x + 0.5f) / (float)sz;
            float v = ((float)y + 0.5f) / (float)sz;
            float d = sample_depth_field(u, v);
            float hL = 1.0f - sample_depth_field(u - eps, v);
            float hR = 1.0f - sample_depth_field(u + eps, v);
            float hD = 1.0f - sample_depth_field(u, v - eps);
            float hU = 1.0f - sample_depth_field(u, v + eps);
            float strength = 0.08f;
            float nx = (hL - hR) / (2.0f * eps) * strength;
            float ny = (hD - hU) / (2.0f * eps) * strength;
            float nz = 1.0f;
            float inv = 1.0f / sqrtf(nx * nx + ny * ny + nz * nz);
            nx *= inv; ny *= inv; nz *= inv;

            /* Warm terracotta brick + stone mortar albedo */
            float grain = 0.08f * sinf(u * 90.0f + sinf(v * 30.0f) * 3.0f);
            float ar = (0.76f + grain) * (1.0f - 0.55f * d) + 0.35f * d;
            float ag = (0.34f + grain * 0.5f) * (1.0f - 0.45f * d) + 0.33f * d;
            float ab = (0.22f + grain * 0.3f) * (1.0f - 0.35f * d) + 0.30f * d;

            size_t i = ((size_t)y * sz + x) * 4;
            albedo[i + 0] = (uint8_t)(fminf(fmaxf(ar, 0.0f), 1.0f) * 255.0f);
            albedo[i + 1] = (uint8_t)(fminf(fmaxf(ag, 0.0f), 1.0f) * 255.0f);
            albedo[i + 2] = (uint8_t)(fminf(fmaxf(ab, 0.0f), 1.0f) * 255.0f);
            albedo[i + 3] = 255;

            normal[i + 0] = (uint8_t)((nx * 0.5f + 0.5f) * 255.0f);
            normal[i + 1] = (uint8_t)((ny * 0.5f + 0.5f) * 255.0f);
            normal[i + 2] = (uint8_t)((nz * 0.5f + 0.5f) * 255.0f);
            normal[i + 3] = 255;

            uint8_t dv = (uint8_t)(fminf(fmaxf(d, 0.0f), 1.0f) * 255.0f);
            depth[i + 0] = dv; depth[i + 1] = dv; depth[i + 2] = dv; depth[i + 3] = 255;
        }
    }
}

static WGPUTexture upload_rgba8(Bt *bt, const char *label, const uint8_t *px, uint32_t sz) {
    WGPUTexture t = bt_texture(bt, label, sz, sz, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm,
        WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst);
    WGPUTexelCopyTextureInfo dst = {.texture = t, .aspect = WGPUTextureAspect_All};
    WGPUTexelCopyBufferLayout src = {.bytesPerRow = sz * 4, .rowsPerImage = sz};
    wgpuQueueWriteTexture(bt->queue, &dst, px, (size_t)sz * sz * 4, &src, &(WGPUExtent3D){sz, sz, 1});
    return t;
}

static void build_box_with_tangents(float verts[24 * 14], uint16_t indices[36]) {
    /* Exact layout from meshes/box.ts: pos3, normal3, uv2, tangent3, bitangent3 */
    static const float dirs[6][3] = {
        { 1, 0, 0}, {-1, 0, 0}, {0,  1, 0}, {0, -1, 0}, {0, 0,  1}, {0, 0, -1},
    };
    static const int faces[6][3] = {
        /* tangent, bitangent, normal */
        {5, 2, 0}, {4, 2, 1}, {0, 5, 2}, {0, 4, 3}, {0, 2, 4}, {1, 2, 5},
    };
    int vo = 0, io = 0;
    for (int f = 0; f < 6; f++) {
        const float *t = dirs[faces[f][0]];
        const float *b = dirs[faces[f][1]];
        const float *n = dirs[faces[f][2]];
        for (int u = 0; u < 2; u++) {
            for (int v = 0; v < 2; v++) {
                float su = u == 0 ? -0.5f : 0.5f;
                float sv = v == 0 ? -0.5f : 0.5f;
                for (int k = 0; k < 3; k++) verts[vo++] = 0.5f * n[k] + su * t[k] + sv * b[k];
                for (int k = 0; k < 3; k++) verts[vo++] = n[k];
                verts[vo++] = (float)u;
                verts[vo++] = (float)v;
                for (int k = 0; k < 3; k++) verts[vo++] = t[k];
                for (int k = 0; k < 3; k++) verts[vo++] = b[k];
            }
        }
        uint16_t base = (uint16_t)(f * 4);
        indices[io++] = base + 0; indices[io++] = base + 2; indices[io++] = base + 1;
        indices[io++] = base + 2; indices[io++] = base + 3; indices[io++] = base + 1;
    }
}

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1280, 720, 36, 1);
    Bt bt = bt_open();

    float box_v[24 * 14];
    uint16_t box_i[36];
    build_box_with_tangents(box_v, box_i);
    WGPUBuffer vbuf = bt_buffer(&bt, "box vb", sizeof box_v, WGPUBufferUsage_Vertex, box_v);
    WGPUBuffer ibuf = bt_buffer(&bt, "box ib", sizeof box_i, WGPUBufferUsage_Index, box_i);

    WGPUShaderModule mod = bt_shader_file(&bt, "normalMap/normalMap.wgsl");

    WGPUBindGroupLayoutEntry frame_entries[2] = {
        {.binding = 0, .visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment,
         .buffer = {.type = WGPUBufferBindingType_Uniform}},
        {.binding = 1, .visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment,
         .buffer = {.type = WGPUBufferBindingType_Uniform}},
    };
    WGPUBindGroupLayout frame_bgl = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){
        .entryCount = 2, .entries = frame_entries});

    WGPUBindGroupLayoutEntry surf_entries[4] = {
        {.binding = 0, .visibility = WGPUShaderStage_Fragment, .sampler = {.type = WGPUSamplerBindingType_Filtering}},
        {.binding = 1, .visibility = WGPUShaderStage_Fragment,
         .texture = {.sampleType = WGPUTextureSampleType_Float, .viewDimension = WGPUTextureViewDimension_2D}},
        {.binding = 2, .visibility = WGPUShaderStage_Fragment,
         .texture = {.sampleType = WGPUTextureSampleType_Float, .viewDimension = WGPUTextureViewDimension_2D}},
        {.binding = 3, .visibility = WGPUShaderStage_Fragment,
         .texture = {.sampleType = WGPUTextureSampleType_Float, .viewDimension = WGPUTextureViewDimension_2D}},
    };
    WGPUBindGroupLayout surf_bgl = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){
        .entryCount = 4, .entries = surf_entries});

    WGPUBindGroupLayout bgls[2] = {frame_bgl, surf_bgl};
    WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){
        .bindGroupLayoutCount = 2, .bindGroupLayouts = bgls});

    WGPUVertexAttribute attrs[5] = {
        {.format = WGPUVertexFormat_Float32x3, .offset = 0, .shaderLocation = 0},
        {.format = WGPUVertexFormat_Float32x3, .offset = 3 * sizeof(float), .shaderLocation = 1},
        {.format = WGPUVertexFormat_Float32x2, .offset = 6 * sizeof(float), .shaderLocation = 2},
        {.format = WGPUVertexFormat_Float32x3, .offset = 8 * sizeof(float), .shaderLocation = 3},
        {.format = WGPUVertexFormat_Float32x3, .offset = 11 * sizeof(float), .shaderLocation = 4},
    };
    WGPUVertexBufferLayout vbl = {
        .arrayStride = 14 * sizeof(float), .stepMode = WGPUVertexStepMode_Vertex,
        .attributeCount = 5, .attributes = attrs,
    };
    WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState frag = {.module = mod, .entryPoint = bt_sv("fragmentMain"), .targetCount = 1, .targets = &ct};
    WGPUDepthStencilState ds = {
        .format = WGPUTextureFormat_Depth24Plus,
        .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Less,
        .stencilReadMask = 0xFFFFFFFFu, .stencilWriteMask = 0xFFFFFFFFu,
    };
    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("normalMap"), .layout = pl,
        .vertex = {.module = mod, .entryPoint = bt_sv("vertexMain"), .bufferCount = 1, .buffers = &vbl},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList, .cullMode = WGPUCullMode_Back},
        .depthStencil = &ds, .multisample = {.count = 1, .mask = ~0u}, .fragment = &frag,
    });

    uint8_t *albedo_px = malloc((size_t)TEX_SZ * TEX_SZ * 4);
    uint8_t *normal_px = malloc((size_t)TEX_SZ * TEX_SZ * 4);
    uint8_t *depth_px  = malloc((size_t)TEX_SZ * TEX_SZ * 4);
    generate_surface_textures(albedo_px, normal_px, depth_px, TEX_SZ);
    WGPUTexture albedo_tex = upload_rgba8(&bt, "albedo", albedo_px, TEX_SZ);
    WGPUTexture normal_tex = upload_rgba8(&bt, "normal", normal_px, TEX_SZ);
    WGPUTexture depth_map  = upload_rgba8(&bt, "height", depth_px, TEX_SZ);
    free(albedo_px); free(normal_px); free(depth_px);

    WGPUTextureView albedo_view = wgpuTextureCreateView(albedo_tex, NULL);
    WGPUTextureView normal_view = wgpuTextureCreateView(normal_tex, NULL);
    WGPUTextureView height_view = wgpuTextureCreateView(depth_map, NULL);
    WGPUSampler sampler = wgpuDeviceCreateSampler(bt.device, &(WGPUSamplerDescriptor){
        .addressModeU = WGPUAddressMode_Repeat, .addressModeV = WGPUAddressMode_Repeat,
        .magFilter = WGPUFilterMode_Linear, .minFilter = WGPUFilterMode_Linear,
        .lodMaxClamp = 32.0f, .maxAnisotropy = 1,
    });

    WGPUBuffer space_ubo = bt_buffer(&bt, "space", 256, WGPUBufferUsage_Uniform, NULL);
    WGPUBuffer info_ubo = bt_buffer(&bt, "mapInfo", 32, WGPUBufferUsage_Uniform, NULL);

    WGPUBindGroupEntry f_entries[2] = {
        {.binding = 0, .buffer = space_ubo, .size = 256},
        {.binding = 1, .buffer = info_ubo, .size = 32},
    };
    WGPUBindGroup frame_bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = frame_bgl, .entryCount = 2, .entries = f_entries});

    WGPUBindGroupEntry s_entries[4] = {
        {.binding = 0, .sampler = sampler},
        {.binding = 1, .textureView = albedo_view},
        {.binding = 2, .textureView = normal_view},
        {.binding = 3, .textureView = height_view},
    };
    WGPUBindGroup surf_bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = surf_bgl, .entryCount = 4, .entries = s_entries});

    WGPUTexture color_tex = bt_texture(&bt, "color", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView color_view = wgpuTextureCreateView(color_tex, NULL);
    WGPUTexture depth_tex = bt_texture(&bt, "depth", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_Depth24Plus, WGPUTextureUsage_RenderAttachment);
    WGPUTextureView depth_view = wgpuTextureCreateView(depth_tex, NULL);

    float aspect = (float)a.width / (float)a.height;
    BtMat4 proj = bt_perspective(2.0f * PI / 5.0f, aspect, 0.1f, 10.0f);
    const float cam_pos[3] = {0.0f, 0.8f, -1.4f}, origin[3] = {0, 0, 0}, up[3] = {0, 1, 0};
    BtMat4 view = bt_look_at(cam_pos, origin, up);
    const float light_ws[3] = {1.7f, 0.7f, -1.9f};
    float light_vs[3];
    transform_point(&view, light_ws, light_vs);

    struct { float lx, ly, lz; uint32_t mode; float intensity, depth_scale, depth_layers, pad; } map_info = {
        light_vs[0], light_vs[1], light_vs[2], 5u, /* modeSteepParallax (exercises dpdx/dpdy/textureSampleGrad + normal lighting) */
        5.0f, 0.05f, 16.0f, 0.0f,
    };
    wgpuQueueWriteBuffer(bt.queue, info_ubo, 0, &map_info, sizeof map_info);

    double cpu_sum = 0.0, t_wall0 = bt_now_ms();
    for (uint32_t f = 0; f < a.frames; f++) {
        double t0 = bt_now_ms();
        float now = (float)(f + 1) * 0.04f;
        BtMat4 model = mat4_rotate_y(now * -0.5f);
        BtMat4 wv = bt_mul(view, model);
        BtMat4 wvp = bt_mul(proj, wv);
        BtMat4 mats[2] = {wvp, wv};
        wgpuQueueWriteBuffer(bt.queue, space_ubo, 0, mats, sizeof mats);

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
        wgpuRenderPassEncoderSetPipeline(rp, pipeline);
        wgpuRenderPassEncoderSetBindGroup(rp, 0, frame_bg, 0, NULL);
        wgpuRenderPassEncoderSetBindGroup(rp, 1, surf_bg, 0, NULL);
        wgpuRenderPassEncoderSetVertexBuffer(rp, 0, vbuf, 0, WGPU_WHOLE_SIZE);
        wgpuRenderPassEncoderSetIndexBuffer(rp, ibuf, WGPUIndexFormat_Uint16, 0, WGPU_WHOLE_SIZE);
        wgpuRenderPassEncoderDrawIndexed(rp, 36, 1, 0, 0, 0);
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
    wgpuBindGroupRelease(surf_bg); wgpuBindGroupRelease(frame_bg);
    wgpuBufferRelease(info_ubo); wgpuBufferRelease(space_ubo);
    wgpuSamplerRelease(sampler);
    wgpuTextureViewRelease(height_view); wgpuTextureViewRelease(normal_view); wgpuTextureViewRelease(albedo_view);
    wgpuTextureRelease(depth_map); wgpuTextureRelease(normal_tex); wgpuTextureRelease(albedo_tex);
    wgpuRenderPipelineRelease(pipeline); wgpuPipelineLayoutRelease(pl);
    wgpuBindGroupLayoutRelease(surf_bgl); wgpuBindGroupLayoutRelease(frame_bgl);
    wgpuShaderModuleRelease(mod); wgpuBufferRelease(ibuf); wgpuBufferRelease(vbuf);
    return bt_finish(&bt, "normalMap", &a, cpu_sum / a.frames, wall_total / a.frames, a.frames, 0);
}
