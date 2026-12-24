/* Fire and smoke around a chrome ball on a 160 x 256 x 160 grid, ray-marched with self shadowing.
 * --samples is the number of red-black pressure iterations a step. */
#include "../common/b_post.h"

typedef struct {
    uint32_t size[3], frame;
    float dt, time, buoyancy, confinement, source[4], obstacle[4];
    BtMat4 to_world;
    float eye[4], key[4], key_color[4];
} Sim;
#define NX 160u
#define NY 256u
#define NZ 160u
#define GLOW_STEPS 8

static Bt bt;
static WGPUTextureView volume(const char *label, uint32_t w, uint32_t h, uint32_t d, WGPUTextureFormat f) {
    WGPUTexture t = b_texture3d(&bt, label, w, h, d, f, WGPUTextureUsage_StorageBinding | WGPUTextureUsage_TextureBinding);
    return wgpuTextureCreateView(t, NULL);
}
static uint64_t dispatches;
static void run(WGPUCommandEncoder e, WGPUComputePipeline p, WGPUBindGroup g) { b_dispatch(e, p, &g, 1, NX / 8, NY / 8, NZ / 4); dispatches++; }

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1920, 1080, 210, 24);
    bt = bt_open();
    WGPUShaderModule m = bt_shader_file(&bt, "fluid.wgsl");
    const WGPUTextureFormat half4 = WGPUTextureFormat_RGBA16Float, single = WGPUTextureFormat_R32Float;
    WGPUTextureView vel[3] = {volume("velocity a", NX, NY, NZ, half4), volume("velocity b", NX, NY, NZ, half4), volume("velocity c", NX, NY, NZ, half4)};
    WGPUTextureView field[2] = {volume("field a", NX, NY, NZ, half4), volume("field b", NX, NY, NZ, half4)};
    WGPUTextureView ahead = volume("advected", NX, NY, NZ, half4), back = volume("advected back", NX, NY, NZ, half4), curl = volume("curl", NX, NY, NZ, half4);
    WGPUTextureView divergence = volume("divergence", NX, NY, NZ, single), pressure = volume("pressure", NX, NY, NZ, single);
    WGPUTextureView light = volume("key light", NX / 2, NY / 2, NZ / 2, half4), emission = volume("emission", NX / 4, NY / 4, NZ / 4, half4);
    WGPUTextureView glow[2] = {volume("glow a", NX / 4, NY / 4, NZ / 4, half4), volume("glow b", NX / 4, NY / 4, NZ / 4, half4)};
    WGPUBuffer uniform = bt_buffer(&bt, "sim", sizeof(Sim), WGPUBufferUsage_Uniform, NULL);
    WGPUBuffer slabs = bt_buffer(&bt, "slabs", 8 * 32, WGPUBufferUsage_Storage, NULL), lamps = bt_buffer(&bt, "lamps", 8 * 32, WGPUBufferUsage_Storage, NULL);
    WGPUSampler s = b_sampler(&bt, WGPUAddressMode_ClampToEdge, WGPUFilterMode_Linear, 1);

    const WGPUConstantEntry reverse = {.key = bt_sv("DIRECTION"), .value = -1}, odd = {.key = bt_sv("PARITY"), .value = 1};
    WGPUComputePipeline p_advect = bt_compute(&bt, "advect", m, "advect", NULL), p_back = b_compute_const(&bt, "advect back", m, "advect", NULL, &reverse, 1);
    WGPUComputePipeline p_correct = bt_compute(&bt, "correct", m, "correct", NULL), p_curl = bt_compute(&bt, "curl", m, "curl", NULL);
    WGPUComputePipeline p_react = bt_compute(&bt, "react", m, "react", NULL), p_divergence = bt_compute(&bt, "divergence", m, "divergence", NULL);
    WGPUComputePipeline p_relax[2] = {bt_compute(&bt, "relax even", m, "relax", NULL), b_compute_const(&bt, "relax odd", m, "relax", NULL, &odd, 1)};
    WGPUComputePipeline p_project = bt_compute(&bt, "project", m, "project", NULL), p_key = bt_compute(&bt, "key light", m, "key_light", NULL);
    WGPUComputePipeline p_emission = bt_compute(&bt, "emission", m, "collect_emission", NULL), p_glow = bt_compute(&bt, "glow", m, "spread_glow", NULL);
    WGPUComputePipeline p_slabs = bt_compute(&bt, "slabs", m, "sum_slabs", NULL), p_lamps = bt_compute(&bt, "lamps", m, "make_lamps", NULL);
    WGPURenderPipeline p_view = b_fullscreen(&bt, "view", m, "view_vs", "view_fs", half4);

    /* A step reads velocity i, adds forces into i+1, projects into i+2 and advects back into i+1, which
     * the next step starts from. The other fields go a -> b -> a within one step. */
    WGPUBindGroup g_curl[3], g_react[3], g_divergence[3], g_relax[2], g_project[3], g_step[3][2][3];
    for (int i = 0; i < 3; i++) {
        WGPUTextureView now = vel[i], forced = vel[(i + 1) % 3], clean = vel[(i + 2) % 3];
        g_curl[i] = B_CGROUP(&bt, p_curl, 0, B_BUF(0, uniform), B_TEX(2, now), B_TEX(6, curl));
        g_react[i] = B_CGROUP(&bt, p_react, 0, B_BUF(0, uniform), B_TEX(2, now), B_TEX(3, field[0]), B_TEX(6, field[1]), B_TEX(7, forced), B_TEX(8, curl));
        g_divergence[i] = B_CGROUP(&bt, p_divergence, 0, B_BUF(0, uniform), B_TEX(2, forced), B_TEX(3, field[1]), B_TEX(9, divergence));
        g_project[i] = B_CGROUP(&bt, p_project, 0, B_BUF(0, uniform), B_TEX(2, forced), B_TEX(7, clean), B_TEX(12, pressure));
        for (int k = 0; k < 2; k++) {
            WGPUTextureView from = k ? field[1] : clean, to = k ? field[0] : forced;
            g_step[i][k][0] = B_CGROUP(&bt, p_advect, 0, B_BUF(0, uniform), B_SAMP(1, s), B_TEX(2, clean), B_TEX(3, from), B_TEX(6, ahead));
            g_step[i][k][1] = B_CGROUP(&bt, p_back, 0, B_BUF(0, uniform), B_SAMP(1, s), B_TEX(2, clean), B_TEX(3, ahead), B_TEX(6, back));
            g_step[i][k][2] = B_CGROUP(&bt, p_correct, 0, B_BUF(0, uniform), B_SAMP(1, s), B_TEX(2, clean), B_TEX(3, from), B_TEX(4, ahead), B_TEX(5, back), B_TEX(6, to));
        }
    }
    for (int i = 0; i < 2; i++) g_relax[i] = B_CGROUP(&bt, p_relax[i], 0, B_BUF(0, uniform), B_TEX(10, divergence), B_TEX(11, pressure));
    WGPUBindGroup g_key = B_CGROUP(&bt, p_key, 0, B_BUF(0, uniform), B_SAMP(1, s), B_TEX(3, field[0]), B_TEX(6, light));
    WGPUBindGroup g_emission = B_CGROUP(&bt, p_emission, 0, B_BUF(0, uniform), B_SAMP(1, s), B_TEX(3, field[0]), B_TEX(6, emission)), g_glow[2];
    for (int i = 0; i < 2; i++) g_glow[i] = B_CGROUP(&bt, p_glow, 0, B_TEX(14, glow[i]), B_TEX(15, emission), B_TEX(6, glow[1 - i]));
    WGPUBindGroup g_slabs = B_CGROUP(&bt, p_slabs, 0, B_TEX(15, emission), B_BUF(16, slabs));
    WGPUBindGroup g_lamps = B_CGROUP(&bt, p_lamps, 0, B_BUF(0, uniform), B_TEX(15, emission), B_BUF(16, slabs), B_BUF(17, lamps));
    WGPUTexture hdr = bt_texture(&bt, "hdr", a.width, a.height, 1, 1, 1, half4, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding);
    WGPUTextureView v_hdr = wgpuTextureCreateView(hdr, NULL);
    WGPUBindGroup g_view = B_RGROUP(&bt, p_view, 0, B_BUF(0, uniform), B_SAMP(1, s), B_TEX(3, field[0]), B_TEX(13, light), B_BUF(18, lamps), B_TEX(19, glow[0]));
    BPost post = b_post_create(&bt, v_hdr, a.width, a.height, 1.6f, 0.14f, 0.8f, 1.05f);

    double cpu = 0, t0 = bt_now_ms();
    for (uint32_t f = 0; f < a.frames; f++) {
        double c0 = bt_now_ms();
        float t = f / 60.0f, angle = 0.45f + 0.10f * t;
        Sim u = {.size = {NX, NY, NZ}, .frame = f, .dt = 1 / 60.0f, .time = t, .buoyancy = 300, .confinement = 12, .source = {80, 7, 80, 18}, .obstacle = {90, 70, 90, 19},
                 .key = {0.62f, 0.66f, -0.42f, 0.075f}, .key_color = {0.95f, 1.12f, 1.45f, 0}};
        BVec3 key = b_norm(b_v3(u.key[0], u.key[1], u.key[2]));
        memcpy(u.key, &key, 12);
        const float at[3] = {80, 104, 80}, up[3] = {0, 1, 0};
        u.eye[0] = at[0] + 400 * sinf(angle); u.eye[1] = 92; u.eye[2] = at[2] + 400 * cosf(angle);
        u.to_world = bt_inverse(bt_mul(bt_perspective(0.62f, (float)a.width / a.height, 1, 4000), bt_look_at(u.eye, at, up)));
        wgpuQueueWriteBuffer(bt.queue, uniform, 0, &u, sizeof u);

        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        const uint32_t i = f % 3;
        run(e, p_curl, g_curl[i]);
        run(e, p_react, g_react[i]);
        run(e, p_divergence, g_divergence[i]);
        for (uint32_t k = 0; k < 2 * a.samples; k++) b_dispatch(e, p_relax[k & 1], &g_relax[k & 1], 1, NX / 8, NY / 8, NZ / 8);
        dispatches += 2 * a.samples;
        run(e, p_project, g_project[i]);
        for (int k = 0; k < 2; k++) { run(e, p_advect, g_step[i][k][0]); run(e, p_back, g_step[i][k][1]); run(e, p_correct, g_step[i][k][2]); }
        cpu += bt_now_ms() - c0;
        cpu += b_submit(&bt, e);

        c0 = bt_now_ms();
        e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        b_dispatch(e, p_key, &g_key, 1, NX / 8, NY / 8, NZ / 8);
        b_dispatch(e, p_emission, &g_emission, 1, NX / 16, NY / 16, NZ / 16);
        for (int k = 0; k < GLOW_STEPS; k++) b_dispatch(e, p_glow, &g_glow[k & 1], 1, NX / 16, NY / 16, NZ / 16);
        wgpuCommandEncoderClearBuffer(e, slabs, 0, WGPU_WHOLE_SIZE);
        b_dispatch(e, p_slabs, &g_slabs, 1, NX / 16, NY / 16, NZ / 16);
        b_dispatch(e, p_lamps, &g_lamps, 1, 1, 1, 1);
        dispatches += 4 + GLOW_STEPS;
        WGPURenderPassEncoder r = b_begin_color(e, v_hdr, WGPULoadOp_Clear);
        wgpuRenderPassEncoderSetPipeline(r, p_view);
        wgpuRenderPassEncoderSetBindGroup(r, 0, g_view, 0, NULL);
        wgpuRenderPassEncoderDraw(r, 3, 1, 0, 0);
        wgpuRenderPassEncoderEnd(r);
        wgpuRenderPassEncoderRelease(r);
        b_post_run(&post, e);
        cpu += bt_now_ms() - c0;
        cpu += b_submit(&bt, e);
    }
    bt_wait(&bt);
    double wall = bt_now_ms() - t0;
    b_post_save(&bt, &post, &a);
    return bt_finish(&bt, "fluid", &a, cpu / a.frames, wall / a.frames, a.frames * 2ull, dispatches + post.dispatches);
}
