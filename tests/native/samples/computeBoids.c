/* Port of webgpu-samples/sample/computeBoids (unmodified upstream WGSL). */
#include "../common/bt.h"

#define NUM_PARTICLES 1536u /* multiple of workgroup_size 64 (upstream: 1500) */

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1280, 720, 48, 1);
    Bt bt = bt_open();

    WGPUShaderModule sprite_mod = bt_shader_file(&bt, "computeBoids/sprite.wgsl");
    WGPUShaderModule update_mod = bt_shader_file(&bt, "computeBoids/updateSprites.wgsl");

    WGPUVertexAttribute inst_attrs[2] = {
        {.format = WGPUVertexFormat_Float32x2, .offset = 0, .shaderLocation = 0},
        {.format = WGPUVertexFormat_Float32x2, .offset = 2 * sizeof(float), .shaderLocation = 1},
    };
    WGPUVertexAttribute vert_attr = {.format = WGPUVertexFormat_Float32x2, .offset = 0, .shaderLocation = 2};
    WGPUVertexBufferLayout vbls[2] = {
        {.arrayStride = 4 * sizeof(float), .stepMode = WGPUVertexStepMode_Instance, .attributeCount = 2, .attributes = inst_attrs},
        {.arrayStride = 2 * sizeof(float), .stepMode = WGPUVertexStepMode_Vertex, .attributeCount = 1, .attributes = &vert_attr},
    };
    WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState frag = {.module = sprite_mod, .entryPoint = bt_sv("frag_main"), .targetCount = 1, .targets = &ct};
    WGPURenderPipeline render_pipe = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .label = bt_sv("boids render"),
        .vertex = {.module = sprite_mod, .entryPoint = bt_sv("vert_main"), .bufferCount = 2, .buffers = vbls},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
        .multisample = {.count = 1, .mask = ~0u},
        .fragment = &frag,
    });
    WGPUComputePipeline compute_pipe = bt_compute(&bt, "boids compute", update_mod, "main", NULL);

    static const float kTri[6] = {-0.01f, -0.02f, 0.01f, -0.02f, 0.0f, 0.02f};
    WGPUBuffer sprite_vb = bt_buffer(&bt, "sprite vb", sizeof kTri, WGPUBufferUsage_Vertex, kTri);

    static const float kSimParams[7] = {0.04f, 0.1f, 0.025f, 0.025f, 0.02f, 0.05f, 0.005f};
    WGPUBuffer sim_ubo = bt_buffer(&bt, "sim params", sizeof kSimParams, WGPUBufferUsage_Uniform, kSimParams);

    float *init_data = malloc(NUM_PARTICLES * 4 * sizeof(float));
    uint32_t rng = 0xCAFEBABEu;
    for (uint32_t i = 0; i < NUM_PARTICLES; i++) {
        init_data[4 * i + 0] = 2.0f * (bt_randf(&rng) - 0.5f);
        init_data[4 * i + 1] = 2.0f * (bt_randf(&rng) - 0.5f);
        init_data[4 * i + 2] = 2.0f * (bt_randf(&rng) - 0.5f) * 0.1f;
        init_data[4 * i + 3] = 2.0f * (bt_randf(&rng) - 0.5f) * 0.1f;
    }

    WGPUBuffer pbuf[2];
    WGPUBindGroup pbg[2];
    WGPUBindGroupLayout cs_bgl = wgpuComputePipelineGetBindGroupLayout(compute_pipe, 0);
    for (int i = 0; i < 2; i++) {
        pbuf[i] = bt_buffer(&bt, "particles", NUM_PARTICLES * 4 * sizeof(float),
            WGPUBufferUsage_Vertex | WGPUBufferUsage_Storage, init_data);
    }
    free(init_data);
    for (int i = 0; i < 2; i++) {
        WGPUBindGroupEntry entries[3] = {
            {.binding = 0, .buffer = sim_ubo, .size = sizeof kSimParams},
            {.binding = 1, .buffer = pbuf[i], .size = WGPU_WHOLE_SIZE},
            {.binding = 2, .buffer = pbuf[(i + 1) % 2], .size = WGPU_WHOLE_SIZE},
        };
        pbg[i] = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
            .layout = cs_bgl, .entryCount = 3, .entries = entries});
    }

    WGPUTexture color_tex = bt_texture(&bt, "color", a.width, a.height, 1, 1, 1,
        WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView color_view = wgpuTextureCreateView(color_tex, NULL);

    double cpu_sum = 0.0, t_wall0 = bt_now_ms();
    for (uint32_t f = 0; f < a.frames; f++) {
        double t0 = bt_now_ms();
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        {
            WGPUComputePassEncoder cp = wgpuCommandEncoderBeginComputePass(enc, NULL);
            wgpuComputePassEncoderSetPipeline(cp, compute_pipe);
            wgpuComputePassEncoderSetBindGroup(cp, 0, pbg[f % 2], 0, NULL);
            wgpuComputePassEncoderDispatchWorkgroups(cp, NUM_PARTICLES / 64, 1, 1);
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
            wgpuRenderPassEncoderSetPipeline(rp, render_pipe);
            wgpuRenderPassEncoderSetVertexBuffer(rp, 0, pbuf[(f + 1) % 2], 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetVertexBuffer(rp, 1, sprite_vb, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderDraw(rp, 3, NUM_PARTICLES, 0, 0);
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

    wgpuTextureViewRelease(color_view); wgpuTextureRelease(color_tex);
    for (int i = 0; i < 2; i++) { wgpuBindGroupRelease(pbg[i]); wgpuBufferRelease(pbuf[i]); }
    wgpuBindGroupLayoutRelease(cs_bgl); wgpuBufferRelease(sim_ubo); wgpuBufferRelease(sprite_vb);
    wgpuComputePipelineRelease(compute_pipe); wgpuRenderPipelineRelease(render_pipe);
    wgpuShaderModuleRelease(update_mod); wgpuShaderModuleRelease(sprite_mod);
    return bt_finish(&bt, "computeBoids", &a, cpu_sum / a.frames, wall_total / a.frames, a.frames, a.frames);
}
