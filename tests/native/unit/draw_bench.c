/* CPU time per draw and per small command buffer, in nanoseconds; the median of several rounds. */
#include "../common/bt.h"

enum { DRAWS = 20000, ROUNDS = 15, PIPES = 4, GROUPS = 64 };
static const char *WGSL =
    "struct U { c: vec4f, p: vec4f }\n@group(0) @binding(0) var<uniform> u: U;\n@group(1) @binding(0) var t: texture_2d<f32>;\n@group(1) @binding(1) var s: sampler;\noverride K: f32 = 0.0;\n"
    "@vertex fn vs(@location(0) p: vec3f, @location(1) n: vec3f) -> @builtin(position) vec4f { return vec4f(p.xy * 0.01 + u.p.xy, 0.5, 1.0) + vec4f(n, 0.0) * K; }\n"
    "@fragment fn fs() -> @location(0) vec4f { return u.c + textureSampleLevel(t, s, vec2f(0.5), 0.0); }\n";
static int by_value(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
static double median(double *v, int n) { qsort(v, (size_t)n, sizeof *v, by_value); return v[n / 2]; }

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 256, 256, 1, 1);
    Bt bt = bt_open();
    WGPUShaderModule m = bt_shader(&bt, "bench", WGSL);
    WGPUBindGroupLayoutEntry e0 = {.binding = 0, .visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment, .buffer = {.type = WGPUBufferBindingType_Uniform, .hasDynamicOffset = true, .minBindingSize = 32}};
    WGPUBindGroupLayoutEntry e1[2] = {{.binding = 0, .visibility = WGPUShaderStage_Fragment, .texture = {.sampleType = WGPUTextureSampleType_Float, .viewDimension = WGPUTextureViewDimension_2D}},
                                      {.binding = 1, .visibility = WGPUShaderStage_Fragment, .sampler = {.type = WGPUSamplerBindingType_Filtering}}};
    WGPUBindGroupLayout l[2] = {wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 1, .entries = &e0}), wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 2, .entries = e1})};
    WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = 2, .bindGroupLayouts = l});
    WGPURenderPipeline p[PIPES];
    for (int i = 0; i < PIPES; i++) {
        WGPUConstantEntry k = {.key = bt_sv("K"), .value = i * 0.001};
        WGPUVertexAttribute at[2] = {{.format = WGPUVertexFormat_Float32x3, .offset = 0, .shaderLocation = 0}, {.format = WGPUVertexFormat_Float32x3, .offset = 12, .shaderLocation = 1}};
        WGPUVertexBufferLayout vb = {.stepMode = WGPUVertexStepMode_Vertex, .arrayStride = 24, .attributeCount = 2, .attributes = at};
        WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
        WGPUFragmentState fs = {.module = m, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &ct};
        p[i] = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){.layout = pl, .vertex = {.module = m, .entryPoint = bt_sv("vs"), .constantCount = 1, .constants = &k, .bufferCount = 1, .buffers = &vb},
            .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .multisample = {.count = 1, .mask = ~0u}, .fragment = &fs});
    }
    WGPUBuffer u = bt_buffer(&bt, "u", DRAWS * 256, WGPUBufferUsage_Uniform, NULL), vb = bt_buffer(&bt, "v", 24 * 300, WGPUBufferUsage_Vertex, NULL), ib = bt_buffer(&bt, "i", 4 * 300, WGPUBufferUsage_Index, NULL);
    WGPUBindGroup g0 = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = l[0], .entryCount = 1, .entries = &(WGPUBindGroupEntry){.binding = 0, .buffer = u, .size = 32}}), g1[GROUPS];
    WGPUSampler s = wgpuDeviceCreateSampler(bt.device, NULL);
    for (int i = 0; i < GROUPS; i++) {
        WGPUTexture t = bt_texture(&bt, "t", 4, 4, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst);
        WGPUTextureView v = wgpuTextureCreateView(t, NULL);
        g1[i] = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = l[1], .entryCount = 2, .entries = (WGPUBindGroupEntry[]){{.binding = 0, .textureView = v}, {.binding = 1, .sampler = s}}});
        wgpuTextureViewRelease(v); wgpuTextureRelease(t);
    }
    WGPUTexture target = bt_texture(&bt, "target", a.width, a.height, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment);
    WGPUTextureView tv = wgpuTextureCreateView(target, NULL);
    static const char *const names[] = {"same state", "dynamic offset", "+ bind group", "+ pipeline, buffers"};
    for (int mode = 0; mode < 4; mode++) {
        double enc[ROUNDS], sub[ROUNDS];
        for (int r = 0; r < ROUNDS; r++) {
            double t0 = bt_now_ms();
            WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
            WGPURenderPassEncoder q = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &(WGPURenderPassColorAttachment){.view = tv, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store}});
            uint32_t zero = 0;
            wgpuRenderPassEncoderSetPipeline(q, p[0]);
            wgpuRenderPassEncoderSetBindGroup(q, 0, g0, 1, &zero);
            wgpuRenderPassEncoderSetBindGroup(q, 1, g1[0], 0, NULL);
            wgpuRenderPassEncoderSetVertexBuffer(q, 0, vb, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetIndexBuffer(q, ib, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
            for (uint32_t i = 0; i < DRAWS; i++) {
                uint32_t o = i * 256;
                if (mode >= 3) {
                    wgpuRenderPassEncoderSetPipeline(q, p[i % PIPES]);
                    wgpuRenderPassEncoderSetVertexBuffer(q, 0, vb, 24 * (i % 8), WGPU_WHOLE_SIZE);
                    wgpuRenderPassEncoderSetIndexBuffer(q, ib, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
                }
                if (mode >= 1) wgpuRenderPassEncoderSetBindGroup(q, 0, g0, 1, &o);
                if (mode >= 2) wgpuRenderPassEncoderSetBindGroup(q, 1, g1[i % GROUPS], 0, NULL);
                wgpuRenderPassEncoderDrawIndexed(q, 3, 1, 0, 0, 0);
            }
            wgpuRenderPassEncoderEnd(q);
            wgpuRenderPassEncoderRelease(q);
            WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
            double t1 = bt_now_ms();
            wgpuQueueSubmit(bt.queue, 1, &cb);
            wgpuCommandBufferRelease(cb);
            wgpuCommandEncoderRelease(e);
            double t2 = bt_now_ms();
            enc[r] = (t1 - t0) * 1e6 / DRAWS;
            sub[r] = (t2 - t1) * 1e6 / DRAWS;
            bt_wait(&bt);
        }
        double x = median(enc, ROUNDS), y = median(sub, ROUNDS);
        printf("%-22s encode %7.1f  submit %6.1f  total %7.1f ns/draw\n", names[mode], x, y, x + y);
    }
    double small[ROUNDS];
    for (int r = 0; r < ROUNDS; r++) {
        uint32_t v[16] = {0};
        double t0 = bt_now_ms();
        for (int i = 0; i < 200; i++) {
            wgpuQueueWriteBuffer(bt.queue, u, (uint64_t)i * 64, v, sizeof v);
            WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
            wgpuCommandEncoderClearBuffer(e, u, 0, 4);
            bt_submit(&bt, e);
        }
        small[r] = (bt_now_ms() - t0) * 1e6 / 200;
        bt_wait(&bt);
    }
    printf("%-22s %7.0f ns/submit\n", "write + clear, submit", median(small, ROUNDS));
    return bt_finish(&bt, "draw_bench", &a, 0, 0, DRAWS, 0);
}
