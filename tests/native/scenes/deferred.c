/* A city at night: four-target G-buffer, SSAO with noise and blur, 1024 lights culled per tile in compute with
 * atomics and workgroup memory, compute lighting, temporal anti-aliasing with motion vectors, bloom, tone mapping. */
#include "../common/a_util.h"
#include <stddef.h>

typedef struct {
    BtMat4 view_proj, inv, now, before, view, proj, inv_proj;
    float eye[4], moon[4], size[2], time;
    uint32_t lights;
    float jitter[2], blend, pad;
} Frame;
typedef struct { float pos[3], radius, color[3], pad; } Light;
typedef struct { float pos[3], yaw, scale[3], pad, prev[3], prev_yaw; uint8_t color[4]; uint32_t kind, seed; } Inst;
_Static_assert(sizeof(Frame) == 512 && sizeof(Light) == 32 && sizeof(Inst) == 60, "layouts match the shader");

enum { GROUND, TOWER, PLAIN, CAR, GLOW, LEAVES };                                /* fragment kinds */
enum { M_GROUND, M_CUBE, M_BOX, M_CAR, M_POST, M_LEAVES, M_BALL, MESHES };
enum { MAX_INST = 20000, LIGHTS = 1024, CANDIDATES = 4096 };
#define PITCH 48.0f
static Inst inst[MESHES][MAX_INST];
static uint32_t count[MESHES];
static uint32_t rng = 99;
static float rnd(void) { return bt_randf(&rng); }

static Inst *put(int mesh, AV3 p, float yaw, AV3 s, uint32_t rgb, uint32_t kind, uint32_t seed) {
    if (count[mesh] == MAX_INST) { fprintf(stderr, "too many instances\n"); exit(2); }
    Inst *i = &inst[mesh][count[mesh]++];
    *i = (Inst){{p.x, p.y, p.z}, yaw, {s.x, s.y, s.z}, 0, {p.x, p.y, p.z}, yaw, {(uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb, 255}, kind, seed};
    return i;
}
static void paint(AMesh *m, uint32_t from, float u) { for (uint32_t i = from; i < m->nv; i++) m->v[i].u = u; }
static AMesh car_mesh(void) {
    AMesh m = {0}, b = a_mesh_box(a_v(0.95f, 0.36f, 2.2f), 0.16f, 3, 0);
    a_mesh_append(&m, &b, a_trs(a_v(0, 0.66f, 0), 0, 0, a_v(1, 1, 1)));
    uint32_t mark = m.nv;
    a_mesh_free(&b);
    b = a_mesh_box(a_v(0.8f, 0.34f, 1.15f), 0.22f, 3, 0);
    a_mesh_append(&m, &b, a_trs(a_v(0, 1.18f, -0.15f), 0, 0, a_v(1, 1, 1)));
    a_mesh_free(&b);
    static const float wheel[][2] = {{0, -0.12f}, {0.34f, -0.12f}, {0.34f, 0.12f}, {0, 0.12f}};
    b = a_mesh_lathe(wheel, 4, 16, 1, 0, 0, 0);
    for (int i = 0; i < 4; i++) {
        BtMat4 t = {{0, 1, 0, 0, i & 1 ? 1 : -1.0f, 0, 0, 0, 0, 0, i & 1 ? -1 : 1.0f, 0, i & 1 ? 0.86f : -0.86f, 0.34f, i & 2 ? 1.4f : -1.4f, 1}};
        a_mesh_append(&m, &b, t);
    }
    a_mesh_free(&b);
    paint(&m, mark, 10);
    for (int i = 0; i < 4; i++) {
        mark = m.nv;
        b = a_mesh_box(a_v(0.22f, 0.09f, 0.04f), 0, 0, 0);
        a_mesh_append(&m, &b, a_trs(a_v(i & 1 ? 0.62f : -0.62f, 0.74f, i & 2 ? 2.2f : -2.2f), 0, 0, a_v(1, 1, 1)));
        a_mesh_free(&b);
        paint(&m, mark, i & 2 ? 20 : 30.0f);
    }
    return m;
}

typedef struct { float lane, start, speed; uint32_t index; } Car;
static Car cars[200];
static uint32_t ncars;
static Light fixed_lights[CANDIDATES];
static uint32_t nfixed;
static void light(AV3 p, float r, float cr, float cg, float cb) {
    if (nfixed == CANDIDATES) { fprintf(stderr, "too many lights\n"); exit(2); }
    fixed_lights[nfixed++] = (Light){{p.x, p.y, p.z}, r, {cr, cg, cb}, 0};
}

static float light_key(const Light *l) { float dx = l->pos[0], dz = l->pos[2] - 20; return dx * dx * 1.5f + dz * dz; }
static int nearer(const void *a, const void *b) {
    float ka = light_key(a), kb = light_key(b);
    return ka != kb ? (ka > kb) - (ka < kb) : memcmp(a, b, sizeof(Light));     /* the same order with any qsort */
}

static void build(void) {
    put(M_GROUND, a_v(0, 0, 0), 0, a_v(1, 1, 1), 0x808080, GROUND, 0);
    static const uint32_t FACADE[6] = {0x5a5550, 0x6a5a4c, 0x46505a, 0x73706a, 0x4c4440, 0x58606a};
    static const uint32_t PAINT[8] = {0xb01818, 0x1c3c8c, 0xc8c8cc, 0x181a1e, 0xc87a10, 0x2a6a4a, 0x808890, 0x5a1a50};
    for (int bz = -13; bz <= 3; bz++) for (int bx = -7; bx <= 6; bx++) {
        float cx = ((float)bx + 0.5f) * PITCH, cz = ((float)bz + 0.5f) * PITCH;
        float inner = PITCH / 2 - 8 - 4.5f;    /* half size of the buildable square */
        bool park = bx == 0 && bz == -1;
        float core = expf(-(cx * cx + (cz + 260) * (cz + 260)) / 40000);
        if (park) {
            for (int i = 0; i < 26; i++) {
                float x = cx + (rnd() * 2 - 1) * inner, z = cz + (rnd() * 2 - 1) * inner, s = 1.3f + rnd();
                put(M_POST, a_v(x, 0, z), 0, a_v(2.4f, 0.55f, 2.4f), 0x3a2a1c, PLAIN, 0);
                put(M_LEAVES, a_v(x, 3 + s, z), rnd() * 6, a_v(s * 1.5f, s * 1.6f, s * 1.5f), 0x3e6a2a, LEAVES, 0);
            }
        } else for (int q = 0; q < 4; q++) {
            float lot = inner / 2, x = cx + (q & 1 ? lot : -lot), z = cz + (q & 2 ? lot : -lot);
            float h = 9 + 20 * rnd() + 85 * core * rnd(), w = lot - 0.4f - rnd() * 1.1f, d = lot - 0.4f - rnd() * 1.1f;
            uint32_t seed = bt_rand(&rng) & 0xffff, tone = FACADE[seed % 6];
            put(M_CUBE, a_v(x, h / 2, z), 0, a_v(w, h / 2, d), tone, TOWER, seed);
            put(M_BOX, a_v(x, h + 0.25f, z), 0, a_v(w + 0.25f, 0.3f, d + 0.25f), 0x6a665e, PLAIN, 0);
            if (h > 30) {
                float h2 = 4 + 10 * rnd();
                put(M_CUBE, a_v(x, h + h2 / 2, z), 0, a_v(w * 0.65f, h2 / 2, d * 0.65f), tone, TOWER, seed);
                put(M_POST, a_v(x, h + h2, z), 0, a_v(1.6f, 1.3f, 1.6f), 0x808890, PLAIN, 0);
                put(M_BALL, a_v(x, h + h2 + 9, z), 0, a_v(0.35f, 0.35f, 0.35f), 0xff2010, GLOW, 14);
            } else for (int i = 0; i < 3; i++)
                put(M_BOX, a_v(x + (rnd() - 0.5f) * w, h + 1, z + (rnd() - 0.5f) * d), rnd(), a_v(0.6f + rnd(), 0.8f, 0.6f + rnd()), 0x8a8a88, PLAIN, 0);
            if (rnd() < 0.75f && abs(bx * 2 + 1) < 6) {    /* vertical neon sign on the street side */
                float side = q & 1 ? 1.0f : -1.0f, sx = x + side * (w + 0.55f), sy = 6.5f + 3 * rnd(), hue = rnd();
                float cr = 0.5f + 0.5f * cosf(6.283f * hue), cg = 0.5f + 0.5f * cosf(6.283f * (hue + 0.33f)), cb = 0.5f + 0.5f * cosf(6.283f * (hue + 0.67f));
                uint32_t rgb = (uint32_t)(cr * 255) << 16 | (uint32_t)(cg * 255) << 8 | (uint32_t)(cb * 255);
                put(M_BOX, a_v(sx, sy, z), 0, a_v(0.5f, 2.2f, 0.12f), rgb, GLOW, 6);
                light(a_v(sx + side * 0.7f, sy, z), 13, 22 * cr, 22 * cg, 22 * cb);
            }
        }
        for (int s = 0; s < 4; s++) for (int k = 0; k < 3; k++) {
            /* lamps along the pavement of all four sides, trees between them */
            float o = ((float)k - 1) * 11, e = PITCH / 2 - 8 - 1.0f;
            float x = cx + (s == 0 ? -e : s == 1 ? e : o), z = cz + (s == 2 ? -e : s == 3 ? e : o);
            float dx = s == 0 ? -1.0f : s == 1 ? 1.0f : 0, dz = s == 2 ? -1.0f : s == 3 ? 1.0f : 0;
            put(M_POST, a_v(x, 0, z), 0, a_v(1, 1, 1), 0x30343a, PLAIN, 0);
            put(M_BOX, a_v(x + dx * 0.9f, 5.9f, z + dz * 0.9f), 0, a_v(0.12f + 0.9f * fabsf(dx), 0.07f, 0.12f + 0.9f * fabsf(dz)), 0x30343a, PLAIN, 0);
            put(M_BOX, a_v(x + dx * 1.7f, 5.78f, z + dz * 1.7f), 0, a_v(0.35f, 0.06f, 0.35f), 0xffc070, GLOW, 12);
            light(a_v(x + dx * 1.8f, 5.5f, z + dz * 1.8f), 15, 30, 18.5f, 9.0f);
            float tx = x + (s < 2 ? 0 : 5.5f), tz = z + (s < 2 ? 5.5f : 0);
            if (k < 2) {
                float r = 1.0f + 0.5f * rnd();
                put(M_POST, a_v(tx, 0, tz), 0, a_v(1.7f, 0.42f, 1.7f), 0x3a2a1c, PLAIN, 0);
                put(M_LEAVES, a_v(tx, 2.4f + r, tz), rnd() * 6, a_v(r * 1.25f, r * 1.3f, r * 1.25f), 0x446e2c, LEAVES, 0);
            }
            if (s < 2 && rnd() < 0.7f) put(M_CAR, a_v(x + dx * 2.2f, 0, z + 5.0f), 0, a_v(1, 1, 1), PAINT[bt_rand(&rng) % 8], CAR, 0);
        }
    }
    for (int road = -2; road <= 2; road++) for (int k = 0; k < 40; k++) {
        bool up = k & 1;
        Car *c = &cars[ncars++];
        *c = (Car){(float)road * PITCH + (up ? 1.9f : -1.9f), (float)(k / 2) * 21 + 9 * rnd(), up ? -11.0f : 11.0f, count[M_CAR]};
        put(M_CAR, a_v(0, 0, 0), up ? A_PI : 0, a_v(1, 1, 1), PAINT[bt_rand(&rng) % 8], CAR, 0);
    }
    qsort(fixed_lights, nfixed, sizeof *fixed_lights, nearer);
    if (nfixed > LIGHTS - 2 * ncars) nfixed = LIGHTS - 2 * ncars;
}

static float halton(uint32_t i, uint32_t b) { float f = 1, r = 0; for (; i; i /= b) { f /= (float)b; r += f * (float)(i % b); } return r; }

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1920, 1080, 30, 1);
    Bt bt = bt_open();
    const WGPUTextureFormat HDR = WGPUTextureFormat_RGBA16Float, U8 = WGPUTextureFormat_RGBA8Unorm, DEPTH = WGPUTextureFormat_Depth32Float, R8 = WGPUTextureFormat_R8Unorm, SRGB = WGPUTextureFormat_RGBA8UnormSrgb;
    const WGPUTextureUsage TS = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding;
    const uint32_t W = a.width, H = a.height;

    AGeo geo = {0};
    static const float post[][2] = {{0.16f, 0}, {0.16f, 0.5f}, {0.07f, 0.7f}, {0.05f, 6.0f}, {0, 6.0f}};
    a_geo_add(&geo, a_mesh_plane(720, 40, 1));
    a_geo_add(&geo, a_mesh_box(a_v(1, 1, 1), 0, 0, 1));
    a_geo_add(&geo, a_mesh_box(a_v(1, 1, 1), 0.08f, 1, 0));
    a_geo_add(&geo, car_mesh());
    a_geo_add(&geo, a_mesh_lathe(post, 5, 10, 1, 0, 0, 0));
    a_geo_add(&geo, a_mesh_rock(5, 20, 12));
    a_geo_add(&geo, a_mesh_sphere(1, 16, 8, 1, 1));
    a_geo_upload(&bt, &geo);
    build();

    uint64_t inst_off[MESHES], total = 0, tris = 0;
    for (int i = 0; i < MESHES; i++) { inst_off[i] = total; total += count[i] * sizeof(Inst); tris += (uint64_t)count[i] * geo.sub[i].index_count / 3; }
    WGPUBuffer inst_b = bt_buffer(&bt, "instances", total, WGPUBufferUsage_Vertex, NULL);
    for (int i = 0; i < MESHES; i++) wgpuQueueWriteBuffer(bt.queue, inst_b, inst_off[i], inst[i], count[i] * sizeof(Inst));

    /* ---- targets ---- */
    static const WGPUTextureFormat GFMT[4] = {WGPUTextureFormat_RGBA8Unorm, WGPUTextureFormat_RGB10A2Unorm, WGPUTextureFormat_RG16Float, WGPUTextureFormat_RGBA16Float};
    WGPUTextureView g_v[4], ao_v[2], hist_v[2];
    for (int i = 0; i < 4; i++) g_v[i] = a_view_all(bt_texture(&bt, "gbuffer", W, H, 1, 1, 1, GFMT[i], TS));
    WGPUTextureView depth_v = a_view_all(bt_texture(&bt, "depth", W, H, 1, 1, 1, DEPTH, TS));
    for (int i = 0; i < 2; i++) ao_v[i] = a_view_all(bt_texture(&bt, "ao", W, H, 1, 1, 1, R8, TS));
    for (int i = 0; i < 2; i++) hist_v[i] = a_view_all(bt_texture(&bt, "history", W, H, 1, 1, 1, HDR, TS));
    WGPUTextureView lit_v = a_view_all(bt_texture(&bt, "lit", W, H, 1, 1, 1, HDR, WGPUTextureUsage_StorageBinding | WGPUTextureUsage_TextureBinding));
    WGPUTexture out = bt_texture(&bt, "output", W, H, 1, 1, 1, SRGB, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUTextureView out_v = a_view_all(out);

    WGPUTexture noise = bt_texture(&bt, "ssao noise", 4, 4, 1, 1, 1, U8, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst);
    uint8_t px4[64];
    static const uint8_t ORDER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    for (int i = 0; i < 16; i++) {
        float w = 2 * A_PI * (float)ORDER[i] / 16;
        px4[i * 4] = (uint8_t)lrintf(127.5f + 127 * cosf(w)); px4[i * 4 + 1] = (uint8_t)lrintf(127.5f + 127 * sinf(w)); px4[i * 4 + 2] = 0; px4[i * 4 + 3] = 255;
    }
    wgpuQueueWriteTexture(bt.queue, &(WGPUTexelCopyTextureInfo){.texture = noise, .aspect = WGPUTextureAspect_All}, px4, 64, &(WGPUTexelCopyBufferLayout){.bytesPerRow = 16, .rowsPerImage = 4}, &(WGPUExtent3D){4, 4, 1});
    float kernel[16][4] = {{0}};
    for (uint32_t i = 0; i < 16; i++) {
        float z = 0.15f + 0.85f * halton(i + 1, 2), w = 2 * A_PI * halton(i + 1, 3), r = sqrtf(1 - z * z), k = (float)(i + 1) / 16;
        k = 0.1f + 0.9f * k * k;
        kernel[i][0] = r * cosf(w) * k; kernel[i][1] = r * sinf(w) * k; kernel[i][2] = z * k;
    }
    uint32_t tx = (W + 15) / 16, ty = (H + 15) / 16;
    WGPUBuffer kernel_b = bt_buffer(&bt, "kernel", sizeof kernel, WGPUBufferUsage_Uniform, kernel);
    WGPUBuffer frame_b = bt_buffer(&bt, "frame", sizeof(Frame), WGPUBufferUsage_Uniform, NULL);
    WGPUBuffer light_b = bt_buffer(&bt, "lights", LIGHTS * sizeof(Light), WGPUBufferUsage_Storage, NULL);
    WGPUBuffer tile_b = bt_buffer(&bt, "tile bits", (uint64_t)tx * ty * 128, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, NULL);
    WGPUBuffer stats_b = bt_buffer(&bt, "stats", 80, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, NULL);
    WGPUSampler linear = a_sampler(&bt, WGPUFilterMode_Linear, WGPUAddressMode_ClampToEdge, WGPUCompareFunction_Undefined, 1);

    /* ---- pipelines ---- */
    const WGPUShaderStage V = WGPUShaderStage_Vertex, F = WGPUShaderStage_Fragment, C = WGPUShaderStage_Compute;
    const WGPUTextureSampleType FL = WGPUTextureSampleType_Float, UF = WGPUTextureSampleType_UnfilterableFloat, DP = WGPUTextureSampleType_Depth;
    const WGPUTextureViewDimension D2 = WGPUTextureViewDimension_2D;
    WGPUShaderModule m = a_shader(&bt, "deferred", A_LIST(const char *, "a_common.wgsl", "deferred.wgsl", "deferred_light.wgsl"));
    WGPUBindGroupLayout frame_l = a_layout(&bt, "frame", A_LIST(WGPUBindGroupLayoutEntry, a_l_uniform(0, V | F | C, false, sizeof(Frame))));
    WGPUBindGroupLayout ssao_l = a_layout(&bt, "ssao", A_LIST(WGPUBindGroupLayoutEntry, a_l_tex(0, F, DP, D2), a_l_tex(1, F, UF, D2), a_l_tex(2, F, UF, D2), a_l_uniform(3, F, false, sizeof kernel)));
    WGPUBindGroupLayout blur_l = a_layout(&bt, "blur", A_LIST(WGPUBindGroupLayoutEntry, a_l_tex(0, F, DP, D2), a_l_tex(4, F, UF, D2)));
    WGPUBindGroupLayout cull_l = a_layout(&bt, "cull", A_LIST(WGPUBindGroupLayoutEntry, a_l_tex(0, C, DP, D2), a_l_storage(11, C, true), a_l_storage(12, C, false), a_l_storage(13, C, false)));
    WGPUBindGroupLayout light_l = a_layout(&bt, "light", A_LIST(WGPUBindGroupLayoutEntry, a_l_tex(0, C, DP, D2), a_l_tex(1, C, UF, D2), a_l_tex(4, C, UF, D2), a_l_tex(5, C, UF, D2), a_l_tex(6, C, UF, D2),
        a_l_storage(11, C, true), a_l_storage(14, C, true), a_l_store(15, HDR, D2)));
    WGPUBindGroupLayout taa_l = a_layout(&bt, "taa", A_LIST(WGPUBindGroupLayoutEntry, a_l_tex(0, F, DP, D2), a_l_tex(7, F, UF, D2), a_l_tex(8, F, UF, D2), a_l_tex(9, F, FL, D2), a_l_sampler(10, F, WGPUSamplerBindingType_Filtering)));
    WGPUPipelineLayout g_pl = a_pipeline_layout(&bt, 1, &frame_l), ssao_pl = a_pipeline_layout(&bt, A_LIST(WGPUBindGroupLayout, frame_l, ssao_l)), blur_pl = a_pipeline_layout(&bt, A_LIST(WGPUBindGroupLayout, frame_l, blur_l)),
        cull_pl = a_pipeline_layout(&bt, A_LIST(WGPUBindGroupLayout, frame_l, cull_l)), light_pl = a_pipeline_layout(&bt, A_LIST(WGPUBindGroupLayout, frame_l, light_l)), taa_pl = a_pipeline_layout(&bt, A_LIST(WGPUBindGroupLayout, frame_l, taa_l));

    static const WGPUVertexAttribute IA[5] = {
        {.format = WGPUVertexFormat_Float32x4, .offset = offsetof(Inst, pos), .shaderLocation = 4}, {.format = WGPUVertexFormat_Float32x4, .offset = offsetof(Inst, scale), .shaderLocation = 5},
        {.format = WGPUVertexFormat_Float32x4, .offset = offsetof(Inst, prev), .shaderLocation = 6}, {.format = WGPUVertexFormat_Unorm8x4, .offset = offsetof(Inst, color), .shaderLocation = 7},
        {.format = WGPUVertexFormat_Uint32x2, .offset = offsetof(Inst, kind), .shaderLocation = 8}};
    WGPUVertexBufferLayout vbl[2] = {A_VERTEX_LAYOUT, {.stepMode = WGPUVertexStepMode_Instance, .arrayStride = sizeof(Inst), .attributeCount = 5, .attributes = IA}};
    WGPUColorTargetState gt[4], ao_t = {.format = R8, .writeMask = WGPUColorWriteMask_Red}, hdr_t = {.format = HDR, .writeMask = WGPUColorWriteMask_All};
    for (int i = 0; i < 4; i++) gt[i] = (WGPUColorTargetState){.format = GFMT[i], .writeMask = WGPUColorWriteMask_All};
    WGPURenderPipeline g_p = a_pipeline(&bt, &(APipe){.label = "gbuffer", .module = m, .vs = "gbuffer_vs", .fs = "gbuffer_fs", .layout = g_pl, .nbuffers = 2, .buffers = vbl, .ntargets = 4, .targets = gt, .depth = DEPTH, .depth_write = true});
    WGPURenderPipeline ssao_p = a_pipeline(&bt, &(APipe){.label = "ssao", .module = m, .vs = "screen_vs", .fs = "ssao_fs", .layout = ssao_pl, .ntargets = 1, .targets = &ao_t});
    WGPURenderPipeline blur_p = a_pipeline(&bt, &(APipe){.label = "ao blur", .module = m, .vs = "screen_vs", .fs = "blur_fs", .layout = blur_pl, .ntargets = 1, .targets = &ao_t});
    WGPURenderPipeline taa_p = a_pipeline(&bt, &(APipe){.label = "taa", .module = m, .vs = "screen_vs", .fs = "taa_fs", .layout = taa_pl, .ntargets = 1, .targets = &hdr_t});
    WGPUComputePipeline cull_p = bt_compute(&bt, "cull lights", m, "cull_lights", cull_pl), light_p = bt_compute(&bt, "light", m, "light_pixels", light_pl);

    WGPUBindGroup frame_g = a_group(&bt, "frame", frame_l, A_LIST(WGPUBindGroupEntry, a_e_buf(0, frame_b, 0, sizeof(Frame))));
    WGPUBindGroup ssao_g = a_group(&bt, "ssao", ssao_l, A_LIST(WGPUBindGroupEntry, a_e_view(0, depth_v), a_e_view(1, g_v[1]), a_e_view(2, a_view_all(noise)), a_e_buf(3, kernel_b, 0, sizeof kernel)));
    WGPUBindGroup blur_g = a_group(&bt, "blur", blur_l, A_LIST(WGPUBindGroupEntry, a_e_view(0, depth_v), a_e_view(4, ao_v[0])));
    WGPUBindGroup cull_g = a_group(&bt, "cull", cull_l, A_LIST(WGPUBindGroupEntry, a_e_view(0, depth_v), a_e_buf(11, light_b, 0, WGPU_WHOLE_SIZE), a_e_buf(12, tile_b, 0, WGPU_WHOLE_SIZE), a_e_buf(13, stats_b, 0, WGPU_WHOLE_SIZE)));
    WGPUBindGroup light_g = a_group(&bt, "light", light_l, A_LIST(WGPUBindGroupEntry, a_e_view(0, depth_v), a_e_view(1, g_v[1]), a_e_view(4, ao_v[1]), a_e_view(5, g_v[0]), a_e_view(6, g_v[3]),
        a_e_buf(11, light_b, 0, WGPU_WHOLE_SIZE), a_e_buf(14, tile_b, 0, WGPU_WHOLE_SIZE), a_e_view(15, lit_v)));
    WGPUBindGroup taa_g[2], down_g[2], tone_g[2];
    APost post_fx = a_post_create(&bt, hist_v[0], W, H, SRGB, 1.25f, 0.8f);
    for (int i = 0; i < 2; i++) {   /* i: the history written this frame */
        taa_g[i] = a_group(&bt, "taa", taa_l, A_LIST(WGPUBindGroupEntry, a_e_view(0, depth_v), a_e_view(7, g_v[2]), a_e_view(8, lit_v), a_e_view(9, hist_v[1 - i]), a_e_sampler(10, linear)));
        a_post_source(&bt, &post_fx, hist_v[i], &down_g[i], &tone_g[i]);
    }

    AV3 moon = a_norm(a_v(0.33f, 0.42f, -1));
    BtMat4 before = a_identity();
    Light *lights = malloc(LIGHTS * sizeof *lights);
    uint64_t draws = 0;
    AFrames fr = {0};
    for (uint32_t frame = 0; frame < a.frames; frame++) {
        a_frame_begin(&bt, &fr);
        const float dt = 1 / 60.0f;
        float t = (float)frame * dt;
        AV3 eye = a_v(5.0f - 1.2f * sinf(t * 0.5f), 9.5f + 0.5f * sinf(t * 0.7f), 68 - 7 * t), at = a_v(-3.5f + 1.2f * sinf(t * 0.4f), 10, -60 - 7 * t);
        Frame f = {.view = bt_look_at(&eye.x, &at.x, (float[]){0, 1, 0}), .proj = bt_perspective(1.0f, (float)W / (float)H, 0.2f, 1200), .size = {(float)W, (float)H}, .time = t, .blend = frame ? 0.1f : 1};
        f.now = bt_mul(f.proj, f.view);
        f.before = frame ? before : f.now;
        before = f.now;
        f.jitter[0] = (halton(frame % 8 + 1, 2) - 0.5f) * 2 / (float)W;
        f.jitter[1] = (halton(frame % 8 + 1, 3) - 0.5f) * 2 / (float)H;
        f.proj.m[8] = -f.jitter[0];
        f.proj.m[9] = -f.jitter[1];
        f.view_proj = bt_mul(f.proj, f.view);
        f.inv = bt_inverse(f.view_proj);
        f.inv_proj = bt_inverse(f.proj);
        memcpy(f.eye, &eye, 12);
        memcpy(f.moon, &moon, 12);

        uint32_t nl = nfixed;
        memcpy(lights, fixed_lights, nl * sizeof *lights);
        for (uint32_t i = 0; i < ncars; i++) {
            Car *c = &cars[i];
            Inst *in = &inst[M_CAR][c->index];
            float span = 420, z = c->start + c->speed * t + 4200, dir = c->speed > 0 ? 1.0f : -1.0f;
            z = fmodf(z, span) - 340;
            in->pos[0] = in->prev[0] = c->lane;
            in->pos[2] = z;
            in->prev[2] = z - (frame ? c->speed * dt : 0);
            lights[nl++] = (Light){{c->lane, 0.75f, z + dir * 4.5f}, 13, {15, 14, 11.5f}, 0};
            lights[nl++] = (Light){{c->lane, 0.8f, z - dir * 2.9f}, 6, {7, 0.35f, 0.2f}, 0};
        }
        f.lights = nl;
        wgpuQueueWriteBuffer(bt.queue, frame_b, 0, &f, sizeof f);
        wgpuQueueWriteBuffer(bt.queue, light_b, 0, lights, nl * sizeof *lights);
        wgpuQueueWriteBuffer(bt.queue, inst_b, inst_off[M_CAR], inst[M_CAR], count[M_CAR] * sizeof(Inst));

        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        WGPURenderPassColorAttachment gc[4];
        for (int i = 0; i < 4; i++) gc[i] = a_color(g_v[i], NULL, WGPULoadOp_Clear, WGPUStoreOp_Store, 0, 0, 0, 0);
        WGPURenderPassDepthStencilAttachment da = {.view = depth_v, .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Store, .depthClearValue = 1};
        WGPURenderPassEncoder r = a_pass(e, "gbuffer", 4, gc, &da);
        wgpuRenderPassEncoderSetPipeline(r, g_p);
        wgpuRenderPassEncoderSetBindGroup(r, 0, frame_g, 0, NULL);
        wgpuRenderPassEncoderSetVertexBuffer(r, 0, geo.vb, 0, WGPU_WHOLE_SIZE);
        wgpuRenderPassEncoderSetIndexBuffer(r, geo.ib, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
        for (int i = MESHES - 1; i >= 0; i--) {
            wgpuRenderPassEncoderSetVertexBuffer(r, 1, inst_b, inst_off[i], count[i] * sizeof(Inst));
            wgpuRenderPassEncoderDrawIndexed(r, geo.sub[i].index_count, count[i], geo.sub[i].first_index, geo.sub[i].base_vertex, 0);
            draws++;
        }
        a_pass_end(r);
        struct { WGPUTextureView to; WGPURenderPipeline p; WGPUBindGroup g; } screen[2] = {{ao_v[0], ssao_p, ssao_g}, {ao_v[1], blur_p, blur_g}};
        for (int i = 0; i < 3; i++) {
            if (i == 2) {
                wgpuCommandEncoderClearBuffer(e, stats_b, 0, 80);
                WGPUComputePassEncoder cp = a_compute_pass(e, "lighting");
                wgpuComputePassEncoderSetBindGroup(cp, 0, frame_g, 0, NULL);
                wgpuComputePassEncoderSetPipeline(cp, cull_p);
                wgpuComputePassEncoderSetBindGroup(cp, 1, cull_g, 0, NULL);
                wgpuComputePassEncoderDispatchWorkgroups(cp, tx, ty, 1);
                wgpuComputePassEncoderSetPipeline(cp, light_p);
                wgpuComputePassEncoderSetBindGroup(cp, 1, light_g, 0, NULL);
                wgpuComputePassEncoderDispatchWorkgroups(cp, (W + 7) / 8, (H + 7) / 8, 1);
                a_compute_end(cp);
            }
            WGPURenderPassColorAttachment ca = a_color(i < 2 ? screen[i].to : hist_v[frame & 1], NULL, WGPULoadOp_Clear, WGPUStoreOp_Store, 1, 1, 1, 1);
            r = a_pass(e, i < 2 ? "ao" : "taa", 1, &ca, NULL);
            wgpuRenderPassEncoderSetPipeline(r, i < 2 ? screen[i].p : taa_p);
            wgpuRenderPassEncoderSetBindGroup(r, 0, frame_g, 0, NULL);
            wgpuRenderPassEncoderSetBindGroup(r, 1, i < 2 ? screen[i].g : taa_g[frame & 1], 0, NULL);
            wgpuRenderPassEncoderDraw(r, 3, 1, 0, 0);
            a_pass_end(r);
            draws++;
        }
        a_post_run(e, &post_fx, down_g[frame & 1], tone_g[frame & 1], out_v);
        draws += post_fx.mips;
        a_frame_end(&bt, &fr, e);
    }
    double cpu, wall;
    a_frames_done(&bt, &fr, &cpu, &wall);
    void *px = bt_read_texture(&bt, out, W, H, 4);
    bt_save_rgba8(&a, px, W, H);
    free(px);
    uint32_t *st = bt_read_buffer(&bt, stats_b, 0, 80);
    bt_save_raw(&a, "tile_stats", st, 80);
    printf("{\"info\":\"deferred\",\"lights\":%u,\"triangles\":%llu,\"light_tile_pairs\":%u,\"most_lights_in_a_tile\":%u,\"lit_tiles\":%u,\"sky_tiles\":%u}\n",
           nfixed + 2 * ncars, (unsigned long long)tris, st[0], st[1], st[2], st[3]);
    free(st);
    return bt_finish(&bt, "deferred", &a, cpu, wall, draws / a.frames, 2 + post_fx.mips);
}
