/* Frame time when every frame is waited for, and with two and three frames in flight. More frames in flight must never
 * be slower: the processor and the GPU then work at the same time.
 *   pacing [--frames N] [--ms M] [--min-frames K] [--scale PCT] [--size WxH] [--kind NAME]
 * One JSON line per kind of frame. With --frames 0 (the default), each (kind, slots) runs for --ms milliseconds
 * (at least --min-frames, default 8, and at most 200 measured frames) so a full run stays under 25 s on an M1 Max.
 * Kinds:
 *   "pixels"           a few draws and heavy fragment work
 *   "vertices"         many triangles
 *   "compute"          two dispatches that depend on each other
 *   "mixed"            all of them with a uniform buffer written every frame
 *   "renderer_8"       offscreen real-renderer pattern: 2 submits, 20 uniform writes each, 8 draws, timestamps, readback map
 *   "renderer_80"      offscreen real-renderer pattern: 4 submits, 20 uniform writes each, 80 draws, timestamps, readback map
 *   "renderer_surface" same pattern targeting a headless CAMetalLayer surface (Immediate present) */
#include "../common/bt.h"
#include <objc/message.h>
#include <objc/runtime.h>
#include <stdatomic.h>

enum {
    DEFAULT_W = 1280,
    DEFAULT_H = 720,
    GRID = 256,
    SLOTS = 3,
    UNIFORMS = 20,
    MAX_SUBMITS = 4,
    TS_PER_SLOT = MAX_SUBMITS * 2,
    RB_BYTES = 256,
    DEFAULT_MIN_FRAMES = 8,
    MAX_FRAMES = 200,
};

static const char *WGSL =
    "struct U { time: f32, steps: u32, pad: vec2f }\n"
    "@group(0) @binding(0) var<uniform> u: U;\n"
    "@group(0) @binding(1) var<storage, read> field: array<vec4f>;\n"
    "struct V { @builtin(position) p: vec4f, @location(0) c: vec3f }\n"
    "@vertex fn grid(@location(0) at: vec2f, @builtin(instance_index) i: u32) -> V {\n"
    "  let k = u32(at.x * 255.0) + u32(at.y * 255.0) * 256u;\n"
    "  let f = field[k];\n"
    "  return V(vec4f(at * 1.8 - 0.9 + f.xy * 0.02 + f32(i) * 0.01, 0.5 + f.z * 0.1, 1.0), f.xyz + 0.5);\n}\n"
    "@fragment fn flat(v: V) -> @location(0) vec4f { return vec4f(v.c, 1.0); }\n"
    "@vertex fn full(@builtin(vertex_index) i: u32) -> V { return V(vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, 0.9, 1.0), vec3f()); }\n"
    "@fragment fn heavy(v: V) -> @location(0) vec4f {\n"
    "  var z = v.p.xy * 0.001 + u.time * 0.01;\n"
    "  for (var i = 0u; i < u.steps; i++) { z = vec2f(sin(z.x * 1.3 + z.y), cos(z.y * 1.7 - z.x)); }\n"
    "  return vec4f(z, 0.5, 1.0);\n}\n";

static const char *CS =
    "struct U { time: f32, steps: u32, pad: vec2f }\n"
    "@group(0) @binding(0) var<uniform> u: U;\n"
    "@group(0) @binding(1) var<storage, read_write> field: array<vec4f>;\n"
    "@compute @workgroup_size(64) fn sim(@builtin(global_invocation_id) id: vec3u) {\n"
    "  var v = field[id.x];\n"
    "  for (var i = 0u; i < u.steps * 4u; i++) { v = fract(v * 1.01 + vec4f(0.1, 0.2, 0.3, 0.4) + u.time * 0.001); }\n"
    "  field[id.x] = v;\n}\n";

static int by_value(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static uint32_t scale_u32(uint32_t v, uint32_t pct) {
    if (!v) return 0;
    uint32_t r = (uint32_t)(((uint64_t)v * pct + 50) / 100);
    return r ? r : 1;
}

static id pool_push(void) {
    id c = (id)objc_getClass("NSAutoreleasePool");
    id p = ((id(*)(id, SEL))objc_msgSend)(c, sel_registerName("alloc"));
    return ((id(*)(id, SEL))objc_msgSend)(p, sel_registerName("init"));
}
static void pool_pop(id p) { ((void(*)(id, SEL))objc_msgSend)(p, sel_registerName("drain")); }

static id layer_new(void) {
    id c = (id)objc_getClass("CAMetalLayer");
    if (!c) return NULL;
    id l = ((id(*)(id, SEL))objc_msgSend)(c, sel_registerName("layer"));
    return l ? ((id(*)(id, SEL))objc_msgSend)(l, sel_registerName("retain")) : NULL;
}
static void layer_release(id l) {
    if (l) ((void(*)(id, SEL))objc_msgSend)(l, sel_registerName("release"));
}

static void on_rb_map(WGPUMapAsyncStatus s, WGPUStringView m, void *u1, void *u2) {
    (void)u2;
    if (s != WGPUMapAsyncStatus_Success) {
        fprintf(stderr, "readback map failed (%d): %.*s\n", (int)s, (int)(m.length == WGPU_STRLEN ? strlen(m.data) : m.length), m.data ? m.data : "");
        exit(2);
    }
    atomic_store((atomic_bool *)u1, true);
}

typedef struct {
    const char *name;
    uint32_t steps, grids, sims;
    bool full;
    bool renderer;
    bool use_surface;
    uint32_t submits;
    uint32_t draws_per_submit;
} Kind;

static WGPURenderPipeline make_pipe(Bt *bt, WGPUPipelineLayout pl, WGPUShaderModule m, WGPUTextureFormat fmt, bool heavy, bool blend) {
    WGPUBlendState bs = {
        .color = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_SrcAlpha, .dstFactor = WGPUBlendFactor_OneMinusSrcAlpha},
        .alpha = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_One, .dstFactor = WGPUBlendFactor_OneMinusSrcAlpha},
    };
    WGPUColorTargetState target = {.format = fmt, .blend = blend ? &bs : NULL, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState fs = {.module = m, .entryPoint = bt_sv(heavy ? "heavy" : "flat"), .targetCount = 1, .targets = &target};
    WGPUVertexAttribute at = {.format = WGPUVertexFormat_Float32x2};
    WGPUVertexBufferLayout vl = {.arrayStride = 8, .stepMode = WGPUVertexStepMode_Vertex, .attributeCount = 1, .attributes = &at};
    WGPUDepthStencilState ds = {
        .format = WGPUTextureFormat_Depth32Float,
        .depthWriteEnabled = blend ? WGPUOptionalBool_False : WGPUOptionalBool_True,
        .depthCompare = blend ? WGPUCompareFunction_Always : WGPUCompareFunction_Less,
    };
    return wgpuDeviceCreateRenderPipeline(bt->device, &(WGPURenderPipelineDescriptor){
        .layout = pl,
        .vertex = {.module = m, .entryPoint = bt_sv(heavy ? "full" : "grid"), .bufferCount = heavy ? 0 : 1, .buffers = &vl},
        .primitive.topology = WGPUPrimitiveTopology_TriangleList,
        .multisample = {.count = 1, .mask = ~0u},
        .depthStencil = &ds,
        .fragment = &fs,
    });
}

int main(int argc, char **argv) {
    uint32_t width = DEFAULT_W, height = DEFAULT_H, fixed_frames = 0, budget_ms = 350, min_frames = DEFAULT_MIN_FRAMES, scale_pct = 100;
    const char *only_kind = NULL;
    for (int i = 1; i < argc; i += 2) {
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!v) { fprintf(stderr, "missing value for %s\n", argv[i]); return 2; }
        if (!strcmp(argv[i], "--frames")) fixed_frames = (uint32_t)strtoul(v, NULL, 10);
        else if (!strcmp(argv[i], "--ms")) budget_ms = (uint32_t)strtoul(v, NULL, 10);
        else if (!strcmp(argv[i], "--min-frames")) min_frames = (uint32_t)strtoul(v, NULL, 10);
        else if (!strcmp(argv[i], "--scale")) scale_pct = (uint32_t)strtoul(v, NULL, 10);
        else if (!strcmp(argv[i], "--kind")) only_kind = v;
        else if (!strcmp(argv[i], "--size")) {
            if (sscanf(v, "%ux%u", &width, &height) != 2) { fprintf(stderr, "bad --size %s\n", v); return 2; }
        } else { fprintf(stderr, "unknown option %s\n", argv[i]); return 2; }
    }
    if (!scale_pct) scale_pct = 100;
    if (!min_frames) min_frames = 1;
    if (min_frames > MAX_FRAMES) min_frames = MAX_FRAMES;

    Bt bt = bt_open();
    WGPUTexture color = bt_texture(&bt, "color", width, height, 1, 1, 1, WGPUTextureFormat_RGBA16Float, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding);
    WGPUTexture depth = bt_texture(&bt, "depth", width, height, 1, 1, 1, WGPUTextureFormat_Depth32Float, WGPUTextureUsage_RenderAttachment);
    WGPUTextureView cv = wgpuTextureCreateView(color, NULL), dv = wgpuTextureCreateView(depth, NULL);

    float *verts = malloc(GRID * GRID * 8);
    uint32_t *index = malloc((GRID - 1) * (GRID - 1) * 24), n = 0;
    for (uint32_t y = 0; y < GRID; y++)
        for (uint32_t x = 0; x < GRID; x++) {
            verts[(y * GRID + x) * 2] = (float)x / (GRID - 1);
            verts[(y * GRID + x) * 2 + 1] = (float)y / (GRID - 1);
        }
    for (uint32_t y = 0; y + 1 < GRID; y++)
        for (uint32_t x = 0; x + 1 < GRID; x++) {
            uint32_t i = y * GRID + x, q[6] = {i, i + 1, i + GRID, i + GRID, i + 1, i + GRID + 1};
            memcpy(index + n, q, 24);
            n += 6;
        }
    WGPUBuffer vb = bt_buffer(&bt, "vertices", GRID * GRID * 8, WGPUBufferUsage_Vertex, verts);
    WGPUBuffer ib = bt_buffer(&bt, "indices", n * 4, WGPUBufferUsage_Index, index);
    WGPUBuffer field = bt_buffer(&bt, "field", 65536 * 16, WGPUBufferUsage_Storage, NULL);
    WGPUBuffer ub = bt_buffer(&bt, "uniforms", 16, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst, NULL);
    free(verts);
    free(index);

    WGPUBuffer ubs[UNIFORMS];
    for (uint32_t i = 0; i < UNIFORMS; i++)
        ubs[i] = bt_buffer(&bt, "u", 256, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst, NULL);

    WGPUShaderModule m = bt_shader(&bt, "draw", WGSL), cs = bt_shader(&bt, "sim", CS);
    WGPUBindGroupLayoutEntry e[2] = {
        {.binding = 0, .visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment, .buffer.type = WGPUBufferBindingType_Uniform},
        {.binding = 1, .visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment, .buffer.type = WGPUBufferBindingType_ReadOnlyStorage},
    };
    WGPUBindGroupLayout layout = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 2, .entries = e});
    WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = 1, .bindGroupLayouts = &layout});
    WGPUBindGroupEntry be[2] = {{.binding = 0, .buffer = ub, .size = 16}, {.binding = 1, .buffer = field, .size = 65536 * 16}};
    WGPUBindGroup draw_g = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = layout, .entryCount = 2, .entries = be});
    WGPUBindGroup ub_bg[UNIFORMS];
    for (uint32_t i = 0; i < UNIFORMS; i++) {
        WGPUBindGroupEntry ue[2] = {{.binding = 0, .buffer = ubs[i], .size = 16}, {.binding = 1, .buffer = field, .size = 65536 * 16}};
        ub_bg[i] = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = layout, .entryCount = 2, .entries = ue});
    }
    WGPUComputePipeline sim = bt_compute(&bt, "sim", cs, "sim", NULL);
    WGPUBindGroup sim_g = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = wgpuComputePipelineGetBindGroupLayout(sim, 0), .entryCount = 2, .entries = be});

    WGPURenderPipeline pipes_hdr[3] = {
        make_pipe(&bt, pl, m, WGPUTextureFormat_RGBA16Float, false, false),
        make_pipe(&bt, pl, m, WGPUTextureFormat_RGBA16Float, true, false),
        make_pipe(&bt, pl, m, WGPUTextureFormat_RGBA16Float, true, true),
    };
    WGPURenderPipeline pipe_bgra_blend = make_pipe(&bt, pl, m, WGPUTextureFormat_BGRA8Unorm, true, true);

    WGPUQuerySet qs = NULL;
    WGPUBuffer qbuf = NULL;
    if (bt.has_timestamps) {
        qs = wgpuDeviceCreateQuerySet(bt.device, &(WGPUQuerySetDescriptor){.label = bt_sv("ts"), .type = WGPUQueryType_Timestamp, .count = SLOTS * TS_PER_SLOT});
        qbuf = bt_buffer(&bt, "qbuf", SLOTS * RB_BYTES, WGPUBufferUsage_QueryResolve | WGPUBufferUsage_CopySrc, NULL);
    }
    WGPUBuffer fb_src = bt_buffer(&bt, "fb_src", RB_BYTES, WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst, NULL);
    WGPUBuffer rb[SLOTS];
    for (int s = 0; s < SLOTS; s++)
        rb[s] = bt_buffer(&bt, "rb", RB_BYTES, WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst, NULL);

    /* Headless CAMetalLayer surface for renderer_surface */
    id layer = layer_new();
    WGPUSurface surface = NULL;
    if (layer) {
        WGPUSurfaceSourceMetalLayer src = {.chain = {.sType = WGPUSType_SurfaceSourceMetalLayer}, .layer = layer};
        surface = wgpuInstanceCreateSurface(bt.instance, &(WGPUSurfaceDescriptor){.nextInChain = &src.chain, .label = bt_sv("pacing")});
        WGPUSurfaceConfigurationExtras extras = {.chain = {.sType = (WGPUSType)WGPUSType_SurfaceConfigurationExtras}, .desiredMaximumFrameLatency = 2};
        WGPUSurfaceConfiguration cfg = {
            .nextInChain = &extras.chain,
            .device = bt.device,
            .format = WGPUTextureFormat_BGRA8Unorm,
            .usage = WGPUTextureUsage_RenderAttachment,
            .width = width,
            .height = height,
            .alphaMode = WGPUCompositeAlphaMode_Opaque,
            .presentMode = WGPUPresentMode_Immediate,
        };
        wgpuSurfaceConfigure(surface, &cfg);
    }

    static const Kind kinds[] = {
        {"pixels",           80, 0, 0, true,  false, false, 1,  1},
        {"vertices",          1, 8, 0, false, false, false, 1,  1},
        {"compute",          40, 0, 2, false, false, false, 1,  0},
        {"mixed",            40, 4, 1, true,  false, false, 1,  1},
        {"renderer_8",       12, 0, 0, true,  true,  false, 2,  4},
        {"renderer_80",       2, 0, 0, true,  true,  false, 4, 20},
        {"renderer_surface",  2, 0, 0, true,  true,  true,  3, 20},
    };

    /* Flush initial buffer uploads and wake the GPU before timing. */
    bt_wait(&bt);

    uint64_t checksum = 0;
    int slower = 0;
    for (size_t k = 0; k < sizeof kinds / sizeof *kinds; k++) {
        const Kind *kind = &kinds[k];
        if (only_kind && strcmp(kind->name, only_kind) != 0) continue;
        if (kind->use_surface && !surface) continue;

        uint32_t steps = scale_u32(kind->steps, scale_pct);
        uint32_t grids = scale_u32(kind->grids, scale_pct);
        uint32_t sims = kind->sims;
        double median_ms[SLOTS] = {0}, mean_ms[SLOTS] = {0}, max_ms[SLOTS] = {0};
        uint32_t counts[SLOTS] = {0};
        bool surface_failed = false;

        for (int slots = 1; slots <= SLOTS && !surface_failed; slots++) {
            WGPUSubmissionIndex at[SLOTS] = {0};
            atomic_bool rb_ready[SLOTS];
            bool rb_mapped[SLOTS] = {0};
            for (int s = 0; s < SLOTS; s++) atomic_init(&rb_ready[s], false);

            uint32_t warmup = (uint32_t)slots + 2;
            uint32_t cap = fixed_frames ? fixed_frames : MAX_FRAMES;
            double *ms = malloc(cap * sizeof *ms);
            uint32_t measured = 0;
            double last = 0, t_measure_start = 0;

            for (uint32_t f = 0; ; f++) {
                if (fixed_frames) {
                    if (measured >= fixed_frames) break;
                } else {
                    if (measured >= MAX_FRAMES) break;
                    if (measured >= min_frames && bt_now_ms() - t_measure_start >= (double)budget_ms) break;
                }

                id pool = kind->use_surface ? pool_push() : NULL;
                uint32_t slot = f % (uint32_t)slots;

                /* Wait on the oldest frame in flight before reusing its slot (matches a_frame_begin). */
                if (f >= (uint32_t)slots) {
                    wgpuDevicePoll(bt.device, true, &at[slot]);
                    if (kind->renderer && rb_mapped[slot]) {
                        while (!atomic_load(&rb_ready[slot])) wgpuDevicePoll(bt.device, true, &at[slot]);
                        const uint64_t *ts = wgpuBufferGetConstMappedRange(rb[slot], 0, 64);
                        if (ts) checksum += ts[0] ^ ts[1];
                        wgpuBufferUnmap(rb[slot]);
                        atomic_store(&rb_ready[slot], false);
                        rb_mapped[slot] = false;
                    }
                }

                if (!kind->renderer) {
                    struct { float time; uint32_t steps; float pad[2]; } u = {(float)f, steps, {0}};
                    wgpuQueueWriteBuffer(bt.queue, ub, 0, &u, sizeof u);
                    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
                    if (sims) {
                        WGPUComputePassEncoder cp = wgpuCommandEncoderBeginComputePass(enc, NULL);
                        wgpuComputePassEncoderSetPipeline(cp, sim);
                        wgpuComputePassEncoderSetBindGroup(cp, 0, sim_g, 0, NULL);
                        for (uint32_t i = 0; i < sims; i++) wgpuComputePassEncoderDispatchWorkgroups(cp, 1024, 1, 1);
                        wgpuComputePassEncoderEnd(cp);
                        wgpuComputePassEncoderRelease(cp);
                    }
                    WGPURenderPassColorAttachment ca = {.view = cv, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store};
                    WGPURenderPassDepthStencilAttachment da = {.view = dv, .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Discard, .depthClearValue = 1};
                    WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){
                        .colorAttachmentCount = 1, .colorAttachments = &ca, .depthStencilAttachment = &da});
                    wgpuRenderPassEncoderSetBindGroup(rp, 0, draw_g, 0, NULL);
                    if (grids) {
                        wgpuRenderPassEncoderSetPipeline(rp, pipes_hdr[0]);
                        wgpuRenderPassEncoderSetVertexBuffer(rp, 0, vb, 0, WGPU_WHOLE_SIZE);
                        wgpuRenderPassEncoderSetIndexBuffer(rp, ib, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
                        wgpuRenderPassEncoderDrawIndexed(rp, n, grids, 0, 0, 0);
                    }
                    if (kind->full) {
                        wgpuRenderPassEncoderSetPipeline(rp, pipes_hdr[1]);
                        wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
                    }
                    wgpuRenderPassEncoderEnd(rp);
                    wgpuRenderPassEncoderRelease(rp);
                    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, NULL);
                    at[slot] = wgpuQueueSubmitForIndex(bt.queue, 1, &cb);
                    wgpuCommandBufferRelease(cb);
                    wgpuCommandEncoderRelease(enc);
                } else {
                    WGPUSurfaceTexture st = {0};
                    WGPUTextureView target_view = cv;
                    WGPURenderPipeline rpipe = pipes_hdr[2];
                    if (kind->use_surface) {
                        wgpuSurfaceGetCurrentTexture(surface, &st);
                        if (!st.texture || (st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal && st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal)) {
                            if (st.texture) wgpuTextureRelease(st.texture);
                            if (pool) pool_pop(pool);
                            fprintf(stderr, "surface acquire failed (status %d), skipping %s\n", (int)st.status, kind->name);
                            surface_failed = true;
                            break;
                        }
                        target_view = wgpuTextureCreateView(st.texture, NULL);
                        rpipe = pipe_bgra_blend;
                    }

                    for (uint32_t sub = 0; sub < kind->submits; sub++) {
                        for (uint32_t u_i = 0; u_i < UNIFORMS; u_i++) {
                            struct { float time; uint32_t steps; float pad[2]; uint32_t extra[60]; } ud = {
                                (float)f + (float)(sub * UNIFORMS + u_i) * 0.01f, steps, {0}, {0}};
                            wgpuQueueWriteBuffer(bt.queue, ubs[u_i], 0, &ud, sizeof ud);
                        }
                        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
                        WGPURenderPassColorAttachment ca = {
                            .view = target_view,
                            .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
                            .loadOp = sub == 0 ? WGPULoadOp_Clear : WGPULoadOp_Load,
                            .storeOp = WGPUStoreOp_Store,
                        };
                        WGPURenderPassDepthStencilAttachment da = {
                            .view = dv,
                            .depthLoadOp = sub == 0 ? WGPULoadOp_Clear : WGPULoadOp_Load,
                            .depthStoreOp = sub + 1 < kind->submits ? WGPUStoreOp_Store : WGPUStoreOp_Discard,
                            .depthClearValue = 1,
                        };
                        WGPUPassTimestampWrites tsw = {
                            .querySet = qs,
                            .beginningOfPassWriteIndex = slot * TS_PER_SLOT + sub * 2,
                            .endOfPassWriteIndex = slot * TS_PER_SLOT + sub * 2 + 1,
                        };
                        WGPURenderPassDescriptor rpd = {
                            .colorAttachmentCount = 1,
                            .colorAttachments = &ca,
                            .depthStencilAttachment = &da,
                            .timestampWrites = qs ? &tsw : NULL,
                        };
                        WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &rpd);
                        wgpuRenderPassEncoderSetPipeline(rp, rpipe);
                        for (uint32_t d = 0; d < kind->draws_per_submit; d++) {
                            wgpuRenderPassEncoderSetBindGroup(rp, 0, ub_bg[d % UNIFORMS], 0, NULL);
                            wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
                        }
                        wgpuRenderPassEncoderEnd(rp);
                        wgpuRenderPassEncoderRelease(rp);
                        if (sub + 1 == kind->submits) {
                            if (qs) {
                                wgpuCommandEncoderResolveQuerySet(enc, qs, slot * TS_PER_SLOT, kind->submits * 2, qbuf, (uint64_t)slot * RB_BYTES);
                                wgpuCommandEncoderCopyBufferToBuffer(enc, qbuf, (uint64_t)slot * RB_BYTES, rb[slot], 0, 64);
                            } else {
                                wgpuCommandEncoderCopyBufferToBuffer(enc, fb_src, 0, rb[slot], 0, 64);
                            }
                        }
                        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, NULL);
                        at[slot] = wgpuQueueSubmitForIndex(bt.queue, 1, &cb);
                        wgpuCommandBufferRelease(cb);
                        wgpuCommandEncoderRelease(enc);
                    }

                    if (kind->use_surface) {
                        wgpuSurfacePresent(surface);
                        wgpuTextureViewRelease(target_view);
                        wgpuTextureRelease(st.texture);
                    }

                    wgpuBufferMapAsync(rb[slot], WGPUMapMode_Read, 0, 64, (WGPUBufferMapCallbackInfo){
                        .mode = WGPUCallbackMode_AllowProcessEvents,
                        .callback = on_rb_map,
                        .userdata1 = &rb_ready[slot],
                    });
                    rb_mapped[slot] = true;
                }

                if (pool) pool_pop(pool);

                double now = bt_now_ms();
                if (f == warmup - 1) {
                    last = t_measure_start = now;
                } else if (f >= warmup) {
                    double dt = now - last;
                    ms[measured++] = dt;
                    if (dt > max_ms[slots - 1]) max_ms[slots - 1] = dt;
                    last = now;
                }
            }

            wgpuDevicePoll(bt.device, true, NULL);
            if (kind->renderer) {
                for (int s = 0; s < slots; s++) {
                    if (rb_mapped[s]) {
                        while (!atomic_load(&rb_ready[s])) wgpuDevicePoll(bt.device, true, NULL);
                        wgpuBufferUnmap(rb[s]);
                        atomic_store(&rb_ready[s], false);
                        rb_mapped[s] = false;
                    }
                }
            }

            if (!surface_failed && measured > 0) {
                mean_ms[slots - 1] = (last - t_measure_start) / (double)measured;
                qsort(ms, measured, sizeof *ms, by_value);
                median_ms[slots - 1] = ms[measured / 2];
                counts[slots - 1] = measured;
            }
            free(ms);
        }

        if (surface_failed) continue;
        printf("{\"kind\":\"%s\",\"ms_waiting\":%.3f,\"ms_two_in_flight\":%.3f,\"ms_three_in_flight\":%.3f,"
               "\"mean\":[%.3f,%.3f,%.3f],\"max\":[%.3f,%.3f,%.3f],\"frames\":[%u,%u,%u]}\n",
               kind->name, median_ms[0], median_ms[1], median_ms[2],
               mean_ms[0], mean_ms[1], mean_ms[2],
               max_ms[0], max_ms[1], max_ms[2],
               counts[0], counts[1], counts[2]);
        if (median_ms[1] > median_ms[0] * 1.15 || median_ms[2] > median_ms[0] * 1.15) slower++;
        fflush(stdout);
    }

    (void)checksum;
    if (surface) { wgpuSurfaceUnconfigure(surface); wgpuSurfaceRelease(surface); }
    layer_release(layer);
    if (slower) printf("%d kinds are slower with more frames in flight\n", slower);
    return bt_errors() || slower ? 1 : 0;
}
