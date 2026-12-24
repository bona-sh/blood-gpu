/* Port of webgpu-samples/sample/fractalCube (unmodified upstream WGSL).
 * Copies each rendered frame back to a texture sampled on the rotating cube in the next frame. */
#include "../common/bt.h"

#define CUBE_VERTEX_COUNT 36u
#define CUBE_VERTEX_STRIDE (10u * sizeof(float))
#define PI 3.14159265358979323846f

static const float kCubeVertices[CUBE_VERTEX_COUNT * 10] = {
     1, -1,  1, 1,   1, 0, 1, 1,  0, 1,
    -1, -1,  1, 1,   0, 0, 1, 1,  1, 1,
    -1, -1, -1, 1,   0, 0, 0, 1,  1, 0,
     1, -1, -1, 1,   1, 0, 0, 1,  0, 0,
     1, -1,  1, 1,   1, 0, 1, 1,  0, 1,
    -1, -1, -1, 1,   0, 0, 0, 1,  1, 0,

     1,  1,  1, 1,   1, 1, 1, 1,  0, 1,
     1, -1,  1, 1,   1, 0, 1, 1,  1, 1,
     1, -1, -1, 1,   1, 0, 0, 1,  1, 0,
     1,  1, -1, 1,   1, 1, 0, 1,  0, 0,
     1,  1,  1, 1,   1, 1, 1, 1,  0, 1,
     1, -1, -1, 1,   1, 0, 0, 1,  1, 0,

    -1,  1,  1, 1,   0, 1, 1, 1,  0, 1,
     1,  1,  1, 1,   1, 1, 1, 1,  1, 1,
     1,  1, -1, 1,   1, 1, 0, 1,  1, 0,
    -1,  1, -1, 1,   0, 1, 0, 1,  0, 0,
    -1,  1,  1, 1,   0, 1, 1, 1,  0, 1,
     1,  1, -1, 1,   1, 1, 0, 1,  1, 0,

    -1, -1,  1, 1,   0, 0, 1, 1,  0, 1,
    -1,  1,  1, 1,   0, 1, 1, 1,  1, 1,
    -1,  1, -1, 1,   0, 1, 0, 1,  1, 0,
    -1, -1, -1, 1,   0, 0, 0, 1,  0, 0,
    -1, -1,  1, 1,   0, 0, 1, 1,  0, 1,
    -1,  1, -1, 1,   0, 1, 0, 1,  1, 0,

     1,  1,  1, 1,   1, 1, 1, 1,  0, 1,
    -1,  1,  1, 1,   0, 1, 1, 1,  1, 1,
    -1, -1,  1, 1,   0, 0, 1, 1,  1, 0,
    -1, -1,  1, 1,   0, 0, 1, 1,  1, 0,
     1, -1,  1, 1,   1, 0, 1, 1,  0, 0,
     1,  1,  1, 1,   1, 1, 1, 1,  0, 1,

     1, -1, -1, 1,   1, 0, 0, 1,  0, 1,
    -1, -1, -1, 1,   0, 0, 0, 1,  1, 1,
    -1,  1, -1, 1,   0, 1, 0, 1,  1, 0,
     1,  1, -1, 1,   1, 1, 0, 1,  0, 0,
     1, -1, -1, 1,   1, 0, 0, 1,  0, 1,
    -1,  1, -1, 1,   0, 1, 0, 1,  1, 0,
};

static BtMat4 mat4_translate(float x, float y, float z) {
    return (BtMat4){{1,0,0,0, 0,1,0,0, 0,0,1,0, x,y,z,1}};
}
static BtMat4 mat4_rotate_axis(float ax, float ay, float az, float angle) {
    float len = sqrtf(ax * ax + ay * ay + az * az);
    if (len < 1e-6f) return (BtMat4){{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
    float x = ax / len, y = ay / len, z = az / len;
    float s = sinf(angle), c = cosf(angle), t = 1.0f - c;
    return (BtMat4){{
        x*x*t + c,   y*x*t + z*s, z*x*t - y*s, 0,
        x*y*t - z*s, y*y*t + c,   z*y*t + x*s, 0,
        x*z*t + y*s, y*z*t - x*s, z*z*t + c,   0,
        0,           0,           0,           1,
    }};
}

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1280, 720, 36, 1);
    Bt bt = bt_open();

    WGPUShaderModule vs = bt_shader_file(&bt, "fractalCube/basic.vert.wgsl");
    WGPUShaderModule fs = bt_shader_file(&bt, "fractalCube/sampleSelf.frag.wgsl");

    WGPUBuffer vbuf = bt_buffer(&bt, "cube vb", sizeof kCubeVertices, WGPUBufferUsage_Vertex, kCubeVertices);

    WGPUVertexAttribute attrs[2] = {
        {.format = WGPUVertexFormat_Float32x4, .offset = 0, .shaderLocation = 0},
        {.format = WGPUVertexFormat_Float32x2, .offset = 8 * sizeof(float), .shaderLocation = 1},
    };
    WGPUVertexBufferLayout vbl = {
        .arrayStride = CUBE_VERTEX_STRIDE, .stepMode = WGPUVertexStepMode_Vertex,
        .attributeCount = 2, .attributes = attrs,
    };
    WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState frag = {.module = fs, .entryPoint = bt_sv("main"), .targetCount = 1, .targets = &ct};
    WGPUDepthStencilState ds = {
        .format = WGPUTextureFormat_Depth24Plus,
        .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Less,
        .stencilReadMask = 0xFFFFFFFFu, .stencilWriteMask = 0xFFFFFFFFu,
    };
    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("fractalCube"),
        .vertex = {.module = vs, .entryPoint = bt_sv("main"), .bufferCount = 1, .buffers = &vbl},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList, .cullMode = WGPUCullMode_Back},
        .depthStencil = &ds, .multisample = {.count = 1, .mask = ~0u}, .fragment = &frag,
    });

    WGPUTexture color_tex = bt_texture(&bt, "color", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView color_view = wgpuTextureCreateView(color_tex, NULL);
    WGPUTexture depth_tex = bt_texture(&bt, "depth", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_Depth24Plus, WGPUTextureUsage_RenderAttachment);
    WGPUTextureView depth_view = wgpuTextureCreateView(depth_tex, NULL);

    /* Initialize feedback texture to mid-gray (0.5) so frame 0 starts cleanly with vertex colors */
    WGPUTexture feedback_tex = bt_texture(&bt, "feedback", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst);
    uint8_t *gray = malloc((size_t)a.width * a.height * 4);
    for (size_t i = 0; i < (size_t)a.width * a.height; i++) {
        gray[i * 4 + 0] = 128; gray[i * 4 + 1] = 128; gray[i * 4 + 2] = 128; gray[i * 4 + 3] = 255;
    }
    WGPUTexelCopyTextureInfo fb_dst = {.texture = feedback_tex, .aspect = WGPUTextureAspect_All};
    WGPUTexelCopyBufferLayout fb_src = {.bytesPerRow = a.width * 4, .rowsPerImage = a.height};
    wgpuQueueWriteTexture(bt.queue, &fb_dst, gray, (size_t)a.width * a.height * 4, &fb_src, &(WGPUExtent3D){a.width, a.height, 1});
    free(gray);
    WGPUTextureView feedback_view = wgpuTextureCreateView(feedback_tex, NULL);

    WGPUSampler sampler = wgpuDeviceCreateSampler(bt.device, &(WGPUSamplerDescriptor){
        .magFilter = WGPUFilterMode_Linear, .minFilter = WGPUFilterMode_Linear,
        .lodMaxClamp = 32.0f, .maxAnisotropy = 1,
    });
    WGPUBuffer ubo = bt_buffer(&bt, "mvp", sizeof(BtMat4), WGPUBufferUsage_Uniform, NULL);
    WGPUBindGroupLayout bgl = wgpuRenderPipelineGetBindGroupLayout(pipeline, 0);
    WGPUBindGroupEntry entries[3] = {
        {.binding = 0, .buffer = ubo, .size = sizeof(BtMat4)},
        {.binding = 1, .sampler = sampler},
        {.binding = 2, .textureView = feedback_view},
    };
    WGPUBindGroup bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = bgl, .entryCount = 3, .entries = entries});

    float aspect = (float)a.width / (float)a.height;
    BtMat4 proj = bt_perspective(2.0f * PI / 5.0f, aspect, 1.0f, 100.0f);

    double cpu_sum = 0.0, t_wall0 = bt_now_ms();
    for (uint32_t f = 0; f < a.frames; f++) {
        double t0 = bt_now_ms();
        float now = (float)(f + 1) * 0.06f;
        BtMat4 view = bt_mul(mat4_translate(0, 0, -4.0f), mat4_rotate_axis(sinf(now), cosf(now), 0.0f, 1.0f));
        BtMat4 mvp = bt_mul(proj, view);
        wgpuQueueWriteBuffer(bt.queue, ubo, 0, &mvp, sizeof mvp);

        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPURenderPassColorAttachment ca = {
            .view = color_view, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
            .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0.5, 0.5, 0.5, 1.0},
        };
        WGPURenderPassDepthStencilAttachment da = {
            .view = depth_view, .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Store, .depthClearValue = 1.0f,
        };
        WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
            .colorAttachmentCount = 1, .colorAttachments = &ca, .depthStencilAttachment = &da});
        wgpuRenderPassEncoderSetPipeline(rp, pipeline);
        wgpuRenderPassEncoderSetBindGroup(rp, 0, bg, 0, NULL);
        wgpuRenderPassEncoderSetVertexBuffer(rp, 0, vbuf, 0, WGPU_WHOLE_SIZE);
        wgpuRenderPassEncoderDraw(rp, CUBE_VERTEX_COUNT, 1, 0, 0);
        wgpuRenderPassEncoderEnd(rp);
        wgpuRenderPassEncoderRelease(rp);

        WGPUTexelCopyTextureInfo copy_src = {.texture = color_tex, .aspect = WGPUTextureAspect_All};
        WGPUTexelCopyTextureInfo copy_dst = {.texture = feedback_tex, .aspect = WGPUTextureAspect_All};
        wgpuCommandEncoderCopyTextureToTexture(enc, &copy_src, &copy_dst, &(WGPUExtent3D){a.width, a.height, 1});
        bt_submit(&bt, enc);
        cpu_sum += bt_now_ms() - t0;
    }
    bt_wait(&bt);
    double wall_total = bt_now_ms() - t_wall0;

    void *px = bt_read_texture(&bt, color_tex, a.width, a.height, 4);
    bt_save_rgba8(&a, px, a.width, a.height);
    free(px);

    wgpuBindGroupRelease(bg); wgpuBindGroupLayoutRelease(bgl); wgpuBufferRelease(ubo);
    wgpuSamplerRelease(sampler); wgpuTextureViewRelease(feedback_view); wgpuTextureRelease(feedback_tex);
    wgpuTextureViewRelease(depth_view); wgpuTextureRelease(depth_tex);
    wgpuTextureViewRelease(color_view); wgpuTextureRelease(color_tex);
    wgpuRenderPipelineRelease(pipeline); wgpuBufferRelease(vbuf);
    wgpuShaderModuleRelease(fs); wgpuShaderModuleRelease(vs);
    return bt_finish(&bt, "fractalCube", &a, cpu_sum / a.frames, wall_total / a.frames, a.frames, 0);
}
