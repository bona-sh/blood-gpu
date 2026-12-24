/* Port of webgpu-samples/sample/instancedCube (unmodified upstream WGSL). */
#include "../common/bt.h"

#define CUBE_VERTEX_COUNT 36u
#define CUBE_VERTEX_STRIDE (10u * sizeof(float))
#define X_COUNT 4u
#define Y_COUNT 4u
#define NUM_INSTANCES (X_COUNT * Y_COUNT)

static const float kCubeVertices[CUBE_VERTEX_COUNT * 10] = {
    /* float4 position, float4 color, float2 uv */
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
    return (BtMat4){{1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  x, y, z, 1}};
}

static BtMat4 mat4_rotate_axis(float ax, float ay, float az, float angle) {
    float len = sqrtf(ax * ax + ay * ay + az * az);
    if (len < 1e-6f) return (BtMat4){{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
    float x = ax / len, y = ay / len, z = az / len;
    float s = sinf(angle), c = cosf(angle), t = 1.0f - c;
    return (BtMat4){{
        x * x * t + c,     y * x * t + z * s, z * x * t - y * s, 0,
        x * y * t - z * s, y * y * t + c,     z * y * t + x * s, 0,
        x * z * t + y * s, y * z * t - x * s, z * z * t + c,     0,
        0,                 0,                 0,                 1,
    }};
}

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1280, 720, 36, 1);
    Bt bt = bt_open();

    WGPUShaderModule vs = bt_shader_file(&bt, "instancedCube/instanced.vert.wgsl");
    WGPUShaderModule fs = bt_shader_file(&bt, "instancedCube/vertexPositionColor.frag.wgsl");

    WGPUBuffer vertices = bt_buffer(&bt, "cube vertices", sizeof kCubeVertices, WGPUBufferUsage_Vertex, kCubeVertices);

    WGPUVertexAttribute attrs[2] = {
        {.format = WGPUVertexFormat_Float32x4, .offset = 0, .shaderLocation = 0},
        {.format = WGPUVertexFormat_Float32x2, .offset = 8 * sizeof(float), .shaderLocation = 1},
    };
    WGPUVertexBufferLayout vbl = {
        .arrayStride = CUBE_VERTEX_STRIDE,
        .stepMode = WGPUVertexStepMode_Vertex,
        .attributeCount = 2,
        .attributes = attrs,
    };
    WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState frag = {.module = fs, .entryPoint = bt_sv("main"), .targetCount = 1, .targets = &ct};
    WGPUDepthStencilState ds = {
        .format = WGPUTextureFormat_Depth24Plus,
        .depthWriteEnabled = WGPUOptionalBool_True,
        .depthCompare = WGPUCompareFunction_Less,
        .stencilReadMask = 0xFFFFFFFFu,
        .stencilWriteMask = 0xFFFFFFFFu,
    };
    WGPURenderPipelineDescriptor pd = {
        .label = bt_sv("instancedCube"),
        .vertex = {.module = vs, .entryPoint = bt_sv("main"), .bufferCount = 1, .buffers = &vbl},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList, .cullMode = WGPUCullMode_Back},
        .depthStencil = &ds,
        .multisample = {.count = 1, .mask = ~0u},
        .fragment = &frag,
    };
    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(bt.device, &pd);

    WGPUTexture color_tex = bt_texture(&bt, "color", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView color_view = wgpuTextureCreateView(color_tex, NULL);
    WGPUTexture depth_tex = bt_texture(&bt, "depth", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_Depth24Plus, WGPUTextureUsage_RenderAttachment);
    WGPUTextureView depth_view = wgpuTextureCreateView(depth_tex, NULL);

    WGPUBuffer uniform_buf = bt_buffer(&bt, "mvp uniforms", NUM_INSTANCES * sizeof(BtMat4), WGPUBufferUsage_Uniform, NULL);
    WGPUBindGroupLayout bgl = wgpuRenderPipelineGetBindGroupLayout(pipeline, 0);
    WGPUBindGroupEntry bge = {.binding = 0, .buffer = uniform_buf, .size = NUM_INSTANCES * sizeof(BtMat4)};
    WGPUBindGroup bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = bgl, .entryCount = 1, .entries = &bge});

    float aspect = (float)a.width / (float)a.height;
    BtMat4 proj = bt_perspective(2.0f * 3.14159265f / 5.0f, aspect, 1.0f, 100.0f);
    BtMat4 view = mat4_translate(0.0f, 0.0f, -12.0f);

    BtMat4 model_mats[NUM_INSTANCES];
    const float step = 4.0f;
    for (uint32_t x = 0, m = 0; x < X_COUNT; x++) {
        for (uint32_t y = 0; y < Y_COUNT; y++, m++) {
            model_mats[m] = mat4_translate(
                step * ((float)x - (float)X_COUNT * 0.5f + 0.5f),
                step * ((float)y - (float)Y_COUNT * 0.5f + 0.5f),
                0.0f);
        }
    }

    BtMat4 mvp_data[NUM_INSTANCES];
    double cpu_sum = 0.0, t_wall0 = bt_now_ms();
    for (uint32_t f = 0; f < a.frames; f++) {
        double t0 = bt_now_ms();
        float now = (float)(f + 1) * 0.04f;
        for (uint32_t x = 0, i = 0; x < X_COUNT; x++) {
            for (uint32_t y = 0; y < Y_COUNT; y++, i++) {
                BtMat4 rot = mat4_rotate_axis(sinf(((float)x + 0.5f) * now), cosf(((float)y + 0.5f) * now), 0.0f, 1.0f);
                BtMat4 mv = bt_mul(view, bt_mul(model_mats[i], rot));
                mvp_data[i] = bt_mul(proj, mv);
            }
        }
        wgpuQueueWriteBuffer(bt.queue, uniform_buf, 0, mvp_data, sizeof mvp_data);

        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPURenderPassColorAttachment ca = {
            .view = color_view, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
            .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store,
            .clearValue = {0.5, 0.5, 0.5, 1.0},
        };
        WGPURenderPassDepthStencilAttachment da = {
            .view = depth_view,
            .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Store, .depthClearValue = 1.0f,
        };
        WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
            .colorAttachmentCount = 1, .colorAttachments = &ca, .depthStencilAttachment = &da});
        wgpuRenderPassEncoderSetPipeline(rp, pipeline);
        wgpuRenderPassEncoderSetBindGroup(rp, 0, bg, 0, NULL);
        wgpuRenderPassEncoderSetVertexBuffer(rp, 0, vertices, 0, WGPU_WHOLE_SIZE);
        wgpuRenderPassEncoderDraw(rp, CUBE_VERTEX_COUNT, NUM_INSTANCES, 0, 0);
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

    wgpuBindGroupRelease(bg); wgpuBindGroupLayoutRelease(bgl); wgpuBufferRelease(uniform_buf);
    wgpuTextureViewRelease(depth_view); wgpuTextureRelease(depth_tex);
    wgpuTextureViewRelease(color_view); wgpuTextureRelease(color_tex);
    wgpuRenderPipelineRelease(pipeline); wgpuBufferRelease(vertices);
    wgpuShaderModuleRelease(fs); wgpuShaderModuleRelease(vs);
    return bt_finish(&bt, "instancedCube", &a, cpu_sum / a.frames, wall_total / a.frames, a.frames, 0);
}
