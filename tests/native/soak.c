/* Creates, uses and drops every kind of object for thousands of frames and watches the process memory.
 *   soak [--frames N] [--threads N] [--seconds N]
 * A frame makes buffers, textures, views, samplers, layouts, bind groups, pipelines, bundles and queries, renders
 * and computes with them, reads a result back now and then, and releases everything. The first third of the
 * frames fills caches; what is held is then measured twice, two thirds in and at the end, and must not have grown.
 * With --threads each thread does the same on the one device. One JSON line; exit code 1 on growth or a wrong result. */
#include "common/bt.h"
#include <mach/mach.h>
#include <pthread.h>
#include <stdatomic.h>

static Bt g;
static atomic_int g_wrong, g_frame;
static double g_stop_ms;

static uint64_t footprint(void) {
    task_vm_info_data_t i;
    mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
    return task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&i, &n) == KERN_SUCCESS ? i.phys_footprint : 0;
}

static const char WGSL[] =
    "struct U { tint: vec4f, scale: vec4f }\n@group(0) @binding(0) var<uniform> u: U;\n@group(0) @binding(1) var t: texture_2d<f32>;\n@group(0) @binding(2) var s: sampler;\n"
    "struct V { @builtin(position) p: vec4f, @location(0) uv: vec2f }\n"
    "@vertex fn vs(@location(0) p: vec2f) -> V { return V(vec4f(p, 0.5, 1.0), p * 0.5 + 0.5); }\n"
    "@fragment fn fs(v: V) -> @location(0) vec4f { return textureSample(t, s, v.uv) * u.tint; }\n"
    "@group(0) @binding(0) var<storage, read> a: array<u32>;\n@group(0) @binding(1) var<storage, read_write> b: array<u32>;\n"
    "override k: u32 = 3;\n@compute @workgroup_size(16) fn cs(@builtin(global_invocation_id) i: vec3u) { b[i.x] = a[i.x] * k + 1u; }\n";

static void frame(uint32_t id) {
    char src[sizeof WGSL + 32];
    /* A new text for one frame in 16, so the shader compiler and its caches are part of it. */
    snprintf(src, sizeof src, "%s// %u\n", WGSL, id % 16 ? 0 : id);
    WGPUShaderModule m = bt_shader(&g, "soak", src);
    uint32_t in[64];
    for (uint32_t i = 0; i < 64; i++) in[i] = i + id;
    float tint[8] = {1, 0.5f, 0.25f, 1}, tri[6] = {-1, -1, 3, -1, -1, 3};
    WGPUBuffer a = bt_buffer(&g, "in", sizeof in, WGPUBufferUsage_Storage, in), b = bt_buffer(&g, "out", sizeof in, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, NULL),
               u = bt_buffer(&g, "uniform", sizeof tint, WGPUBufferUsage_Uniform, tint), v = bt_buffer(&g, "vertices", sizeof tri, WGPUBufferUsage_Vertex, tri),
               q = bt_buffer(&g, "queries", 256, WGPUBufferUsage_QueryResolve, NULL);
    WGPUTexture t = bt_texture(&g, "texture", 32, 32, 1, 3, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst),
                c = bt_texture(&g, "color", 64, 64, 1, 1, 4, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment), d = bt_texture(&g, "depth", 64, 64, 1, 1, 4, WGPUTextureFormat_Depth32Float, WGPUTextureUsage_RenderAttachment),
                r = bt_texture(&g, "resolve", 64, 64, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    static const uint8_t texels[32 * 32 * 4] = {255, 255, 255, 255};
    wgpuQueueWriteTexture(g.queue, &(WGPUTexelCopyTextureInfo){.texture = t, .aspect = WGPUTextureAspect_All}, texels, sizeof texels, &(WGPUTexelCopyBufferLayout){.bytesPerRow = 128, .rowsPerImage = 32}, &(WGPUExtent3D){32, 32, 1});
    WGPUTextureView tv = wgpuTextureCreateView(t, NULL), cv = wgpuTextureCreateView(c, NULL), dv = wgpuTextureCreateView(d, NULL), rv = wgpuTextureCreateView(r, NULL);
    WGPUSampler s = wgpuDeviceCreateSampler(g.device, &(WGPUSamplerDescriptor){.magFilter = WGPUFilterMode_Linear, .lodMaxClamp = (float)(id % 7), .maxAnisotropy = 1});
    WGPUBindGroupLayoutEntry e[3] = {{.binding = 0, .visibility = WGPUShaderStage_Fragment, .buffer = {.type = WGPUBufferBindingType_Uniform}},
        {.binding = 1, .visibility = WGPUShaderStage_Fragment, .texture = {.sampleType = WGPUTextureSampleType_Float, .viewDimension = WGPUTextureViewDimension_2D}}, {.binding = 2, .visibility = WGPUShaderStage_Fragment, .sampler = {.type = WGPUSamplerBindingType_Filtering}}};
    WGPUBindGroupLayout bl = wgpuDeviceCreateBindGroupLayout(g.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 3, .entries = e});
    WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(g.device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = 1, .bindGroupLayouts = &bl});
    WGPUBindGroup bg = wgpuDeviceCreateBindGroup(g.device, &(WGPUBindGroupDescriptor){.layout = bl, .entryCount = 3, .entries = (WGPUBindGroupEntry[]){{.binding = 0, .buffer = u, .size = 32}, {.binding = 1, .textureView = tv}, {.binding = 2, .sampler = s}}});
    WGPURenderPipeline rp = wgpuDeviceCreateRenderPipeline(g.device, &(WGPURenderPipelineDescriptor){.layout = pl,
        .vertex = {.module = m, .entryPoint = bt_sv("vs"), .bufferCount = 1, .buffers = &(WGPUVertexBufferLayout){.stepMode = WGPUVertexStepMode_Vertex, .arrayStride = 8, .attributeCount = 1, .attributes = &(WGPUVertexAttribute){.format = WGPUVertexFormat_Float32x2}}},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .depthStencil = &(WGPUDepthStencilState){.format = WGPUTextureFormat_Depth32Float, .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_LessEqual}, .multisample = {.count = 4, .mask = ~0u},
        .fragment = &(WGPUFragmentState){.module = m, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &(WGPUColorTargetState){.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All}}});
    WGPUConstantEntry k = {.key = bt_sv("k"), .value = 5};
    WGPUComputePipeline cp = wgpuDeviceCreateComputePipeline(g.device, &(WGPUComputePipelineDescriptor){.compute = {.module = m, .entryPoint = bt_sv("cs"), .constantCount = 1, .constants = &k}});
    WGPUBindGroupLayout cl = wgpuComputePipelineGetBindGroupLayout(cp, 0);
    WGPUBindGroup cb = wgpuDeviceCreateBindGroup(g.device, &(WGPUBindGroupDescriptor){.layout = cl, .entryCount = 2, .entries = (WGPUBindGroupEntry[]){{.binding = 0, .buffer = a, .size = WGPU_WHOLE_SIZE}, {.binding = 1, .buffer = b, .size = WGPU_WHOLE_SIZE}}});
    WGPUQuerySet qs = wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 2});
    WGPUTextureFormat f = WGPUTextureFormat_RGBA8Unorm;
    WGPURenderBundleEncoder be = wgpuDeviceCreateRenderBundleEncoder(g.device, &(WGPURenderBundleEncoderDescriptor){.colorFormatCount = 1, .colorFormats = &f, .depthStencilFormat = WGPUTextureFormat_Depth32Float, .sampleCount = 4});
    wgpuRenderBundleEncoderSetPipeline(be, rp);
    wgpuRenderBundleEncoderSetBindGroup(be, 0, bg, 0, NULL);
    wgpuRenderBundleEncoderSetVertexBuffer(be, 0, v, 0, WGPU_WHOLE_SIZE);
    wgpuRenderBundleEncoderDraw(be, 3, 1, 0, 0);
    WGPURenderBundle rb = wgpuRenderBundleEncoderFinish(be, NULL);
    wgpuRenderBundleEncoderRelease(be);

    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPUComputePassEncoder cpass = wgpuCommandEncoderBeginComputePass(enc, NULL);
    wgpuComputePassEncoderSetPipeline(cpass, cp);
    wgpuComputePassEncoderSetBindGroup(cpass, 0, cb, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(cpass, 4, 1, 1);
    wgpuComputePassEncoderEnd(cpass);
    wgpuComputePassEncoderRelease(cpass);
    WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1,
        .colorAttachments = &(WGPURenderPassColorAttachment){.view = cv, .resolveTarget = rv, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Discard},
        .depthStencilAttachment = &(WGPURenderPassDepthStencilAttachment){.view = dv, .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Discard, .depthClearValue = 1}, .occlusionQuerySet = qs});
    wgpuRenderPassEncoderExecuteBundles(p, 1, &rb);
    wgpuRenderPassEncoderBeginOcclusionQuery(p, 0);
    wgpuRenderPassEncoderSetPipeline(p, rp);
    wgpuRenderPassEncoderSetBindGroup(p, 0, bg, 0, NULL);
    wgpuRenderPassEncoderSetVertexBuffer(p, 0, v, 0, WGPU_WHOLE_SIZE);
    wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0);
    wgpuRenderPassEncoderEndOcclusionQuery(p);
    wgpuRenderPassEncoderEnd(p);
    wgpuRenderPassEncoderRelease(p);
    wgpuCommandEncoderResolveQuerySet(enc, qs, 0, 2, q, 0);
    if (id % 50 == 7) wgpuCommandEncoderRelease(enc);      /* recorded and thrown away */
    else bt_submit(&g, enc);
    if (id % 20 == 0) {
        uint32_t *got = bt_read_buffer(&g, b, 0, sizeof in);
        for (uint32_t i = 0; i < 64; i++) if (got[i] != in[i] * 5 + 1) { g_wrong++; break; }
        free(got);
    } else wgpuDevicePoll(g.device, id % 5 == 0, NULL);

    wgpuRenderBundleRelease(rb); wgpuQuerySetRelease(qs); wgpuBindGroupRelease(cb); wgpuBindGroupLayoutRelease(cl); wgpuComputePipelineRelease(cp); wgpuRenderPipelineRelease(rp); wgpuBindGroupRelease(bg); wgpuPipelineLayoutRelease(pl); wgpuBindGroupLayoutRelease(bl);
    wgpuSamplerRelease(s); wgpuTextureViewRelease(tv); wgpuTextureViewRelease(cv); wgpuTextureViewRelease(dv); wgpuTextureViewRelease(rv);
    if (id % 3 == 0) { wgpuTextureDestroy(c); wgpuTextureDestroy(d); wgpuBufferDestroy(a); }
    wgpuTextureRelease(t); wgpuTextureRelease(c); wgpuTextureRelease(d); wgpuTextureRelease(r);
    wgpuBufferRelease(a); wgpuBufferRelease(b); wgpuBufferRelease(u); wgpuBufferRelease(v); wgpuBufferRelease(q);
    wgpuShaderModuleRelease(m);
}
static void *run(void *arg) {
    int end = *(int *)arg;
    for (int i; (i = g_frame++) < end;) if (bt_now_ms() < g_stop_ms) frame((uint32_t)i);
    return NULL;
}
static void go(int frames, int threads) {
    int start = g_frame, end = start + frames;
    pthread_t t[16];
    for (int i = 1; i < threads; i++) pthread_create(&t[i], NULL, run, &end);
    run(&end);
    for (int i = 1; i < threads; i++) pthread_join(t[i], NULL);
    g_frame = end;
    bt_wait(&g);
}
static uint64_t objects(void) {
    WGPUGlobalReport r = {0};
    wgpuGenerateReport(g.instance, &r);
    return r.hub.buffers.numKeptFromUser + r.hub.textures.numKeptFromUser + r.hub.textureViews.numKeptFromUser + r.hub.bindGroups.numKeptFromUser + r.hub.bindGroupLayouts.numKeptFromUser + r.hub.pipelineLayouts.numKeptFromUser + r.hub.samplers.numKeptFromUser
         + r.hub.shaderModules.numKeptFromUser + r.hub.renderPipelines.numKeptFromUser + r.hub.computePipelines.numKeptFromUser + r.hub.renderBundles.numKeptFromUser + r.hub.querySets.numKeptFromUser + r.hub.commandBuffers.numKeptFromUser;
}
int main(int argc, char **argv) {
    int threads = 1, frames = 3000;
    double seconds = 45;
    for (int i = 1; i < argc; i += 2) {
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (v && !strcmp(argv[i], "--frames")) frames = atoi(v);
        else if (v && !strcmp(argv[i], "--threads")) threads = atoi(v);
        else if (v && !strcmp(argv[i], "--seconds")) seconds = atof(v);
        else { fprintf(stderr, "soak [--frames N] [--threads N] [--seconds N]\n"); return 2; }
    }
    if (threads < 1 || threads > 16 || frames < 30) return 2;
    double t0 = bt_now_ms();
    g_stop_ms = t0 + seconds * 1000;
    g = bt_open();
    uint64_t before = objects(), m[3];
    for (int i = 0; i < 3; i++) { go(frames / 3, threads); m[i] = footprint(); }
    long long left = (long long)(objects() - before);
    bool out_of_time = bt_now_ms() >= g_stop_ms;
    double first = ((double)m[1] - (double)m[0]) / (frames / 3), last = ((double)m[2] - (double)m[1]) / (frames / 3);
    /* A real leak grows in both parts and by more than the noise of the allocators. */
    bool leak = first > 512 && last > 512 && m[2] > m[0] + (2u << 20);
    printf("{\"soak\":\"%s\",\"frames\":%d,\"threads\":%d,\"ms_per_frame\":%.3f,\"mb\":[%.1f,%.1f,%.1f],\"bytes_per_frame\":[%.0f,%.0f],\"objects_left\":%lld,\"wrong_results\":%d,\"errors\":%d,\"result\":\"%s\"}\n",
           threads > 1 ? "threads" : "single", frames, threads, (bt_now_ms() - t0) / frames, (double)m[0] / 1048576, (double)m[1] / 1048576, (double)m[2] / 1048576, first, last, left, (int)g_wrong, bt_errors(),
           out_of_time ? "out of time" : leak ? "memory grows" : left || g_wrong || bt_errors() ? "wrong" : "ok");
    return out_of_time || leak || left || g_wrong || bt_errors();
}
