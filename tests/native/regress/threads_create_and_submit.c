/* Threads create every kind of object at once on one device: shader modules and pipelines, equal bind group layouts and
 * samplers (which the library may share), bundles that another thread draws, and textures nobody wrote yet, which have to
 * read as zero for all threads that get there together. They add to one storage buffer, wait for the queue in different
 * ways while two more threads poll. */
#include "../common/bt.h"
#include <pthread.h>
#include <stdatomic.h>
#include <unistd.h>

enum { WORKERS = 6, ROUNDS = 40, SIDE = 32, FRESH = ROUNDS };
static Bt bt;
static WGPUTexture fresh[FRESH];       /* each used by all threads in the same round, first by whoever comes first */
static WGPUBuffer total;
static WGPURenderBundle _Atomic bundle; /* the last one made by any thread */
static atomic_bool stop;
static atomic_int wrong_sums, wrong_pixels, finished_work, asked_work;

static const char WGSL[] =
    "@group(0) @binding(0) var<storage, read_write> total: array<atomic<u32>, 4>;\n@group(0) @binding(1) var<storage, read_write> out: array<u32, 8>;\n@group(0) @binding(2) var t: texture_2d_array<u32>;\n"
    "@group(0) @binding(3) var s: sampler;\n@group(0) @binding(4) var f: texture_2d<f32>;\n"
    "@compute @workgroup_size(8, 8) fn cs(@builtin(global_invocation_id) i: vec3u, @builtin(local_invocation_index) n: u32) {\n"
    "  atomicAdd(&total[i.x % 4u], KEY);\n  let x = textureLoad(t, i.xy, i.x % 4u, i.y % 2u);\n  if (n < 8u) { out[n] = KEY * n + x.r + x.g + u32(textureSampleLevel(f, s, vec2f(0.5), 0.0).r * 100.0); }\n}\n"
    "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, 0.0, 1.0); }\n"
    "@fragment fn fs() -> @location(0) vec4f { return vec4f(1.0, 0.0, 0.2, 1.0); }\n";

static void *poll_thread(void *arg) {
    while (!atomic_load(&stop)) {
        if (arg) wgpuDevicePoll(bt.device, true, NULL); else wgpuInstanceProcessEvents(bt.instance);
        usleep(30);
    }
    return NULL;
}
static void on_done(WGPUQueueWorkDoneStatus s, WGPUStringView m, void *u1, void *u2) { (void)m; (void)u2; if (s == WGPUQueueWorkDoneStatus_Success) { atomic_fetch_add(&finished_work, 1); if (u1) atomic_store((atomic_bool *)u1, true); } }

static void *work(void *arg) {
    uint32_t id = (uint32_t)(uintptr_t)arg;
    WGPUBindGroupLayoutEntry le[5] = {{.binding = 0, .visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_Storage}}, {.binding = 1, .visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_Storage}},
        {.binding = 2, .visibility = WGPUShaderStage_Compute, .texture = {.sampleType = WGPUTextureSampleType_Uint, .viewDimension = WGPUTextureViewDimension_2DArray}}, {.binding = 3, .visibility = WGPUShaderStage_Compute, .sampler = {.type = WGPUSamplerBindingType_Filtering}},
        {.binding = 4, .visibility = WGPUShaderStage_Compute, .texture = {.sampleType = WGPUTextureSampleType_Float, .viewDimension = WGPUTextureViewDimension_2D}}};
    for (uint32_t r = 0; r < ROUNDS; r++) {
        char src[sizeof WGSL + 64];
        uint32_t key = 1 + (r * WORKERS + id) % 7;
        snprintf(src, sizeof src, "const KEY: u32 = %uu;\n%s", key, WGSL);
        WGPUShaderModule m = bt_shader(&bt, NULL, src);
        WGPUBindGroupLayout l = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 5, .entries = le});
        WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = 1, .bindGroupLayouts = &l});
        WGPUComputePipeline cp = bt_compute(&bt, NULL, m, "cs", pl);
        WGPUTextureFormat rgba = WGPUTextureFormat_RGBA8Unorm;
        WGPURenderPipeline rp = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){.vertex = {.module = m, .entryPoint = bt_sv("vs")}, .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .multisample = {.count = 1, .mask = ~0u},
            .fragment = &(WGPUFragmentState){.module = m, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &(WGPUColorTargetState){.format = rgba, .writeMask = WGPUColorWriteMask_All}}});
        WGPURenderBundleEncoder be = wgpuDeviceCreateRenderBundleEncoder(bt.device, &(WGPURenderBundleEncoderDescriptor){.colorFormatCount = 1, .colorFormats = &rgba, .sampleCount = 1});
        wgpuRenderBundleEncoderSetPipeline(be, rp);
        wgpuRenderBundleEncoderDraw(be, 3, 1, 0, 0);
        WGPURenderBundle mine = wgpuRenderBundleEncoderFinish(be, NULL);
        wgpuRenderBundleEncoderRelease(be);

        WGPUSampler s = wgpuDeviceCreateSampler(bt.device, &(WGPUSamplerDescriptor){.magFilter = r % 2 ? WGPUFilterMode_Linear : WGPUFilterMode_Nearest, .lodMaxClamp = (float)(r % 5), .maxAnisotropy = 1});
        WGPUTexture color = bt_texture(&bt, NULL, 16, 16, 1, 1, 1, rgba, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopySrc);
        WGPUTextureView cv = wgpuTextureCreateView(color, NULL), fv = wgpuTextureCreateView(fresh[r], NULL);
        WGPUBuffer out = bt_buffer(&bt, NULL, 32, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, NULL);
        WGPUBindGroup g = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = l, .entryCount = 5, .entries = (WGPUBindGroupEntry[]){
            {.binding = 0, .buffer = total, .size = WGPU_WHOLE_SIZE}, {.binding = 1, .buffer = out, .size = WGPU_WHOLE_SIZE}, {.binding = 2, .textureView = fv}, {.binding = 3, .sampler = s}, {.binding = 4, .textureView = cv}}});

        /* The bundle some thread made last; the exchange takes over its reference. */
        WGPURenderBundle b = atomic_exchange(&bundle, mine);
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1,
            .colorAttachments = &(WGPURenderPassColorAttachment){.view = cv, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store}});
        if (b) wgpuRenderPassEncoderExecuteBundles(p, 1, &b);
        else { wgpuRenderPassEncoderSetPipeline(p, rp); wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0); }
        wgpuRenderPassEncoderEnd(p);
        wgpuRenderPassEncoderRelease(p);
        WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
        wgpuComputePassEncoderSetPipeline(c, cp);
        wgpuComputePassEncoderSetBindGroup(c, 0, g, 0, NULL);
        wgpuComputePassEncoderDispatchWorkgroups(c, 1, 1, 1);
        wgpuComputePassEncoderEnd(c);
        wgpuComputePassEncoderRelease(c);
        if (b) wgpuRenderBundleRelease(b);
        wgpuShaderModuleRelease(m); wgpuBindGroupLayoutRelease(l); wgpuPipelineLayoutRelease(pl); wgpuComputePipelineRelease(cp); wgpuRenderPipelineRelease(rp);
        wgpuBindGroupRelease(g); wgpuSamplerRelease(s); wgpuTextureViewRelease(cv); wgpuTextureViewRelease(fv);
        bt_submit(&bt, e);
        if (r % 3 == 0) {
            atomic_bool done = false;
            atomic_fetch_add(&asked_work, 1);
            wgpuQueueOnSubmittedWorkDone(bt.queue, (WGPUQueueWorkDoneCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_done, .userdata1 = &done});
            while (!atomic_load(&done)) { if (r % 2) usleep(20); else wgpuDevicePoll(bt.device, false, NULL); }
        } else if (r % 3 == 1) { atomic_fetch_add(&asked_work, 1); wgpuQueueOnSubmittedWorkDone(bt.queue, (WGPUQueueWorkDoneCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_done}); }

        uint32_t *got = bt_read_buffer(&bt, out, 0, 32);
        for (uint32_t i = 0; i < 8; i++) if (got[i] != key * i + 100) atomic_fetch_add(&wrong_sums, 1);
        free(got);
        uint8_t *px = bt_read_texture(&bt, color, 16, 16, 4);
        for (uint32_t i = 0; i < 1024; i += 4) if (px[i] != 255 || px[i + 1] || px[i + 2] != 51 || px[i + 3] != 255) { atomic_fetch_add(&wrong_pixels, 1); break; }
        free(px);
        wgpuBufferRelease(out); wgpuTextureRelease(color);
    }
    return NULL;
}

int main(void) {
    alarm(100);
    bt = bt_open();
    uint32_t zero[4] = {0}, sum = 0;
    total = bt_buffer(&bt, "total", 16, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, zero);
    for (int i = 0; i < FRESH; i++) fresh[i] = bt_texture(&bt, "fresh", SIDE, SIDE, 4, 2, 1, WGPUTextureFormat_RG32Uint, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst);
    pthread_t poller[2], t[WORKERS];
    for (uintptr_t i = 0; i < 2; i++) pthread_create(&poller[i], NULL, poll_thread, (void *)i);
    for (uintptr_t i = 0; i < WORKERS; i++) pthread_create(&t[i], NULL, work, (void *)i);
    for (int i = 0; i < WORKERS; i++) pthread_join(t[i], NULL);
    atomic_store(&stop, true);
    for (int i = 0; i < 2; i++) pthread_join(poller[i], NULL);
    bt_wait(&bt);
    for (uint32_t i = 0; i < WORKERS * ROUNDS; i++) sum += 16 * (1 + i % 7);
    uint32_t *got = bt_read_buffer(&bt, total, 0, 16);
    bool same = got[0] == sum && got[1] == sum && got[2] == sum && got[3] == sum;
    free(got);
    printf("total %s, wrong sums %d, wrong pictures %d, work done %d of %d, errors %d\n", same ? "right" : "WRONG", wrong_sums, wrong_pixels, finished_work, asked_work, bt_errors());
    wgpuRenderBundleRelease(atomic_load(&bundle));
    for (int i = 0; i < FRESH; i++) wgpuTextureRelease(fresh[i]);
    wgpuBufferRelease(total);
    bool bad = !same || wrong_sums || wrong_pixels || finished_work != asked_work || bt_errors();
    wgpuQueueRelease(bt.queue); wgpuDeviceRelease(bt.device); wgpuAdapterRelease(bt.adapter); wgpuInstanceRelease(bt.instance);
    return bad;
}
