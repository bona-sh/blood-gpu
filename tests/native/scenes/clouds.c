/* Volumetric clouds around ray-marched mountains, with noise volumes made in compute and temporal
 * accumulation. --samples is the largest number of steps along a cloud ray. */
#include "../common/b_post.h"

typedef struct {
    BtMat4 to_world, previous;
    float eye[4], sun[4], sun_color[4], sky[3][4], layer[4], wind[4];
    uint32_t size[2], frame, steps;
} View;
#define HEIGHT_SIZE 4096u

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1920, 1080, 64, 256);
    Bt bt = bt_open();
    WGPUShaderModule m = bt_shader_file(&bt, "clouds.wgsl");
    const WGPUTextureUsage us = WGPUTextureUsage_StorageBinding | WGPUTextureUsage_TextureBinding;
    const uint32_t hw = (a.width + 1) / 2, hh = (a.height + 1) / 2;
    WGPUTexture shape = b_texture3d(&bt, "shape noise", 128, 128, 128, WGPUTextureFormat_RGBA8Unorm, us);
    WGPUTexture detail = b_texture3d(&bt, "detail noise", 32, 32, 32, WGPUTextureFormat_RGBA8Unorm, us);
    WGPUTexture heights = bt_texture(&bt, "heights", HEIGHT_SIZE, HEIGHT_SIZE, 1, 1, 1, WGPUTextureFormat_R32Float, us);
    WGPUTexture normals = bt_texture(&bt, "normals", HEIGHT_SIZE, HEIGHT_SIZE, 1, 1, 1, WGPUTextureFormat_RGBA8Snorm, us);
    WGPUTexture weather = bt_texture(&bt, "weather", 1024, 1024, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, us);
    WGPUTexture land = bt_texture(&bt, "land", a.width, a.height, 1, 1, 1, WGPUTextureFormat_RGBA16Float, us);
    WGPUTexture land_distance = bt_texture(&bt, "land distance", a.width, a.height, 1, 1, 1, WGPUTextureFormat_R32Float, us);
    WGPUTexture fresh = bt_texture(&bt, "fresh clouds", hw, hh, 1, 1, 1, WGPUTextureFormat_RGBA16Float, us);
    WGPUTexture fresh_distance = bt_texture(&bt, "cloud distance", hw, hh, 1, 1, 1, WGPUTextureFormat_R32Float, us);
    WGPUTexture history[2] = {bt_texture(&bt, "history a", a.width, a.height, 1, 1, 1, WGPUTextureFormat_RGBA16Float, us),
                              bt_texture(&bt, "history b", a.width, a.height, 1, 1, 1, WGPUTextureFormat_RGBA16Float, us)};
    WGPUTexture hdr = bt_texture(&bt, "hdr", a.width, a.height, 1, 1, 1, WGPUTextureFormat_RGBA16Float, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding);
#define VIEW(t) wgpuTextureCreateView(t, NULL)
    WGPUTextureView v_shape = VIEW(shape), v_detail = VIEW(detail), v_heights = VIEW(heights), v_normals = VIEW(normals), v_weather = VIEW(weather), v_land = VIEW(land),
                    v_land_distance = VIEW(land_distance), v_fresh = VIEW(fresh), v_fresh_distance = VIEW(fresh_distance), v_history[2] = {VIEW(history[0]), VIEW(history[1])}, v_hdr = VIEW(hdr);
    WGPUSampler repeat = b_sampler(&bt, WGPUAddressMode_Repeat, WGPUFilterMode_Linear, 1);
    WGPUSampler nearest = b_sampler(&bt, WGPUAddressMode_ClampToEdge, WGPUFilterMode_Nearest, 1);
    WGPUSampler clamp = b_sampler(&bt, WGPUAddressMode_ClampToEdge, WGPUFilterMode_Linear, 1);
    WGPUBuffer uniform = bt_buffer(&bt, "view", sizeof(View), WGPUBufferUsage_Uniform, NULL);

    WGPUConstantEntry steps[] = {{.key = bt_sv("MAX_STEPS"), .value = a.samples}, {.key = bt_sv("LIGHT_STEPS"), .value = 6}};
    WGPUComputePipeline p_shape = bt_compute(&bt, "shape", m, "make_shape", NULL), p_detail = bt_compute(&bt, "detail", m, "make_detail", NULL);
    WGPUComputePipeline p_height = bt_compute(&bt, "height", m, "make_height", NULL), p_normal = bt_compute(&bt, "normal", m, "make_normal", NULL);
    WGPUComputePipeline p_weather = bt_compute(&bt, "weather", m, "make_weather", NULL), p_terrain = bt_compute(&bt, "terrain", m, "terrain", NULL);
    WGPUComputePipeline p_clouds = b_compute_const(&bt, "clouds", m, "clouds", NULL, steps, 2), p_accumulate = bt_compute(&bt, "accumulate", m, "accumulate", NULL);
    WGPURenderPipeline p_composite = b_fullscreen(&bt, "composite", m, "composite_vs", "composite_fs", WGPUTextureFormat_RGBA16Float);

    WGPUBindGroup g_shape = B_CGROUP(&bt, p_shape, 0, B_TEX(3, v_shape)), g_detail = B_CGROUP(&bt, p_detail, 0, B_TEX(3, v_detail));
    WGPUBindGroup g_height = B_CGROUP(&bt, p_height, 0, B_TEX(4, v_heights)), g_normal = B_CGROUP(&bt, p_normal, 0, B_TEX(5, v_normals), B_TEX(7, v_heights));
    WGPUBindGroup g_weather = B_CGROUP(&bt, p_weather, 0, B_TEX(6, v_weather));
    WGPUBindGroup g_terrain = B_CGROUP(&bt, p_terrain, 0, B_BUF(0, uniform), B_SAMP(1, repeat), B_SAMP(2, nearest), B_TEX(7, v_heights), B_TEX(8, v_shape),
                                       B_TEX(9, v_detail), B_TEX(10, v_weather), B_TEX(11, v_normals), B_TEX(12, v_land), B_TEX(13, v_land_distance));
    WGPUBindGroup g_clouds = B_CGROUP(&bt, p_clouds, 0, B_BUF(0, uniform), B_SAMP(1, repeat), B_TEX(8, v_shape), B_TEX(9, v_detail), B_TEX(10, v_weather),
                                      B_TEX(12, v_fresh), B_TEX(13, v_fresh_distance), B_TEX(14, v_land_distance));
    WGPUBindGroup g_accumulate[2], g_composite[2];
    for (int i = 0; i < 2; i++) {
        g_accumulate[i] = B_CGROUP(&bt, p_accumulate, 0, B_BUF(0, uniform), B_TEX(12, v_history[i]), B_TEX(14, v_fresh_distance), B_TEX(15, v_fresh), B_TEX(16, v_history[1 - i]), B_SAMP(17, clamp), B_TEX(18, v_land_distance));
        g_composite[i] = B_RGROUP(&bt, p_composite, 0, B_TEX(15, v_land), B_TEX(16, v_history[i]));
    }
    BPost post = b_post_create(&bt, v_hdr, a.width, a.height, 1.0f, 0.08f, 0.6f, 1.08f);

    double cpu = 0, t0 = bt_now_ms();
    uint64_t dispatches = 0;
    BtMat4 last = {{0}};
    float last_eye[3] = {0};
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    b_dispatch(e, p_shape, &g_shape, 1, 32, 32, 32);
    b_dispatch(e, p_detail, &g_detail, 1, 8, 8, 8);
    b_dispatch(e, p_weather, &g_weather, 1, 128, 128, 1);
    b_submit(&bt, e);
    e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    b_dispatch(e, p_height, &g_height, 1, HEIGHT_SIZE / 8, HEIGHT_SIZE / 8, 1);
    b_dispatch(e, p_normal, &g_normal, 1, HEIGHT_SIZE / 8, HEIGHT_SIZE / 8, 1);
    b_submit(&bt, e);
    dispatches += 5;
    for (uint32_t f = 0; f < a.frames; f++) {
        double c0 = bt_now_ms();
        float t = f / 30.0f;
        View u = {.eye = {-3.0f + 0.10f * t, 2.95f + 0.01f * t, -9.0f + 0.16f * t, t}, .sun = {0.55f, 0.235f, 0.80f, 1}, .sun_color = {15.0f, 9.0f, 4.9f, 0},
                  .sky = {{0.10f, 0.25f, 0.68f, 0}, {0.74f, 0.70f, 0.74f, 0}, {0.40f, 0.40f, 0.46f, 0}}, .layer = {0.75f, 2.25f, 0.95f, 34.0f}, .wind = {0.05f, 0, 0.03f, 0},
                  .size = {a.width, a.height}, .frame = f, .steps = a.samples};
        BVec3 sun = b_norm(b_v3(u.sun[0], u.sun[1], u.sun[2]));
        memcpy(u.sun, &sun, 12);
        const float zero[3] = {0}, up[3] = {0, 1, 0}, at[3] = {0.02f + 0.012f * t, -0.115f, 1};
        BtMat4 proj = bt_perspective(0.80f, (float)a.width / a.height, 0.05f, 400), clip = bt_mul(proj, bt_look_at(zero, at, up));
        u.to_world = bt_inverse(clip);
        BtMat4 shift = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, u.eye[0] - last_eye[0], u.eye[1] - last_eye[1], u.eye[2] - last_eye[2], 1}};
        u.previous = f ? bt_mul(last, shift) : clip;
        last = clip;
        memcpy(last_eye, u.eye, 12);
        wgpuQueueWriteBuffer(bt.queue, uniform, 0, &u, sizeof u);

        e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        b_dispatch(e, p_terrain, &g_terrain, 1, (a.width + 7) / 8, (a.height + 7) / 8, 1);
        b_dispatch(e, p_clouds, &g_clouds, 1, (hw + 7) / 8, (hh + 7) / 8, 1);
        b_dispatch(e, p_accumulate, &g_accumulate[f & 1], 1, (a.width + 7) / 8, (a.height + 7) / 8, 1);
        dispatches += 3;
        WGPURenderPassEncoder r = b_begin_color(e, v_hdr, WGPULoadOp_Clear);
        wgpuRenderPassEncoderSetPipeline(r, p_composite);
        wgpuRenderPassEncoderSetBindGroup(r, 0, g_composite[f & 1], 0, NULL);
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
    return bt_finish(&bt, "clouds", &a, cpu / a.frames, wall / a.frames, a.frames * 2ull, dispatches + post.dispatches);
}
