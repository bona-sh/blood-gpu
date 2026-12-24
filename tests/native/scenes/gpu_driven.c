/* A forest of 131072 instances that the GPU culls by itself: frustum and two-phase Hi-Z occlusion culling in
 * compute, level of detail, indirect and multi-indirect draws, render bundles, occlusion and timestamp queries,
 * a stencil outline, and sorted transparent orbs over a blended lake. */
#include "../common/a_util.h"
#include <stddef.h>

typedef struct { float pos[3], scale, yaw; uint32_t kind, tint; float shade; } Inst;
typedef struct { uint32_t index_count, first_index; int32_t base_vertex; float radius, middle, pad[3]; } Mesh;
typedef struct { BtMat4 view; float planes[6][4], eye[4], proj[4], lod[4]; uint32_t count, phase, occlusion, groups; } Cull;
typedef struct { BtMat4 view_proj, inv; float eye[4], sun[4], params[4]; } Frame;
typedef struct { float pos[3], radius, color[4]; } Orb;
_Static_assert(sizeof(Inst) == 32 && sizeof(Mesh) == 32 && sizeof(Cull) == 224 && sizeof(Frame) == 176, "layouts match the shaders");

enum { COUNT = 131072, GROUPS = COUNT / 256, KINDS = 4, BUCKETS = 12, TOWERS = 12, BALLOONS = 12, MARKS = TOWERS + BALLOONS, ORBS = 240, MAP = 2048, TILES = 16, HIZ_W = 1024, HIZ_H = 512, HIZ_MIPS = 10 };
#define HALF 640.0f
#define WATER 0.0f

static float hash2(int x, int y) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ h >> 13) * 1274126177u;
    return (float)((h ^ h >> 16) >> 8) / 16777216.0f;
}
static float noise2(float x, float y) {
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float fx = x - (float)ix, fy = y - (float)iy;
    fx = fx * fx * fx * (fx * (fx * 6 - 15) + 10); fy = fy * fy * fy * (fy * (fy * 6 - 15) + 10);
    float a = hash2(ix, iy), b = hash2(ix + 1, iy), c = hash2(ix, iy + 1), d = hash2(ix + 1, iy + 1);
    return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
}
static float smooth(float a, float b, float x) { float t = fmaxf(0, fminf(1, (x - a) / (b - a))); return t * t * (3 - 2 * t); }
static float ground(float x, float z) {
    float h = 0, amp = 1, f = 1 / 230.0f, ridge = 0;
    for (int o = 0; o < 6; o++) {
        float n = noise2(x * f + 31.7f * (float)o, z * f + 11.3f * (float)o);
        h += amp * (n - 0.5f);
        ridge += amp * (1 - fabsf(2 * n - 1));
        amp *= 0.46f; f *= 2.05f;
    }
    float far = smooth(-60, -560, z) + 0.8f * smooth(260, 620, fabsf(x));
    float d = ((x - 25) * (x - 25) / 1.7f + (z - 250) * (z - 250)) / (105 * 105.0f);
    return 13 + 46 * h + far * (18 + 74 * ridge * 0.75f) - 27 * expf(-d);
}

static void paint(AMesh *m, uint32_t from, float mat, float y0, float y1) {
    for (uint32_t i = from; i < m->nv; i++) { m->v[i].u = mat; m->v[i].v = fmaxf(0, fminf(1, (m->v[i].p.y - y0) / (y1 - y0))); }
}
static void add(AMesh *m, AMesh part, AV3 at, AV3 scale, float mat, float y0, float y1) {
    uint32_t from = m->nv;
    a_mesh_append(m, &part, a_trs(at, 0, 0, scale));
    paint(m, from, mat, y0, y1);
    a_mesh_free(&part);
}
static AV3 v1(float s) { return a_v(s, s, s); }
static AMesh tree(int kind, uint32_t lod) {
    AMesh m = {0};
    static const float trunk[][2] = {{0.22f, -0.6f}, {0.12f, 3.0f}, {0, 3.0f}};
    uint32_t n = lod == 0 ? 11 : lod == 1 ? 7 : 4;
    if (kind < 2) add(&m, a_mesh_lathe(trunk, 2, lod == 2 ? 3 : 6, 1, 0, 0, 0), a_v(0, 0, 0), kind ? v1(1.2f) : v1(1), 0, 0, 1);
    if (kind == 0) {
        uint32_t tiers = lod == 0 ? 5 : lod == 1 ? 3 : 1;
        for (uint32_t t = 0; t < tiers; t++) {
            float k = (float)t / (float)tiers, y = 1.1f + 7.2f * k, h = tiers == 1 ? 7.6f : 3.2f - 1.0f * k, r = 2.1f * (1 - 0.72f * k);
            const float cone[][2] = {{r * 0.35f, y + 0.35f}, {r, y - 0.25f}, {0, y + h}};
            add(&m, a_mesh_lathe(cone + (lod == 2), lod == 2 ? 2 : 3, n, 1, 0, 0, 0), a_v(0, 0, 0), v1(1), 1, 0.5f, 7);
        }
    } else if (kind == 1) {
        static const float blob[4][4] = {{0, 4.4f, 0, 2.3f}, {1.2f, 3.5f, 0.5f, 1.5f}, {-1.0f, 3.7f, 0.8f, 1.5f}, {0.1f, 3.5f, -1.2f, 1.5f}};
        for (uint32_t b = 0; b < (lod == 2 ? 1u : 4u); b++)
            add(&m, a_mesh_rock(20 + b, n, lod == 0 ? 7 : 4), a_v(blob[b][0], blob[b][1], blob[b][2]), v1(blob[b][3]), 1, 1.8f, 6);
    } else if (kind == 2) add(&m, a_mesh_rock(3, n + 3, lod == 0 ? 9 : 5 - lod), a_v(0, 0.1f, 0), a_v(1.3f, 1, 1.1f), 2, 0, 1);
    else add(&m, a_mesh_rock(9, n, 6 - lod), a_v(0, 0.35f, 0), a_v(0.9f, 0.75f, 0.9f), 1, -0.4f, 1);
    return m;
}

static uint32_t rng = 1234;
static float rnd(void) { return bt_randf(&rng); }
static Orb orbs[ORBS];
static AV3 orb_home[ORBS], sort_eye;
static int farther(const void *a, const void *b) {
    const Orb *p = a, *q = b;
    AV3 u = a_sub(a_v(p->pos[0], p->pos[1], p->pos[2]), sort_eye), v = a_sub(a_v(q->pos[0], q->pos[1], q->pos[2]), sort_eye);
    float du = a_dot(u, u), dv = a_dot(v, v);
    return (du < dv) - (du > dv);
}

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1920, 1080, 30, 4);
    if (a.samples != 4) { fprintf(stderr, "gpu_driven: only --samples 4 is supported (the depth pyramid reads 4 samples)\n"); return 2; }
    bool occlusion = !getenv("GPU_DRIVEN_NO_OCCLUSION");       /* for checking the culling: only equal-depth ties may change */
    Bt bt = bt_open();
    if (!wgpuDeviceHasFeature(bt.device, WGPUFeatureName_IndirectFirstInstance)) { fprintf(stderr, "gpu_driven: needs indirect-first-instance\n"); return 2; }
    const uint32_t W = a.width, H = a.height;
    const WGPUTextureFormat HDR = WGPUTextureFormat_RGBA16Float, DS = WGPUTextureFormat_Depth24PlusStencil8, SRGB = WGPUTextureFormat_RGBA8UnormSrgb, RG8 = WGPUTextureFormat_RG8Unorm;
    const WGPUTextureUsage TARGET = WGPUTextureUsage_RenderAttachment, SAMPLED = WGPUTextureUsage_TextureBinding;
    const AV3 sun = a_norm(a_v(-0.75f, 0.42f, -0.5f));

    /* ---- meshes ---- */
    AGeo geo = {0};
    Mesh meshes[BUCKETS] = {0};
    static const float ROCK_MIDDLE[KINDS] = {4.4f, 3.2f, 0.1f, 0.3f};
    for (int k = 0; k < KINDS; k++) for (uint32_t l = 0; l < 3; l++) {
        AMesh m = tree(k, l);
        float r = 0;
        for (uint32_t i = 0; i < m.nv; i++) { AV3 d = m.v[i].p; d.y -= ROCK_MIDDLE[k]; r = fmaxf(r, a_dot(d, d)); }
        const ASub *s = &geo.sub[a_geo_add(&geo, m)];
        meshes[k * 3 + (int)l] = (Mesh){s->index_count, s->first_index, s->base_vertex, sqrtf(r), ROCK_MIDDLE[k], {0}};
        if (l) meshes[k * 3].radius = fmaxf(meshes[k * 3].radius, sqrtf(r));
    }
    AMesh m = {0};
    static const float body[][2] = {{3.6f, -6}, {2.9f, 0}, {2.5f, 15}, {3.3f, 16.2f}, {3.3f, 18.6f}, {2.7f, 18.6f}, {2.7f, 17}, {0, 17}};
    static const float roof[][2] = {{0.6f, 20}, {3.0f, 20}, {0, 25.5f}};
    add(&m, a_mesh_lathe(body, 8, 28, 1, 0, 0, 0), a_v(0, 0, 0), v1(1), 3, 0, 1);
    add(&m, a_mesh_lathe(roof, 3, 28, 1, 0, 0, 0), a_v(0, 0, 0), v1(1), 4, 0, 1);
    for (int i = 0; i < 8; i++) add(&m, a_mesh_box(a_v(0.22f, 1.6f, 0.22f), 0, 0, 1), a_v(2.2f * sinf(A_PI * (float)i / 4), 18.5f, 2.2f * cosf(A_PI * (float)i / 4)), v1(1), 0, 0, 1);
    uint32_t tower = a_geo_add(&geo, m);
    m = (AMesh){0};
    AMesh env = a_mesh_sphere(4, 40, 24, 1, 1);
    for (uint32_t i = 0; i < env.nv; i++) if (env.v[i].p.y < 0) { float t = -env.v[i].p.y / 4; float s = 1 - 0.25f * t * t; env.v[i].p = a_v(env.v[i].p.x * s, env.v[i].p.y * (1 + 0.35f * t), env.v[i].p.z * s); }
    a_mesh_normals(&env);
    add(&m, env, a_v(0, 6, 0), v1(1), 5, 0, 1);
    add(&m, a_mesh_box(a_v(0.6f, 0.45f, 0.6f), 0.08f, 2, 1), a_v(0, -1.2f, 0), v1(1), 6, 0, 1);
    for (int i = 0; i < 4; i++) add(&m, a_mesh_box(a_v(0.025f, 0.8f, 0.025f), 0, 0, 1), a_v(i & 1 ? 0.5f : -0.5f, 0, i & 2 ? 0.5f : -0.5f), v1(1), 0, 0, 1);
    uint32_t balloon = a_geo_add(&geo, m), ball = a_geo_add(&geo, a_mesh_sphere(1, 32, 16, 1, 1));

    enum { N = 512 };
    float *hs = malloc((N + 1) * (N + 1) * sizeof *hs);
    for (int z = 0; z <= N; z++) for (int x = 0; x <= N; x++) hs[z * (N + 1) + x] = ground(((float)x / N * 2 - 1) * HALF, ((float)z / N * 2 - 1) * HALF);
    uint32_t tile0 = geo.count;
    for (int tz = 0; tz < TILES; tz++) for (int txi = 0; txi < TILES; txi++) {
        const int S = N / TILES;
        AMesh t = {0};
        for (int z = tz * S; z <= (tz + 1) * S; z++) for (int x = txi * S; x <= (txi + 1) * S; x++) {
            int x0 = x > 0 ? x - 1 : x, x1 = x < N ? x + 1 : x, z0 = z > 0 ? z - 1 : z, z1 = z < N ? z + 1 : z;
            float cell = 2 * HALF / N;
            AV3 n = a_norm(a_v(-(hs[z * (N + 1) + x1] - hs[z * (N + 1) + x0]) / ((float)(x1 - x0) * cell), 1, -(hs[z1 * (N + 1) + x] - hs[z0 * (N + 1) + x]) / ((float)(z1 - z0) * cell)));
            a_mesh_vertex(&t, a_v(((float)x / N * 2 - 1) * HALF, hs[z * (N + 1) + x], ((float)z / N * 2 - 1) * HALF), n, 0, 0);
        }
        a_mesh_grid(&t, 0, (uint32_t)S, (uint32_t)S);
        a_geo_add(&geo, t);
    }
    a_geo_upload(&bt, &geo);

    /* ---- baked light map: terrain shadows, then soft tree shadows ---- */
    float *light = malloc(MAP * MAP * sizeof *light), *hmap = malloc(MAP * MAP * sizeof *hmap);
    const float texel = 2 * HALF / MAP;
#define HS(X, Z) hs[(int)fmaxf(0, fminf(N, ((Z) / HALF * 0.5f + 0.5f) * N + 0.5f)) * (N + 1) + (int)fmaxf(0, fminf(N, ((X) / HALF * 0.5f + 0.5f) * N + 0.5f))]
    for (int z = 0; z < MAP; z++) for (int x = 0; x < MAP; x++) {
        float px = ((float)x + 0.5f) * texel - HALF, pz = ((float)z + 0.5f) * texel - HALF;
        float gx = fminf(N - 0.001f, fmaxf(0, (px / HALF * 0.5f + 0.5f) * N)), gz = fminf(N - 0.001f, fmaxf(0, (pz / HALF * 0.5f + 0.5f) * N));
        int ix = (int)gx, iz = (int)gz;
        float fx = gx - (float)ix, fz = gz - (float)iz, *c = &hs[iz * (N + 1) + ix];
        float h = (c[0] * (1 - fx) + c[1] * fx) * (1 - fz) + (c[N + 1] * (1 - fx) + c[N + 2] * fx) * fz, lit = 1;
        if ((x & 1) == 0 && (z & 1) == 0) {
            for (float t = 4; t < 320 && lit > 0; t *= 1.22f) lit = fminf(lit, (h + 0.6f + sun.y * t - HS(px + sun.x * t, pz + sun.z * t)) / (0.06f * t) + 0.5f);
            light[z * MAP + x] = fmaxf(0, lit);
        } else light[z * MAP + x] = light[(z & ~1) * MAP + (x & ~1)];
        hmap[z * MAP + x] = h;
    }
    Inst *insts = calloc(COUNT + MARKS, sizeof *insts);
    uint32_t n = 0;
    while (n < COUNT) {
        float x = (rnd() * 2 - 1) * (HALF - 4), z = (rnd() * 2 - 1) * (HALF - 4), h = ground(x, z), r = rnd(), s = rnd();
        float wood = noise2(x / 70 + 5, z / 70 + 9), steep = fabsf(ground(x + 1.5f, z) - h) + fabsf(ground(x, z + 1.5f) - h);
        if (h < WATER + 0.5f) continue;
        uint32_t kind = r < 0.52f ? 0 : r < 0.72f ? 1 : r < 0.80f ? 2 : 3;
        if (kind < 2 && (wood < 0.40f || h < WATER + 2.2f || h > 92 - 20 * s)) kind = r < 0.1f ? 2 : 3;
        if (kind != 2 && steep > 2.6f) { if (r < 0.7f) continue; kind = 2; }
        if (kind == 3 && h > 96) continue;
        int mx = (int)((x + HALF) / texel), mz = (int)((z + HALF) / texel);
        float sc = kind == 0 ? 0.75f + 0.8f * s : kind == 1 ? 0.75f + 0.6f * s : kind == 2 ? 0.35f + 1.5f * s * s * s : 0.4f + 0.7f * s, g = rnd();
        static const uint8_t TINT[4][2][3] = {{{26, 48, 24}, {48, 70, 30}}, {{66, 86, 24}, {124, 104, 30}}, {{128, 128, 128}, {128, 128, 128}}, {{52, 74, 24}, {92, 96, 36}}};
        uint32_t c = 0;
        for (int k = 0; k < 3; k++) c |= (uint32_t)((float)TINT[kind][0][k] * (1 - g) + (float)TINT[kind][1][k] * g) << 8 * k;
        insts[n++] = (Inst){{x, h, z}, sc, rnd() * 6.283f, kind, c | 0xff000000u, light[mz * MAP + mx]};
    }
    for (uint32_t i = 0; i < COUNT; i++) {
        const Inst *in = &insts[i];
        if (in->kind > 1 && in->scale < 0.6f) continue;
        static const float SIZE[4][2] = {{1.7f, 8}, {2.6f, 5}, {1.2f, 0.8f}, {0.9f, 0.8f}};
        float r = SIZE[in->kind][0] * in->scale, len = fminf(SIZE[in->kind][1] * in->scale / sun.y * 0.85f, 16), reach = len + r * 1.5f;
        float dl = hypotf(sun.x, sun.z), dx = -sun.x / dl, dz = -sun.z / dl;
        int x0 = (int)((in->pos[0] - reach + HALF) / texel), x1 = (int)((in->pos[0] + reach + HALF) / texel), z0 = (int)((in->pos[2] - reach + HALF) / texel), z1 = (int)((in->pos[2] + reach + HALF) / texel);
        for (int z = z0 < 0 ? 0 : z0; z <= z1 && z < MAP; z++) for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < MAP; x++) {
            float px = ((float)x + 0.5f) * texel - HALF - in->pos[0], pz = ((float)z + 0.5f) * texel - HALF - in->pos[2];
            float along = px * dx + pz * dz, side = px * dz - pz * dx, k = fmaxf(0, fminf(1, along / len));
            float e = hypotf(side, along - k * len) / (r * (1.15f - 0.75f * k));
            if (e < 1) light[z * MAP + x] *= 1 - 0.75f * smooth(1, 0.45f, e);
        }
    }
    uint8_t *map = malloc(MAP * MAP * 2);
    for (int i = 0; i < MAP * MAP; i++) {
        map[i * 2] = (uint8_t)(255 * light[i] + 0.5f);
        map[i * 2 + 1] = (uint8_t)(255 * fmaxf(0, fminf(1, 1 - (WATER - hmap[i]) / 12)) + 0.5f);
    }
    WGPUTexture map_t = bt_texture(&bt, "ground map", MAP, MAP, 1, 1, 1, RG8, SAMPLED | WGPUTextureUsage_CopyDst);
    wgpuQueueWriteTexture(bt.queue, &(WGPUTexelCopyTextureInfo){.texture = map_t, .aspect = WGPUTextureAspect_All}, map, MAP * MAP * 2, &(WGPUTexelCopyBufferLayout){.bytesPerRow = MAP * 2, .rowsPerImage = MAP}, &(WGPUExtent3D){MAP, MAP, 1});

    static const float TPOS[TOWERS][2] = {{-34, 285}, {78, 205}, {-95, 170}, {20, 120}, {130, 40}, {-60, 30}, {-190, 60}, {40, -60}, {200, -120}, {-120, -150}, {10, -240}, {-20, 380}};
    static const uint32_t BCOLOR[4] = {0x2a34c8, 0xb05a1c, 0x8a2a90, 0x3c9a3a};
    AV3 balloon_at[BALLOONS];
    for (int i = 0; i < TOWERS; i++) {
        float x = TPOS[i][0], z = TPOS[i][1];
        insts[COUNT + i] = (Inst){{x, fmaxf(ground(x, z), -2), z}, 1, (float)i, 0, 0xffffffff, 1};
    }
    for (int i = 0; i < BALLOONS; i++) {
        float x = (rnd() * 2 - 1) * 230, z = 170 - 42 * (float)i;
        balloon_at[i] = a_v(x, fmaxf(ground(x, z), 0) + 34 + 34 * rnd(), z);
        insts[COUNT + TOWERS + i] = (Inst){{x, balloon_at[i].y, z}, 1.3f, rnd() * 6, 0, BCOLOR[i % 4] | 0xff000000u, 1};
    }
    for (int i = 0; i < ORBS; i++) {
        float x, z;
        do { x = 25 + (rnd() * 2 - 1) * 170; z = 262 + (rnd() * 2 - 1) * 150; } while (ground(x, z) > 9);
        orb_home[i] = a_v(x, fmaxf(ground(x, z), WATER) + 1.8f + 8 * rnd() * rnd(), z);
    }

    /* ---- buffers and textures ---- */
    const WGPUBufferUsage ST = WGPUBufferUsage_Storage, SRC = WGPUBufferUsage_CopySrc;
    WGPUBuffer inst_b = bt_buffer(&bt, "instances", (COUNT + MARKS) * sizeof(Inst), ST, insts), mesh_b = bt_buffer(&bt, "mesh table", sizeof meshes, ST, meshes);
    WGPUBuffer seen_b = bt_buffer(&bt, "seen", COUNT * 4, ST, NULL), bucket_b = bt_buffer(&bt, "bucket of", COUNT * 4, ST, NULL), off_b = bt_buffer(&bt, "offsets", BUCKETS * GROUPS * 4, ST, NULL);
    WGPUBuffer args_b = bt_buffer(&bt, "draw arguments", 2 * BUCKETS * 20, ST | SRC | WGPUBufferUsage_Indirect, NULL), list_b = bt_buffer(&bt, "visible list", COUNT * 8, ST, NULL);
    WGPUBuffer cull_b = bt_buffer(&bt, "cull", 512, WGPUBufferUsage_Uniform, NULL), frame_b = bt_buffer(&bt, "frame", sizeof(Frame), WGPUBufferUsage_Uniform, NULL), orb_b = bt_buffer(&bt, "orbs", sizeof orbs, ST, NULL);
    WGPUTextureView color_v = a_view_all(bt_texture(&bt, "color", W, H, 1, 1, 4, HDR, TARGET)), hdr_v = a_view_all(bt_texture(&bt, "hdr", W, H, 1, 1, 1, HDR, TARGET | SAMPLED));
    WGPUTexture depth_t = bt_texture(&bt, "depth stencil", W, H, 1, 1, 4, DS, TARGET | SAMPLED), out = bt_texture(&bt, "output", W, H, 1, 1, 1, SRGB, TARGET | WGPUTextureUsage_CopySrc);
    WGPUTextureView depth_v = a_view_all(depth_t), out_v = a_view_all(out);
    WGPUTextureView depth_read = wgpuTextureCreateView(depth_t, &(WGPUTextureViewDescriptor){.label = bt_sv("depth only"), .dimension = WGPUTextureViewDimension_2D, .mipLevelCount = 1, .arrayLayerCount = 1, .aspect = WGPUTextureAspect_DepthOnly});
    const WGPUTextureFormat R32 = WGPUTextureFormat_R32Float;
    WGPUTexture hiz = bt_texture(&bt, "depth pyramid", HIZ_W, HIZ_H, 1, HIZ_MIPS, 1, R32, SAMPLED | WGPUTextureUsage_StorageBinding);
    APost post = a_post_create(&bt, hdr_v, W, H, SRGB, 0.62f, 0.6f);

    /* ---- compute ---- */
    const WGPUShaderStage C = WGPUShaderStage_Compute, V = WGPUShaderStage_Vertex, F = WGPUShaderStage_Fragment;
    const WGPUTextureViewDimension D2 = WGPUTextureViewDimension_2D;
    WGPUShaderModule cm = a_shader(&bt, "culling", A_LIST(const char *, "gpu_cull.wgsl"));
    WGPUBindGroupLayout cull_l = a_layout(&bt, "cull", A_LIST(WGPUBindGroupLayoutEntry, a_l_uniform(0, C, true, sizeof(Cull)), a_l_storage(1, C, true), a_l_storage(2, C, true), a_l_storage(3, C, false), a_l_storage(4, C, false),
        a_l_storage(5, C, false), a_l_storage(6, C, false), a_l_storage(7, C, false), a_l_tex(8, C, WGPUTextureSampleType_UnfilterableFloat, D2)));
    WGPUPipelineLayout cull_pl = a_pipeline_layout(&bt, 1, &cull_l);
    WGPUComputePipeline mark_p = bt_compute(&bt, "mark", cm, "mark", cull_pl), scan_p = bt_compute(&bt, "scan", cm, "scan", cull_pl), scatter_p = bt_compute(&bt, "scatter", cm, "scatter", cull_pl);
    WGPUComputePipeline first_p = bt_compute(&bt, "hiz first", cm, "hiz_first", NULL), next_p = bt_compute(&bt, "hiz next", cm, "hiz_next", NULL);
#define WHOLE(b, buf) a_e_buf(b, buf, 0, WGPU_WHOLE_SIZE)
    WGPUBindGroup cull_g = a_group(&bt, "cull", cull_l, A_LIST(WGPUBindGroupEntry, a_e_buf(0, cull_b, 0, sizeof(Cull)), WHOLE(1, inst_b), WHOLE(2, mesh_b), WHOLE(3, seen_b), WHOLE(4, bucket_b), WHOLE(5, off_b), WHOLE(6, args_b), WHOLE(7, list_b), a_e_view(8, a_view_all(hiz))));
    WGPUBindGroup hiz_g[HIZ_MIPS];
    for (uint32_t i = 0; i < HIZ_MIPS; i++) hiz_g[i] = a_group(&bt, "hiz", wgpuComputePipelineGetBindGroupLayout(i ? next_p : first_p, 0), A_LIST(WGPUBindGroupEntry,
        i ? a_e_view(10, a_view(hiz, R32, D2, i - 1, 1, 0, 1)) : a_e_view(9, depth_read), a_e_view(11, a_view(hiz, R32, D2, i, 1, 0, 1))));

    /* ---- rendering ---- */
    WGPUShaderModule rm = a_shader(&bt, "gpu driven", A_LIST(const char *, "a_common.wgsl", "gpu_driven.wgsl"));
    WGPUBindGroupLayout frame_l = a_layout(&bt, "frame", A_LIST(WGPUBindGroupLayoutEntry, a_l_uniform(0, V | F, false, sizeof(Frame)), a_l_storage(1, V, true), a_l_storage(2, V, true), a_l_storage(3, V, true),
        a_l_tex(4, F, WGPUTextureSampleType_Float, D2), a_l_sampler(5, F, WGPUSamplerBindingType_Filtering)));
    WGPUPipelineLayout pl = a_pipeline_layout(&bt, 1, &frame_l);
    WGPUBindGroup frame_g = a_group(&bt, "frame", frame_l, A_LIST(WGPUBindGroupEntry, a_e_buf(0, frame_b, 0, sizeof(Frame)), WHOLE(1, inst_b), WHOLE(2, list_b), WHOLE(3, orb_b), a_e_view(4, a_view_all(map_t)),
        a_e_sampler(5, a_sampler(&bt, WGPUFilterMode_Linear, WGPUAddressMode_ClampToEdge, WGPUCompareFunction_Undefined, 1))));
    WGPUBlendComponent over = {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_OneMinusSrcAlpha};
    WGPUBlendState blend = {over, over};
    WGPUColorTargetState solid = {.format = HDR, .writeMask = WGPUColorWriteMask_All}, glass = {.format = HDR, .blend = &blend, .writeMask = WGPUColorWriteMask_All}, none = {.format = HDR, .writeMask = WGPUColorWriteMask_None};
    APipe d = {.label = "listed", .module = rm, .vs = "listed_vs", .fs = "object_fs", .layout = pl, .nbuffers = 1, .buffers = &A_VERTEX_LAYOUT, .ntargets = 1, .targets = &solid, .depth = DS, .depth_write = true, .samples = 4};
    WGPURenderPipeline listed_p = a_pipeline(&bt, &d);
    d.label = "landmarks"; d.vs = "direct_vs";
    WGPURenderPipeline direct_p = a_pipeline(&bt, &d);
    d.label = "terrain"; d.vs = "terrain_vs"; d.fs = "terrain_fs";
    WGPURenderPipeline terrain_p = a_pipeline(&bt, &d);
    d.label = "visibility query"; d.vs = "direct_vs"; d.fs = "object_fs"; d.targets = &none; d.depth_write = false; d.depth_compare = WGPUCompareFunction_LessEqual;
    WGPURenderPipeline query_p = a_pipeline(&bt, &d);
    /* the outline: mark the visible pixels of the tower, then draw a fatter one everywhere else */
    WGPUStencilFaceState put = {.compare = WGPUCompareFunction_Always, .failOp = WGPUStencilOperation_Keep, .depthFailOp = WGPUStencilOperation_Keep, .passOp = WGPUStencilOperation_Replace}, not = put;
    not.compare = WGPUCompareFunction_NotEqual;
    not.passOp = WGPUStencilOperation_Keep;
    WGPUDepthStencilState ds = {.format = DS, .depthWriteEnabled = WGPUOptionalBool_False, .depthCompare = WGPUCompareFunction_LessEqual, .stencilFront = put, .stencilBack = put, .stencilReadMask = 0xff, .stencilWriteMask = 0x0f};
    d.label = "stencil mark"; d.depth_stencil = &ds;
    WGPURenderPipeline mark_rp = a_pipeline(&bt, &d);
    ds.stencilFront = ds.stencilBack = not;
    ds.stencilWriteMask = 0;
    d.label = "outline"; d.vs = "outline_vs"; d.fs = "outline_fs"; d.targets = &solid;
    WGPURenderPipeline outline_p = a_pipeline(&bt, &d);
    d = (APipe){.label = "sky", .module = rm, .vs = "sky_vs", .fs = "sky_fs", .layout = pl, .ntargets = 1, .targets = &solid, .depth = DS, .depth_compare = WGPUCompareFunction_LessEqual, .samples = 4};
    WGPURenderPipeline sky_p = a_pipeline(&bt, &d);
    d.label = "water"; d.vs = "water_vs"; d.fs = "water_fs"; d.targets = &glass; d.depth_compare = WGPUCompareFunction_Less;
    WGPURenderPipeline water_p = a_pipeline(&bt, &d);
    d.label = "orbs"; d.vs = "orb_vs"; d.fs = "orb_fs"; d.nbuffers = 1; d.buffers = &A_VERTEX_LAYOUT;
    WGPURenderPipeline orb_p = a_pipeline(&bt, &d);

    /* terrain and landmarks never change their commands: record them once */
    WGPURenderBundle bundles[2];
    for (int b = 0; b < 2; b++) {
        WGPURenderBundleEncoder be = wgpuDeviceCreateRenderBundleEncoder(bt.device, &(WGPURenderBundleEncoderDescriptor){.label = bt_sv(b ? "landmarks" : "terrain"), .colorFormatCount = 1, .colorFormats = &HDR, .depthStencilFormat = DS, .sampleCount = 4});
        wgpuRenderBundleEncoderSetPipeline(be, b ? direct_p : terrain_p);
        wgpuRenderBundleEncoderSetBindGroup(be, 0, frame_g, 0, NULL);
        wgpuRenderBundleEncoderSetVertexBuffer(be, 0, geo.vb, 0, WGPU_WHOLE_SIZE);
        wgpuRenderBundleEncoderSetIndexBuffer(be, geo.ib, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
        for (uint32_t i = 0; i < (b ? MARKS : TILES * TILES); i++) {
            const ASub *s = &geo.sub[b ? (i < TOWERS ? tower : balloon) : tile0 + i];
            wgpuRenderBundleEncoderDrawIndexed(be, s->index_count, 1, s->first_index, s->base_vertex, b ? COUNT + i : 0);
        }
        bundles[b] = wgpuRenderBundleEncoderFinish(be, NULL);
        wgpuRenderBundleEncoderRelease(be);
    }
    WGPUQuerySet occ_q = wgpuDeviceCreateQuerySet(bt.device, &(WGPUQuerySetDescriptor){.label = bt_sv("landmark visibility"), .type = WGPUQueryType_Occlusion, .count = MARKS});
    WGPUBuffer occ_b = bt_buffer(&bt, "visibility", MARKS * 8, WGPUBufferUsage_QueryResolve | SRC, NULL), time_b = bt_buffer(&bt, "times", 256, WGPUBufferUsage_QueryResolve | SRC, NULL);
    WGPUQuerySet time_q = bt.has_timestamps ? wgpuDeviceCreateQuerySet(bt.device, &(WGPUQuerySetDescriptor){.label = bt_sv("times"), .type = WGPUQueryType_Timestamp, .count = 8}) : NULL;

    uint64_t draws = 0, dispatches = 0;
    AFrames fr = {0};
    for (uint32_t frame = 0; frame < a.frames; frame++) {
        a_frame_begin(&bt, &fr);
        float t = (float)frame / 30;
        AV3 eye = a_v(40 + 5 * sinf(t * 0.4f), 21 + 1.5f * sinf(t * 0.6f), 398 - 6 * t), at = a_v(4, 16, 160 - 6 * t);
        BtMat4 view = bt_look_at(&eye.x, &at.x, (float[]){0, 1, 0}), proj = bt_perspective(0.98f, (float)W / (float)H, 0.5f, 2200);
        Frame f = {.view_proj = bt_mul(proj, view), .params = {t, WATER, HALF, 0}};
        f.inv = bt_inverse(f.view_proj);
        memcpy(f.eye, &eye, 12);
        memcpy(f.sun, &sun, 12);
        wgpuQueueWriteBuffer(bt.queue, frame_b, 0, &f, sizeof f);
        AFrustum fru = a_frustum(f.view_proj);
        Cull c = {.view = view, .proj = {proj.m[0], proj.m[5], proj.m[10], proj.m[14]}, .lod = {70, 190, 1500, 0}, .count = COUNT, .occlusion = occlusion, .groups = GROUPS};
        memcpy(c.planes, fru.p, sizeof c.planes);
        memcpy(c.eye, &eye, 12);
        for (c.phase = 0; c.phase < 2; c.phase++) wgpuQueueWriteBuffer(bt.queue, cull_b, c.phase * 256, &c, sizeof c);
        for (int i = 0; i < BALLOONS; i++) insts[COUNT + TOWERS + i].pos[1] = balloon_at[i].y + 1.5f * sinf(t * 0.8f + (float)i);
        wgpuQueueWriteBuffer(bt.queue, inst_b, (COUNT + TOWERS) * sizeof(Inst), insts + COUNT + TOWERS, BALLOONS * sizeof(Inst));
        for (int i = 0; i < ORBS; i++) {
            static const float HUE[4][3] = {{0.3f, 0.9f, 1.2f}, {1.3f, 0.5f, 0.9f}, {1.2f, 0.9f, 0.3f}, {0.5f, 1.2f, 0.5f}};
            const float *h = HUE[i & 3];
            orbs[i] = (Orb){{orb_home[i].x + sinf(t + (float)i), orb_home[i].y + 0.6f * sinf(1.3f * t + 2 * (float)i), orb_home[i].z}, 0.55f + 0.09f * (float)(i % 13), {h[0], h[1], h[2], 0.22f}};
        }
        sort_eye = eye;
        qsort(orbs, ORBS, sizeof *orbs, farther);
        wgpuQueueWriteBuffer(bt.queue, orb_b, 0, orbs, sizeof orbs);

        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        for (uint32_t phase = 0; phase < 2; phase++) {
            WGPUPassTimestampWrites tc = {.querySet = time_q, .beginningOfPassWriteIndex = phase * 4, .endOfPassWriteIndex = phase * 4 + 1}, tr = {.querySet = time_q, .beginningOfPassWriteIndex = phase * 4 + 2, .endOfPassWriteIndex = phase * 4 + 3};
            WGPUComputePassEncoder cp = wgpuCommandEncoderBeginComputePass(e, &(WGPUComputePassDescriptor){.label = bt_sv("cull"), .timestampWrites = time_q ? &tc : NULL});
            if (phase) for (uint32_t i = 0; i < HIZ_MIPS; i++) { a_dispatch(cp, i ? next_p : first_p, hiz_g[i], ((HIZ_W >> i) + 7) / 8, ((HIZ_H >> i) + 7) / 8, 1); dispatches++; }
            uint32_t off = phase * 256;
            wgpuComputePassEncoderSetBindGroup(cp, 0, cull_g, 1, &off);
            wgpuComputePassEncoderSetPipeline(cp, mark_p);
            wgpuComputePassEncoderDispatchWorkgroups(cp, GROUPS, 1, 1);
            wgpuComputePassEncoderSetPipeline(cp, scan_p);
            wgpuComputePassEncoderDispatchWorkgroups(cp, 1, 1, 1);
            wgpuComputePassEncoderSetPipeline(cp, scatter_p);
            wgpuComputePassEncoderDispatchWorkgroups(cp, GROUPS, 1, 1);
            dispatches += 3;
            a_compute_end(cp);

            WGPULoadOp load = phase ? WGPULoadOp_Load : WGPULoadOp_Clear;
            WGPURenderPassColorAttachment ca = a_color(color_v, phase ? hdr_v : NULL, load, phase ? WGPUStoreOp_Discard : WGPUStoreOp_Store, 0, 0, 0, 1);
            WGPURenderPassDepthStencilAttachment da = {.view = depth_v, .depthLoadOp = load, .depthStoreOp = phase ? WGPUStoreOp_Discard : WGPUStoreOp_Store, .depthClearValue = 1, .stencilLoadOp = load, .stencilStoreOp = phase ? WGPUStoreOp_Discard : WGPUStoreOp_Store};
            WGPURenderPassEncoder r = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.label = bt_sv(phase ? "late" : "early"), .colorAttachmentCount = 1, .colorAttachments = &ca, .depthStencilAttachment = &da,
                .occlusionQuerySet = phase ? occ_q : NULL, .timestampWrites = time_q ? &tr : NULL});
            if (!phase) { wgpuRenderPassEncoderExecuteBundles(r, 2, bundles); draws += TILES * TILES + MARKS; }
            wgpuRenderPassEncoderSetBindGroup(r, 0, frame_g, 0, NULL);
            wgpuRenderPassEncoderSetVertexBuffer(r, 0, geo.vb, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetIndexBuffer(r, geo.ib, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetPipeline(r, listed_p);
            if (!phase) wgpuRenderPassEncoderMultiDrawIndexedIndirect(r, args_b, 0, BUCKETS);
            else for (uint32_t b = 0; b < BUCKETS; b++) wgpuRenderPassEncoderDrawIndexedIndirect(r, args_b, (BUCKETS + b) * 20);
            draws += BUCKETS;
            if (phase) {
                wgpuRenderPassEncoderSetPipeline(r, query_p);
                for (uint32_t i = 0; i < MARKS; i++) {
                    const ASub *s = &geo.sub[i < TOWERS ? tower : balloon];
                    wgpuRenderPassEncoderBeginOcclusionQuery(r, i);
                    wgpuRenderPassEncoderDrawIndexed(r, s->index_count, 1, s->first_index, s->base_vertex, COUNT + i);
                    wgpuRenderPassEncoderEndOcclusionQuery(r);
                }
                const ASub *s = &geo.sub[tower], *o = &geo.sub[ball];
                wgpuRenderPassEncoderSetStencilReference(r, 5);
                wgpuRenderPassEncoderSetPipeline(r, mark_rp);
                wgpuRenderPassEncoderDrawIndexed(r, s->index_count, 1, s->first_index, s->base_vertex, COUNT);
                wgpuRenderPassEncoderSetPipeline(r, sky_p);
                wgpuRenderPassEncoderDraw(r, 3, 1, 0, 0);
                wgpuRenderPassEncoderSetPipeline(r, outline_p);
                wgpuRenderPassEncoderDrawIndexed(r, s->index_count, 1, s->first_index, s->base_vertex, COUNT);
                wgpuRenderPassEncoderSetPipeline(r, water_p);
                wgpuRenderPassEncoderDraw(r, 3, 1, 0, 0);
                wgpuRenderPassEncoderSetPipeline(r, orb_p);
                wgpuRenderPassEncoderDrawIndexed(r, o->index_count, ORBS, o->first_index, o->base_vertex, 0);
                draws += MARKS + 5;
            }
            a_pass_end(r);
        }
        wgpuCommandEncoderResolveQuerySet(e, occ_q, 0, MARKS, occ_b, 0);
        if (time_q) wgpuCommandEncoderResolveQuerySet(e, time_q, 0, 8, time_b, 0);
        a_post_run(e, &post, post.down_g[0], post.tone_g, out_v);
        draws += post.mips;
        dispatches += post.mips;
        a_frame_end(&bt, &fr, e);
    }
    double cpu, wall;
    a_frames_done(&bt, &fr, &cpu, &wall);
    void *px = bt_read_texture(&bt, out, W, H, 4);
    bt_save_rgba8(&a, px, W, H);
    free(px);
    uint32_t *args = bt_read_buffer(&bt, args_b, 0, 2 * BUCKETS * 20), drawn[2] = {0};
    uint64_t *occ = bt_read_buffer(&bt, occ_b, 0, MARKS * 8), tris = 0;
    bt_save_raw(&a, "draw_args", args, 2 * BUCKETS * 20);
    for (int i = 0; i < 2 * BUCKETS; i++) { drawn[i / BUCKETS] += args[i * 5 + 1]; tris += (uint64_t)args[i * 5] / 3 * args[i * 5 + 1]; }
    uint8_t shown[MARKS];
    uint32_t nshown = 0;
    for (int i = 0; i < MARKS; i++) nshown += shown[i] = occ[i] != 0;     /* only zero or not is specified */
    bt_save_raw(&a, "landmarks_visible", shown, sizeof shown);
    printf("{\"info\":\"gpu_driven\",\"instances\":%u,\"drawn_early\":%u,\"drawn_late\":%u,\"instance_triangles\":%llu,\"landmarks_visible\":%u,\"landmarks\":%u}\n", COUNT, drawn[0], drawn[1], (unsigned long long)tris, nshown, MARKS);
    if (time_q) {
        /* Resolved again once the GPU is idle: on Metal a resolve in the frame itself can still see the last pass's old value. */
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        wgpuCommandEncoderResolveQuerySet(e, time_q, 0, 8, time_b, 0);
        bt_submit(&bt, e);
        uint64_t *ts = bt_read_buffer(&bt, time_b, 0, 64);
        double k = (double)wgpuQueueGetTimestampPeriod(bt.queue) * 1e-6, ms[4];
        for (int i = 0; i < 4; i++) {
            ms[i] = (double)(int64_t)(ts[i * 2 + 1] - ts[i * 2]) * k;
            if (!ts[i * 2] || ts[i * 2 + 1] < ts[i * 2] || ms[i] > 1000) { fprintf(stderr, "gpu_driven: timestamps of pass %d make no sense: %llu %llu\n", i, (unsigned long long)ts[i * 2], (unsigned long long)ts[i * 2 + 1]); bt_finish(&bt, "gpu_driven", &a, cpu, wall, 0, 0); return 1; }
        }
        printf("{\"info\":\"gpu_driven_gpu_ms\",\"early_cull\":%.3f,\"early_draw\":%.3f,\"late_cull\":%.3f,\"late_draw\":%.3f}\n", ms[0], ms[1], ms[2], ms[3]);
        free(ts);
    }
    free(args); free(occ);
    return bt_finish(&bt, "gpu_driven", &a, cpu, wall, draws / a.frames, dispatches / a.frames);
}
