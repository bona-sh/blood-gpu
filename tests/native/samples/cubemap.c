/* Port of webgpu-samples/sample/cubemap (unmodified upstream WGSL).
 * Generates a deterministic procedural 6-face sky/mountain/sun/horizon cubemap texture. */
#include "../common/bt.h"

#define FACE_SZ 256u
#define PI 3.14159265358979323846f

static BtMat4 mat4_rotate_x(float a) {
    float c = cosf(a), s = sinf(a);
    return (BtMat4){{1,0,0,0, 0,c,s,0, 0,-s,c,0, 0,0,0,1}};
}
static BtMat4 mat4_rotate_y(float a) {
    float c = cosf(a), s = sinf(a);
    return (BtMat4){{c,0,-s,0, 0,1,0,0, s,0,c,0, 0,0,0,1}};
}

static void face_dir(int face, float u, float v, float d[3]) {
    /* Standard WebGPU cubemap face basis for [+X, -X, +Y, -Y, +Z, -Z] */
    switch (face) {
        case 0: d[0] =  1; d[1] = -v; d[2] = -u; break;
        case 1: d[0] = -1; d[1] = -v; d[2] =  u; break;
        case 2: d[0] =  u; d[1] =  1; d[2] =  v; break;
        case 3: d[0] =  u; d[1] = -1; d[2] = -v; break;
        case 4: d[0] =  u; d[1] = -v; d[2] =  1; break;
        default: d[0] = -u; d[1] = -v; d[2] = -1; break;
    }
    float inv = 1.0f / sqrtf(d[0]*d[0] + d[1]*d[1] + d[2]*d[2]);
    d[0] *= inv; d[1] *= inv; d[2] *= inv;
}

static void eval_sky(const float d[3], uint8_t out[4]) {
    float az = atan2f(d[2], d[0]);
    float el = d[1];
    float r, g, b;
    /* Mountain silhouette along horizon */
    float mtn = 0.08f + 0.06f * sinf(az * 3.0f) + 0.04f * cosf(az * 7.0f + 1.2f) + 0.02f * sinf(az * 15.0f);
    if (el > mtn) {
        /* Sky gradient + sun glow + procedural clouds */
        float t = fminf(fmaxf((el - mtn) / (1.0f - mtn), 0.0f), 1.0f);
        r = 0.78f * (1.0f - t) + 0.10f * t;
        g = 0.86f * (1.0f - t) + 0.32f * t;
        b = 0.96f * (1.0f - t) + 0.78f * t;
        float sun[3] = {0.55f, 0.42f, -0.72f};
        float sl = sqrtf(sun[0]*sun[0] + sun[1]*sun[1] + sun[2]*sun[2]);
        float sd = (d[0]*sun[0] + d[1]*sun[1] + d[2]*sun[2]) / sl;
        if (sd > 0.0f) {
            float glow = powf(sd, 14.0f) * 0.65f + powf(sd, 180.0f) * 1.2f;
            r += glow * 1.0f; g += glow * 0.85f; b += glow * 0.55f;
        }
        float cloud = 0.5f + 0.5f * sinf(d[0] * 11.0f + sinf(d[2] * 9.0f)) * cosf(d[2] * 13.0f - d[0] * 5.0f);
        if (cloud > 0.65f && el > 0.15f) {
            float cf = (cloud - 0.65f) / 0.35f * 0.55f * (1.0f - el * 0.4f);
            r = r * (1.0f - cf) + 0.98f * cf;
            g = g * (1.0f - cf) + 0.97f * cf;
            b = b * (1.0f - cf) + 0.95f * cf;
        }
    } else if (el > 0.0f) {
        /* Distant snow-capped mountain range */
        float h = el / fmaxf(mtn, 0.001f);
        float ridge = 0.5f + 0.5f * sinf(az * 23.0f + el * 40.0f);
        r = 0.24f + 0.45f * h * h + 0.08f * ridge;
        g = 0.30f + 0.44f * h * h + 0.07f * ridge;
        b = 0.38f + 0.42f * h * h + 0.06f * ridge;
    } else {
        /* Ground/water reflection plane with subtle radial wave ripples */
        float t = fminf(fmaxf(-el, 0.0f), 1.0f);
        float wave = 0.06f * sinf(az * 18.0f + 6.0f / (t + 0.08f));
        r = 0.10f + 0.28f * (1.0f - t) + wave;
        g = 0.24f + 0.30f * (1.0f - t) + wave;
        b = 0.36f + 0.34f * (1.0f - t) + wave;
    }
    out[0] = (uint8_t)(fminf(fmaxf(r, 0.0f), 1.0f) * 255.0f);
    out[1] = (uint8_t)(fminf(fmaxf(g, 0.0f), 1.0f) * 255.0f);
    out[2] = (uint8_t)(fminf(fmaxf(b, 0.0f), 1.0f) * 255.0f);
    out[3] = 255;
}

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1280, 720, 36, 1);
    Bt bt = bt_open();

    WGPUShaderModule mod = bt_shader_file(&bt, "cubemap/sampleCubemap.wgsl");

    WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState frag = {.module = mod, .entryPoint = bt_sv("mainFS"), .targetCount = 1, .targets = &ct};
    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("cubemap"),
        .vertex = {.module = mod, .entryPoint = bt_sv("mainVS")},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
        .multisample = {.count = 1, .mask = ~0u},
        .fragment = &frag,
    });

    WGPUTexture cube_tex = bt_texture(&bt, "cubemap", FACE_SZ, FACE_SZ, 6, 1, 1,
        WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst);
    uint8_t *face_px = malloc((size_t)FACE_SZ * FACE_SZ * 4);
    for (uint32_t face = 0; face < 6; face++) {
        for (uint32_t y = 0; y < FACE_SZ; y++) {
            float v = ((float)y + 0.5f) / (float)FACE_SZ * 2.0f - 1.0f;
            for (uint32_t x = 0; x < FACE_SZ; x++) {
                float u = ((float)x + 0.5f) / (float)FACE_SZ * 2.0f - 1.0f;
                float d[3];
                face_dir((int)face, u, v, d);
                eval_sky(d, face_px + ((size_t)y * FACE_SZ + x) * 4);
            }
        }
        WGPUTexelCopyTextureInfo dst = {.texture = cube_tex, .origin = {0, 0, face}, .aspect = WGPUTextureAspect_All};
        WGPUTexelCopyBufferLayout src = {.bytesPerRow = FACE_SZ * 4, .rowsPerImage = FACE_SZ};
        wgpuQueueWriteTexture(bt.queue, &dst, face_px, (size_t)FACE_SZ * FACE_SZ * 4, &src, &(WGPUExtent3D){FACE_SZ, FACE_SZ, 1});
    }
    free(face_px);

    WGPUTextureView cube_view = wgpuTextureCreateView(cube_tex, &(WGPUTextureViewDescriptor){
        .format = WGPUTextureFormat_RGBA8Unorm,
        .dimension = WGPUTextureViewDimension_Cube,
        .baseMipLevel = 0, .mipLevelCount = 1,
        .baseArrayLayer = 0, .arrayLayerCount = 6,
        .aspect = WGPUTextureAspect_All,
    });
    WGPUSampler sampler = wgpuDeviceCreateSampler(bt.device, &(WGPUSamplerDescriptor){
        .magFilter = WGPUFilterMode_Linear, .minFilter = WGPUFilterMode_Linear,
        .lodMaxClamp = 32.0f, .maxAnisotropy = 1,
    });
    WGPUBuffer ubo = bt_buffer(&bt, "invVP", sizeof(BtMat4), WGPUBufferUsage_Uniform, NULL);
    WGPUBindGroupLayout bgl = wgpuRenderPipelineGetBindGroupLayout(pipeline, 0);
    WGPUBindGroupEntry entries[3] = {
        {.binding = 0, .buffer = ubo, .size = sizeof(BtMat4)},
        {.binding = 1, .sampler = sampler},
        {.binding = 2, .textureView = cube_view},
    };
    WGPUBindGroup bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = bgl, .entryCount = 3, .entries = entries});

    WGPUTexture color_tex = bt_texture(&bt, "color", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView color_view = wgpuTextureCreateView(color_tex, NULL);

    float aspect = (float)a.width / (float)a.height;
    BtMat4 proj = bt_perspective(2.0f * PI / 5.0f, aspect, 1.0f, 3000.0f);

    double cpu_sum = 0.0, t_wall0 = bt_now_ms();
    for (uint32_t f = 0; f < a.frames; f++) {
        double t0 = bt_now_ms();
        float now = (float)(f + 1) * 0.12f;
        BtMat4 view = bt_mul(mat4_rotate_x((PI / 10.0f) * sinf(now)), mat4_rotate_y(now * 0.2f));
        BtMat4 inv_vp = bt_inverse(bt_mul(proj, view));
        wgpuQueueWriteBuffer(bt.queue, ubo, 0, &inv_vp, sizeof inv_vp);

        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPURenderPassColorAttachment ca = {
            .view = color_view, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
            .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0, 0, 0, 1},
        };
        WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
            .colorAttachmentCount = 1, .colorAttachments = &ca});
        wgpuRenderPassEncoderSetPipeline(rp, pipeline);
        wgpuRenderPassEncoderSetBindGroup(rp, 0, bg, 0, NULL);
        wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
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
    wgpuBindGroupRelease(bg); wgpuBindGroupLayoutRelease(bgl); wgpuBufferRelease(ubo);
    wgpuSamplerRelease(sampler); wgpuTextureViewRelease(cube_view); wgpuTextureRelease(cube_tex);
    wgpuRenderPipelineRelease(pipeline); wgpuShaderModuleRelease(mod);
    return bt_finish(&bt, "cubemap", &a, cpu_sum / a.frames, wall_total / a.frames, a.frames, 0);
}
