/* A million compute-simulated particles drawn as additive HDR streaks with an indirect draw.
 * --samples is thousands of particles. PREFIX.particles.raw holds x, y, z, age of each. */
#include "../common/b_post.h"

typedef struct { float pos[3], strength, axis[3], swirl; } Attractor;
typedef struct {
    BtMat4 view_proj, view;
    float viewport[2], time, dt;
    uint32_t count, blocks;
    float focus, aperture;
    Attractor attractors[4];
    float palette[4][3][4];
} Frame;
enum { INIT, SIMULATE, CULL_COUNT, CULL_SCAN, CULL_WRITE, SPRITES, PIPES };
static const char *const ENTRIES[PIPES] = {"initialise", "simulate", "cull_count", "cull_scan", "cull_write", "build_sprites"};

static void fill_frame(Frame *u, const BtArgs *a, uint32_t f) {
    static const float palette[4][3][4] = {
        {{0.02f, 0.10f, 0.55f}, {0.10f, 0.55f, 1.00f}, {0.85f, 0.97f, 1.00f}},
        {{0.45f, 0.02f, 0.30f}, {1.00f, 0.16f, 0.34f}, {1.00f, 0.80f, 0.55f}},
        {{0.40f, 0.10f, 0.01f}, {1.00f, 0.46f, 0.08f}, {1.00f, 0.92f, 0.65f}},
        {{0.01f, 0.28f, 0.22f}, {0.10f, 0.85f, 0.55f}, {0.85f, 1.00f, 0.80f}}};
    float t = f / 60.0f, angle = 0.35f + 0.12f * t;
    float eye[3] = {9.2f * sinf(angle), 3.0f + 0.4f * sinf(0.3f * t), 9.2f * cosf(angle)}, at[3] = {0, -0.1f, 0}, up[3] = {0, 1, 0};
    u->view = bt_look_at(eye, at, up);
    u->view_proj = bt_mul(bt_perspective(0.72f, (float)a->width / a->height, 0.1f, 100), u->view);
    u->viewport[0] = (float)a->width;
    u->viewport[1] = (float)a->height;
    u->time = t;
    u->dt = 1 / 60.0f;
    u->count = a->samples * 1000;
    u->blocks = (u->count + 255) / 256;
    u->focus = 9.0f;
    u->aperture = 0.004f;
    for (int i = 0; i < 4; i++) {
        float b = i * 1.5707963f + 0.5f * t, r = 2.7f;
        BVec3 axis = b_norm(b_v3(sinf(b * 1.7f + i) * 0.7f, 1, cosf(b * 1.3f + 2 * i) * 0.7f));
        u->attractors[i] = (Attractor){{r * cosf(b), 0.9f * sinf(1.1f * t + 2.1f * i), r * sinf(b)}, 5.0f, {axis.x, axis.y, axis.z}, i & 1 ? -2.4f : 2.4f};
    }
    memcpy(u->palette, palette, sizeof palette);
}

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1920, 1080, 240, 1000);
    if (!a.samples || a.samples > 2000) { fprintf(stderr, "--samples is thousands of particles, 1 to 2000\n"); return 2; }
    const uint32_t n = a.samples * 1000, blocks = (n + 255) / 256;
    Bt bt = bt_open();
    WGPUShaderModule m = bt_shader_file(&bt, "particles.wgsl");
    WGPUComputePipeline p[PIPES];
    WGPUConstantEntry noise[] = {{.key = bt_sv("NOISE_SCALE"), .value = 0.55}, {.key = bt_sv("NOISE_SPEED"), .value = 1.35}};
    for (int i = 0; i < PIPES; i++) p[i] = b_compute_const(&bt, ENTRIES[i], m, ENTRIES[i], NULL, i == SIMULATE ? noise : NULL, i == SIMULATE ? 2 : 0);

    WGPUBuffer uniform = bt_buffer(&bt, "frame", sizeof(Frame), WGPUBufferUsage_Uniform, NULL);
    WGPUBuffer particles = bt_buffer(&bt, "particles", n * 32ull, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, NULL);
    WGPUBuffer counts = bt_buffer(&bt, "block counts", blocks * 4ull, WGPUBufferUsage_Storage, NULL);
    WGPUBuffer visible = bt_buffer(&bt, "visible", n * 4ull, WGPUBufferUsage_Storage, NULL);
    WGPUBuffer indirect = bt_buffer(&bt, "indirect", 32, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, NULL);
    /* Indirect arguments live in their own buffer: a dispatch cannot read its size from a buffer it also binds as writable. */
    WGPUBuffer args = bt_buffer(&bt, "indirect arguments", 32, WGPUBufferUsage_Indirect, NULL);
    WGPUBuffer sprites = bt_buffer(&bt, "sprites", n * 32ull, WGPUBufferUsage_Storage, NULL);

    WGPUBindGroup g[PIPES] = {
        B_CGROUP(&bt, p[INIT], 0, B_BUF(0, uniform), B_BUF(1, particles)),
        B_CGROUP(&bt, p[SIMULATE], 0, B_BUF(0, uniform), B_BUF(1, particles)),
        B_CGROUP(&bt, p[CULL_COUNT], 0, B_BUF(0, uniform), B_BUF(1, particles), B_BUF(2, counts)),
        B_CGROUP(&bt, p[CULL_SCAN], 0, B_BUF(0, uniform), B_BUF(2, counts), B_BUF(4, indirect)),
        B_CGROUP(&bt, p[CULL_WRITE], 0, B_BUF(0, uniform), B_BUF(1, particles), B_BUF(2, counts), B_BUF(3, visible)),
        B_CGROUP(&bt, p[SPRITES], 0, B_BUF(0, uniform), B_BUF(1, particles), B_BUF(3, visible), B_BUF(4, indirect), B_BUF(5, sprites))};

    WGPUTexture hdr = bt_texture(&bt, "hdr", a.width, a.height, 1, 1, 1, WGPUTextureFormat_RGBA16Float, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding);
    WGPUTextureView hdr_view = wgpuTextureCreateView(hdr, NULL);
    WGPUBlendState add = {.color = {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_One}, .alpha = {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_One}};
    WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA16Float, .blend = &add, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState fs = {.module = m, .entryPoint = bt_sv("sprite_fs"), .targetCount = 1, .targets = &ct};
    WGPURenderPipeline draw = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){.label = bt_sv("sprites"),
        .vertex = {.module = m, .entryPoint = bt_sv("sprite_vs")}, .primitive = {.topology = WGPUPrimitiveTopology_TriangleStrip},
        .multisample = {.count = 1, .mask = ~0u}, .fragment = &fs});
    WGPUBindGroup g_draw = B_RGROUP(&bt, draw, 0, B_BUF(0, sprites));
    BPost post = b_post_create(&bt, hdr_view, a.width, a.height, 2.6f, 0.25f, 0.6f, 1.15f);

    double cpu = 0, t0 = bt_now_ms();
    uint64_t dispatches = 0;
    for (uint32_t f = 0; f < a.frames; f++) {
        double c0 = bt_now_ms();
        Frame u;
        fill_frame(&u, &a, f);
        wgpuQueueWriteBuffer(bt.queue, uniform, 0, &u, sizeof u);
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        if (!f) { b_dispatch(e, p[INIT], &g[INIT], 1, blocks, 1, 1); dispatches++; }
        b_dispatch(e, p[SIMULATE], &g[SIMULATE], 1, blocks, 1, 1);
        b_dispatch(e, p[CULL_COUNT], &g[CULL_COUNT], 1, blocks, 1, 1);
        b_dispatch(e, p[CULL_SCAN], &g[CULL_SCAN], 1, 1, 1, 1);
        b_dispatch(e, p[CULL_WRITE], &g[CULL_WRITE], 1, blocks, 1, 1);
        wgpuCommandEncoderCopyBufferToBuffer(e, indirect, 0, args, 0, 32);
        WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
        wgpuComputePassEncoderSetPipeline(c, p[SPRITES]);
        wgpuComputePassEncoderSetBindGroup(c, 0, g[SPRITES], 0, NULL);
        wgpuComputePassEncoderDispatchWorkgroupsIndirect(c, args, 16);
        wgpuComputePassEncoderEnd(c);
        wgpuComputePassEncoderRelease(c);
        dispatches += 5;
        WGPURenderPassEncoder r = b_begin_color(e, hdr_view, WGPULoadOp_Clear);
        wgpuRenderPassEncoderSetPipeline(r, draw);
        wgpuRenderPassEncoderSetBindGroup(r, 0, g_draw, 0, NULL);
        wgpuRenderPassEncoderDrawIndirect(r, args, 0);
        wgpuRenderPassEncoderEnd(r);
        wgpuRenderPassEncoderRelease(r);
        b_post_run(&post, e);
        cpu += bt_now_ms() - c0;
        cpu += b_submit(&bt, e);
    }
    bt_wait(&bt);
    double wall = bt_now_ms() - t0;
    b_post_save(&bt, &post, &a);
    uint32_t *ind = bt_read_buffer(&bt, indirect, 0, 32);
    fprintf(stderr, "%u of %u particles drawn in the last frame\n", ind[1], n);
    float *all = bt_read_buffer(&bt, particles, 0, n * 32ull), *out = malloc(n * 16ull);
    bool finite = true;
    for (uint32_t i = 0; i < n; i++) {
        memcpy(out + i * 4, all + i * 8, 16);
        for (int k = 0; k < 4; k++) finite &= isfinite(out[i * 4 + k]);
    }
    bt_save_raw(&a, "particles", out, n * 16ull);
    if (!finite) fprintf(stderr, "a particle position is not finite\n");
    int status = bt_finish(&bt, "particles", &a, cpu / a.frames, wall / a.frames, a.frames * 2ull, dispatches + post.dispatches);
    return finite ? status : 1;
}
