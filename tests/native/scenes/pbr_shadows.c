/* A temple city at sunset: thousands of separate draws with dynamic offsets plus instanced rubble, Cook-Torrance
 * shading with image-based light, four shadow cascades, GPU-made textures and mips, 4x MSAA in HDR, bloom, tone mapping. */
#include "../common/a_util.h"

enum { MAX_OBJ = 8192, STRIDE = 256, SHADOW = 2048, TEX = 1024, LAYERS = 8, CHUNKS = 24, SMALLS = 24000 };
#define SPAN 285.0f
typedef struct { BtMat4 view_proj, inv, view, cascade[4]; float splits[4], texel[4], eye[4], sun[4], sun_color[4]; } Frame;
typedef struct { BtMat4 model; float color[4], emissive[4]; uint32_t layer; float uv, rough, pad; } Object;
typedef struct { float pos[3], scale, yaw, pitch; uint32_t layer, tint; } Small;
typedef struct { Object gpu; AV3 pos, scale; float yaw, pitch, radius, spin, bob; uint32_t mesh; } Item;
typedef struct { uint32_t first, count; AV3 c; float r; } Chunk;
_Static_assert(sizeof(Frame) == 528 && sizeof(Object) == 112 && sizeof(Small) == 32, "layouts match the shader");

static Item items[MAX_OBJ];
static uint32_t nitems;
static AGeo geo;
static uint32_t rng = 7;

static Item *put(uint32_t mesh, AV3 pos, float yaw, AV3 scale, uint32_t layer, float uv) {
    if (nitems == MAX_OBJ) { fprintf(stderr, "too many objects\n"); exit(2); }
    Item *it = &items[nitems++];
    *it = (Item){.pos = pos, .scale = scale, .yaw = yaw, .mesh = mesh, .gpu = {.color = {1, 1, 1, 1}, .layer = layer, .uv = uv, .rough = 1}};
    return it;
}
static AV3 one(float s) { return a_v(s, s, s); }
static void glow(Item *i, float r, float g, float b) { i->gpu.emissive[0] = r; i->gpu.emissive[1] = g; i->gpu.emissive[2] = b; }

enum { GROUND, COLUMN, LINTEL, PEDESTAL, SPHERE, KNOT, CRATE, BOWL, STEP, ROCK, BRICK, MESHES, LODS = 3 };

static void build_meshes(void) {
    static const float column[][2] = {{0.95f, 0}, {0.95f, 0.3f}, {0.8f, 0.34f}, {0.8f, 0.5f}, {0.62f, 0.6f}, {0.54f, 5.6f}, {0.62f, 5.7f}, {0.62f, 5.8f}, {0.92f, 6.1f}, {0.92f, 6.4f}, {0, 6.4f}};
    static const float bowl[][2] = {{0.42f, 0}, {0.36f, 0.12f}, {0.12f, 0.2f}, {0.1f, 1.1f}, {0.2f, 1.2f}, {0.55f, 1.5f}, {0.62f, 1.72f}, {0.55f, 1.72f}, {0.4f, 1.5f}, {0, 1.42f}};
    for (int lod = 0; lod < LODS; lod++) {
        uint32_t half = 1u << lod, bevel = 2 - (uint32_t)lod;
        float b = lod < 2 ? 1 : 0;
        a_geo_add(&geo, a_mesh_plane(SPAN, 64 / half, 0.125f));
        a_geo_add(&geo, lod ? a_mesh_lathe(column, 11, 28 / half, 2, 0, 0, 0) : a_mesh_lathe(column, 11, 96, 2, 24, 0.055f, 1u << 4));
        a_geo_add(&geo, a_mesh_box(a_v(0.85f, 0.45f, 2.5f), 0.05f * b, bevel, 0.25f));
        a_geo_add(&geo, a_mesh_box(a_v(0.85f, 0.6f, 0.85f), 0.06f * b, bevel, 0.4f));
        a_geo_add(&geo, a_mesh_sphere(0.95f, 64 >> 2 * lod | 8, 32 >> 2 * lod | 6, 3, 1.5f));
        a_geo_add(&geo, a_mesh_knot(0.95f, 0.24f, 2, 3, 192 >> lod, 18 / (half + 1) * 2, 8));
        a_geo_add(&geo, a_mesh_box(a_v(0.75f, 0.75f, 0.75f), 0.06f * b, bevel, 0.6667f));
        a_geo_add(&geo, a_mesh_lathe(bowl, 10, 40 / half, 2, 0, 0, 0));
        a_geo_add(&geo, a_mesh_box(a_v(1, 1, 1), 0.02f * b, bevel, 0.5f));
        a_geo_add(&geo, a_mesh_rock(3, 14 - 4 * (uint32_t)lod, 8 - 2 * (uint32_t)lod));
        a_geo_add(&geo, a_mesh_box(a_v(0.55f, 0.28f, 0.33f), lod ? 0 : 0.05f, 1, 0.8f));
    }
}

static void build_scene(void) {
    put(GROUND, a_v(0, 0, 0), 0, one(1), 1, 1);
    /* stepped pyramid at the end of the avenue */
    for (int i = 0; i < 9; i++) {
        float h = 26 - 2.7f * (float)i;
        put(STEP, a_v(0, 1.6f + 3.2f * (float)i, -112), 0, a_v(h, 1.6f, h), 0, 0.3f * h);
        for (int s = -1; s <= 1; s += 2) put(STEP, a_v((float)s * 5.2f, 2.1f + 3.2f * (float)i, -112 + h + 0.7f), 0, a_v(0.7f, 2.1f, 1.6f), 7, 1);
    }
    put(STEP, a_v(0, 1.0f, -84), 0, a_v(4.4f, 1.0f, 3), 4, 1);
    Item *orb = put(SPHERE, a_v(0, 34.5f, -112), 0, one(3.4f), 3, 1);
    glow(orb, 9, 4.6f, 1.3f);
    orb->bob = 0.5f;

    for (int iz = -28; iz <= 27; iz++) for (int ix = -28; ix <= 28; ix++) {
        int ax = abs(ix);
        AV3 p = a_v((float)ix * 5, 0, (float)iz * 5 + 2.5f);
        if (ax <= 1 || (ax <= 7 && iz <= -15 && iz >= -30)) continue;
        float r = bt_randf(&rng), q = bt_randf(&rng), yaw = bt_randf(&rng) * 6.283f;
        if (ax == 2 || ax == 4) {
            put(COLUMN, p, 0, one(1), ax == 2 ? 4 : 0, 1);
            if (ax == 4 || iz % 6) put(LINTEL, a_v(p.x, 6.85f, p.z + 2.5f), 0, one(1), ax == 2 ? 7 : 0, 1);
            if (ax == 2 && iz % 3 == 0) {
                float x = p.x - (ix > 0 ? 2.1f : -2.1f);
                put(BOWL, a_v(x, 0, p.z), 0, one(1), 3, 1);
                Item *f = put(SPHERE, a_v(x, 1.85f, p.z), yaw, a_v(0.4f, 0.48f, 0.4f), 3, 1);
                glow(f, 14, 5.2f, 1.2f);
                f->bob = 0.05f;
            }
        } else if (ax == 3) {
            static const uint32_t SHOW[6] = {3, 4, 5, 7, 3, 6};
            put(PEDESTAL, a_v(p.x, 0.6f, p.z), 0, one(1), iz & 1 ? 4 : 0, 1);
            Item *s = put(iz & 1 ? KNOT : SPHERE, a_v(p.x, 2.25f, p.z), yaw, one(1), SHOW[(uint32_t)(iz + 60) % 6], 1);
            s->spin = 0.6f;
        } else if (r < 0.34f) {
            Item *c = put(COLUMN, p, yaw, a_v(1, 0.45f + 0.75f * q, 1), q < 0.5f ? 0 : 6, 1);
            for (int k = 0; k < 3; k++) c->gpu.color[k] = 0.8f + 0.2f * q;
        } else if (r < 0.55f) {
            put(CRATE, a_v(p.x, 0.75f, p.z), yaw, one(1), 2, 1);
            if (q > 0.35f) put(CRATE, a_v(p.x + 0.2f, 2.25f, p.z), yaw + 0.5f, one(1), 2, 1);
            if (q > 0.7f) put(CRATE, a_v(p.x + 1.8f, 0.6f, p.z + 0.5f), yaw + 1.1f, one(0.8f), 5, 1);
        } else if (r < 0.78f) {
            put(PEDESTAL, a_v(p.x, 0.6f, p.z), yaw, one(1), 0, 1);
            put(q < 0.6f ? SPHERE : KNOT, a_v(p.x, 2.2f, p.z), yaw, one(1), (uint32_t)(q * 40) % 8, 1)->spin = 0.4f;
        } else if (r < 0.92f) {
            Item *s = put(STEP, a_v(p.x, 1.2f + 2 * q, p.z), yaw, a_v(1.3f, 1.2f + 2 * q, 0.45f), q < 0.4f ? 7 : 0, 1.5f);
            s->pitch = 0.08f * (q - 0.5f);
        } else {
            put(BOWL, p, 0, one(1.3f), 5, 1);
            glow(put(SPHERE, a_v(p.x, 2.45f, p.z), 0, one(0.5f), 3, 1), 3, 7, 12);
        }
    }
    for (uint32_t i = 0; i < nitems; i++) {
        AV3 s = items[i].scale;
        items[i].radius = geo.sub[items[i].mesh].radius * fmaxf(s.x, fmaxf(s.y, s.z));
    }
}

static uint32_t build_smalls(Small *s, Chunk *ch) {
    /* chunk 2k: rocks, 2k+1: bricks, of ground square k; each is one contiguous instance range */
    uint32_t n = 0;
    float size = 2 * 142.0f / CHUNKS;
    for (uint32_t k = 0; k < CHUNKS * CHUNKS * 2; k++) {
        float x0 = -142 + size * (float)(k / 2 % CHUNKS), z0 = -142 + size * (float)(k / 2 / CHUNKS);
        ch[k] = (Chunk){.first = n, .c = a_v(x0 + size / 2, 0.3f, z0 + size / 2), .r = size * 0.71f + 1};
        for (uint32_t i = 0; i < SMALLS / (CHUNKS * CHUNKS * 2); i++) {
            float x = x0 + size * bt_randf(&rng), z = z0 + size * bt_randf(&rng), f = bt_randf(&rng);
            bool avenue = fabsf(x) < 7.6f;
            float sc = (0.12f + 0.55f * f * f) * (avenue ? 0.22f : 1);
            float g = 0.6f + 0.4f * bt_randf(&rng);
            uint32_t t = (uint32_t)(g * 255);
            s[n++] = (Small){{x, sc * (k & 1 ? 0.25f : 0.35f), z}, sc, bt_randf(&rng) * 6.283f, (bt_randf(&rng) - 0.5f) * 0.5f, k & 1 ? 0 : 6, t | t << 8 | t << 16};
        }
        ch[k].count = n - ch[k].first;
    }
    return n;
}

/* Finer meshes near the eye; shadow passes start one step coarser, and distant cascades use the coarsest. */
static const ASub *pick(uint32_t mesh, AV3 p, float r, AV3 eye, uint32_t pass) {
    AV3 d = a_sub(p, eye);
    float dist = sqrtf(a_dot(d, d)) - r;
    uint32_t lod = (dist > 28) + (dist > 60);
    if (pass == 1 && !lod) lod = 1;
    if (pass == 2 || pass == 3) lod = 2;
    return &geo.sub[lod * MESHES + mesh];
}

static void cascades(Frame *f, const AV3 near_far[8], const float ends[5], AV3 sun, AFrustum *fr) {
    BtMat4 rot = bt_look_at((float[]){sun.x, sun.y, sun.z}, (float[]){0, 0, 0}, (float[]){0, 1, 0});
    float zn = ends[0], zf = ends[4];
    for (int c = 0; c < 4; c++) {
        AV3 p[8], mid = {0};
        for (int i = 0; i < 8; i++) {
            float t = (ends[c + i / 4] - zn) / (zf - zn);
            p[i] = a_add(a_scale(near_far[i % 4], 1 - t), a_scale(near_far[i % 4 + 4], t));
            mid = a_add(mid, a_scale(p[i], 0.125f));
        }
        float r = 0;
        for (int i = 0; i < 8; i++) { AV3 d = a_sub(p[i], mid); r = fmaxf(r, sqrtf(a_dot(d, d))); }
        r = ceilf(r * 16) / 16;
        float texel = 2 * r / SHADOW;
        AV3 l = a_transform(rot, mid);   /* whole-texel steps keep edges from shimmering */
        l.x = floorf(l.x / texel) * texel;
        l.y = floorf(l.y / texel) * texel;
        f->cascade[c] = bt_mul(bt_ortho(l.x - r, l.x + r, l.y - r, l.y + r, -l.z - r - 90, -l.z + r), rot);
        f->splits[c] = ends[c + 1];
        f->texel[c] = texel;
        fr[c] = a_frustum(f->cascade[c]);
    }
}

/* One dispatch with a bind group of its own, which goes together with its views except `keep`. */
static void once(Bt *bt, WGPUComputePassEncoder cp, WGPUComputePipeline p, const char *label, WGPUTextureView keep, size_t n, const WGPUBindGroupEntry *e, uint32_t x, uint32_t y, uint32_t z) {
    WGPUBindGroupLayout l = wgpuComputePipelineGetBindGroupLayout(p, 0);
    WGPUBindGroup g = a_group(bt, label, l, n, e);
    a_dispatch(cp, p, g, x, y, z);
    wgpuBindGroupRelease(g); wgpuBindGroupLayoutRelease(l);
    for (size_t i = 0; i < n; i++) if (e[i].textureView && e[i].textureView != keep) wgpuTextureViewRelease(e[i].textureView);
}

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1920, 1080, 30, 4);
    Bt bt = bt_open();
    const WGPUTextureFormat HDR = WGPUTextureFormat_RGBA16Float, DEPTH = WGPUTextureFormat_Depth32Float;
    const WGPUTextureFormat U8 = WGPUTextureFormat_RGBA8Unorm, SRGB = WGPUTextureFormat_RGBA8UnormSrgb;
    const WGPUTextureUsage SAMPLED = WGPUTextureUsage_TextureBinding, STORE = WGPUTextureUsage_StorageBinding, TARGET = WGPUTextureUsage_RenderAttachment;
    const WGPUTextureViewDimension D2 = WGPUTextureViewDimension_2D, ARR = WGPUTextureViewDimension_2DArray, CUBE = WGPUTextureViewDimension_Cube;
    const AV3 sun = a_norm(a_v(-0.62f, 0.40f, -0.30f));

    build_meshes();
    build_scene();
    a_geo_upload(&bt, &geo);
    Small *smalls = malloc(SMALLS * sizeof *smalls);
    static Chunk chunks[CHUNKS * CHUNKS * 2];
    uint32_t nsmall = build_smalls(smalls, chunks);

    /* ---- textures made on the GPU ---- */
    WGPUShaderModule setup = a_shader(&bt, "setup", A_LIST(const char *, "a_common.wgsl", "pbr_setup.wgsl"));
    uint32_t mips = 0;
    for (uint32_t s = TEX; s; s >>= 1) mips++;
    WGPUTexture albedo = wgpuDeviceCreateTexture(bt.device, &(WGPUTextureDescriptor){.label = bt_sv("albedo"), .usage = SAMPLED | STORE | TARGET,
        .dimension = WGPUTextureDimension_2D, .size = {TEX, TEX, LAYERS}, .format = U8, .mipLevelCount = mips, .sampleCount = 1, .viewFormatCount = 1, .viewFormats = &SRGB});
    WGPUTexture normal = bt_texture(&bt, "normal", TEX, TEX, LAYERS, mips, 1, U8, SAMPLED | STORE | TARGET);
    WGPUTexture orm = bt_texture(&bt, "orm", TEX, TEX, LAYERS, mips, 1, U8, SAMPLED | STORE | TARGET);
    WGPUTexture sky = bt_texture(&bt, "sky cube", 256, 256, 6, 9, 1, HDR, SAMPLED | STORE | TARGET);
    WGPUTexture env = bt_texture(&bt, "prefiltered sky", 128, 128, 6, 6, 1, HDR, SAMPLED | STORE);
    WGPUTexture irr = bt_texture(&bt, "irradiance", 16, 16, 6, 1, 1, HDR, SAMPLED | STORE);
    WGPUTexture lut = bt_texture(&bt, "brdf table", 128, 128, 1, 1, 1, HDR, SAMPLED | STORE);
    WGPUSampler clamp = a_sampler(&bt, WGPUFilterMode_Linear, WGPUAddressMode_ClampToEdge, WGPUCompareFunction_Undefined, 1);
    WGPUComputePipeline mat_p = bt_compute(&bt, "materials", setup, "make_material", NULL), sky_p = bt_compute(&bt, "sky", setup, "make_sky", NULL);
    WGPUComputePipeline pre_p = bt_compute(&bt, "prefilter", setup, "prefilter", NULL), lut_p = bt_compute(&bt, "brdf", setup, "make_lut", NULL);
    float cube_params[8][64] = {{0}};
    for (int i = 0; i < 8; i++) {
        memcpy(cube_params[i], (float[]){sun.x, sun.y, sun.z, 0}, 16);
        cube_params[i][4] = i == 7 ? -1 : fmaxf((float)i / 5, 0.03f);
        cube_params[i][5] = i == 7 ? 4 : i ? (float)i * 0.6f + 0.6f : 0;
    }
    WGPUBuffer cube_b = bt_buffer(&bt, "cube params", sizeof cube_params, WGPUBufferUsage_Uniform, cube_params);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    WGPUComputePassEncoder cp = a_compute_pass(e, "make textures");
    once(&bt, cp, mat_p, "materials", NULL, A_LIST(WGPUBindGroupEntry,
        a_e_view(0, a_view(albedo, U8, ARR, 0, 1, 0, LAYERS)), a_e_view(1, a_view(normal, U8, ARR, 0, 1, 0, LAYERS)), a_e_view(2, a_view(orm, U8, ARR, 0, 1, 0, LAYERS))), TEX / 8, TEX / 8, LAYERS);
    once(&bt, cp, sky_p, "sky", NULL, A_LIST(WGPUBindGroupEntry,
        a_e_buf(3, cube_b, 0, 32), a_e_view(6, a_view(sky, HDR, ARR, 0, 1, 0, 6))), 32, 32, 6);
    once(&bt, cp, lut_p, "brdf", NULL, A_LIST(WGPUBindGroupEntry, a_e_view(7, a_view_all(lut))), 16, 16, 1);
    a_compute_end(cp);
    bt_submit(&bt, e);
    a_make_mips(&bt, albedo, SRGB, LAYERS, mips);
    a_make_mips(&bt, normal, U8, LAYERS, mips);
    a_make_mips(&bt, orm, U8, LAYERS, mips);
    a_make_mips(&bt, sky, HDR, 6, 9);
    e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    cp = a_compute_pass(e, "prefilter sky");
    WGPUTextureView sky_v = a_view(sky, HDR, CUBE, 0, 9, 0, 6);
    for (uint32_t i = 0; i < 7; i++) {
        uint32_t size = i < 6 ? 128u >> i : 16;
        WGPUTextureView dst = i < 6 ? a_view(env, HDR, ARR, i, 1, 0, 6) : a_view(irr, HDR, ARR, 0, 1, 0, 6);
        once(&bt, cp, pre_p, "prefilter", sky_v, A_LIST(WGPUBindGroupEntry, a_e_buf(3, cube_b, (i < 6 ? i : 7) * 256, 32), a_e_view(4, sky_v), a_e_sampler(5, clamp), a_e_view(6, dst)),
             (size + 7) / 8, (size + 7) / 8, 6);
    }
    a_compute_end(cp);
    bt_submit(&bt, e);

    /* ---- frame resources ---- */
    WGPUTexture shadow = bt_texture(&bt, "cascades", SHADOW, SHADOW, 4, 1, 1, DEPTH, SAMPLED | TARGET);
    WGPUTexture msaa = bt_texture(&bt, "hdr msaa", a.width, a.height, 1, 1, a.samples, HDR, TARGET);
    WGPUTexture depth = bt_texture(&bt, "depth msaa", a.width, a.height, 1, 1, a.samples, DEPTH, TARGET);
    WGPUTexture hdr = bt_texture(&bt, "hdr", a.width, a.height, 1, 1, 1, HDR, TARGET | SAMPLED);
    WGPUTexture out = bt_texture(&bt, "output", a.width, a.height, 1, 1, 1, SRGB, TARGET | WGPUTextureUsage_CopySrc);
    WGPUTextureView msaa_v = a_view_all(msaa), depth_v = a_view_all(depth), hdr_v = a_view_all(hdr), out_v = a_view_all(out), shadow_v[4];
    for (uint32_t i = 0; i < 4; i++) shadow_v[i] = a_view(shadow, DEPTH, D2, 0, 1, i, 1);
    APost post = a_post_create(&bt, hdr_v, a.width, a.height, SRGB, 0.6f, 0.6f);

    WGPUBuffer frame_b = bt_buffer(&bt, "frame", sizeof(Frame), WGPUBufferUsage_Uniform, NULL);
    WGPUBuffer casc_b = bt_buffer(&bt, "cascade matrices", 4 * 256, WGPUBufferUsage_Uniform, NULL);
    WGPUBuffer obj_b = bt_buffer(&bt, "objects", (uint64_t)nitems * STRIDE, WGPUBufferUsage_Uniform, NULL);
    WGPUBuffer small_b = bt_buffer(&bt, "smalls", nsmall * sizeof(Small), WGPUBufferUsage_Storage, smalls);
    free(smalls);

    const WGPUShaderStage V = WGPUShaderStage_Vertex, F = WGPUShaderStage_Fragment;
    const WGPUTextureSampleType FL = WGPUTextureSampleType_Float;
    WGPUBindGroupLayout frame_l = a_layout(&bt, "frame", A_LIST(WGPUBindGroupLayoutEntry, a_l_uniform(0, V | F, false, sizeof(Frame)), a_l_tex(1, F, WGPUTextureSampleType_Depth, ARR),
        a_l_sampler(2, F, WGPUSamplerBindingType_Comparison), a_l_tex(3, F, FL, CUBE), a_l_tex(4, F, FL, CUBE), a_l_tex(5, F, FL, D2), a_l_sampler(6, F, WGPUSamplerBindingType_Filtering)));
    WGPUBindGroupLayout object_l = a_layout(&bt, "object", A_LIST(WGPUBindGroupLayoutEntry, a_l_uniform(0, V, true, sizeof(Object)), a_l_storage(1, V, true)));
    WGPUBindGroupLayout material_l = a_layout(&bt, "material", A_LIST(WGPUBindGroupLayoutEntry, a_l_tex(0, F, FL, ARR), a_l_tex(1, F, FL, ARR), a_l_tex(2, F, FL, ARR), a_l_sampler(3, F, WGPUSamplerBindingType_Filtering)));
    WGPUBindGroupLayout casc_l = a_layout(&bt, "cascade", A_LIST(WGPUBindGroupLayoutEntry, a_l_uniform(7, V, true, 64)));
    WGPUPipelineLayout main_pl = a_pipeline_layout(&bt, A_LIST(WGPUBindGroupLayout, frame_l, object_l, material_l));
    WGPUPipelineLayout shadow_pl = a_pipeline_layout(&bt, A_LIST(WGPUBindGroupLayout, casc_l, object_l));
    WGPUBindGroup frame_g = a_group(&bt, "frame", frame_l, A_LIST(WGPUBindGroupEntry, a_e_buf(0, frame_b, 0, sizeof(Frame)), a_e_view(1, a_view_all(shadow)),
        a_e_sampler(2, a_sampler(&bt, WGPUFilterMode_Linear, WGPUAddressMode_ClampToEdge, WGPUCompareFunction_LessEqual, 1)),
        a_e_view(3, a_view(env, HDR, CUBE, 0, 6, 0, 6)), a_e_view(4, a_view(irr, HDR, CUBE, 0, 1, 0, 6)), a_e_view(5, a_view_all(lut)), a_e_sampler(6, clamp)));
    WGPUBindGroup object_g = a_group(&bt, "object", object_l, A_LIST(WGPUBindGroupEntry, a_e_buf(0, obj_b, 0, sizeof(Object)), a_e_buf(1, small_b, 0, nsmall * sizeof(Small))));
    WGPUBindGroup material_g = a_group(&bt, "material", material_l, A_LIST(WGPUBindGroupEntry, a_e_view(0, a_view(albedo, SRGB, ARR, 0, mips, 0, LAYERS)), a_e_view(1, a_view_all(normal)),
        a_e_view(2, a_view_all(orm)), a_e_sampler(3, a_sampler(&bt, WGPUFilterMode_Linear, WGPUAddressMode_Repeat, WGPUCompareFunction_Undefined, 8))));
    WGPUBindGroup casc_g = a_group(&bt, "cascade", casc_l, A_LIST(WGPUBindGroupEntry, a_e_buf(7, casc_b, 0, 64)));

    WGPUShaderModule m = a_shader(&bt, "pbr", A_LIST(const char *, "a_common.wgsl", "pbr_shadows.wgsl"));
    WGPUColorTargetState ct = {.format = HDR, .writeMask = WGPUColorWriteMask_All};
    WGPUVertexBufferLayout pos_only = A_VERTEX_LAYOUT;
    pos_only.attributeCount = 1;
    APipe d = {.label = "objects", .module = m, .vs = "object_vs", .fs = "lit_fs", .layout = main_pl, .nbuffers = 1, .buffers = &A_VERTEX_LAYOUT, .ntargets = 1, .targets = &ct,
               .depth = DEPTH, .depth_write = true, .samples = a.samples};
    WGPURenderPipeline obj_p = a_pipeline(&bt, &d);
    d.label = "rubble"; d.vs = "small_vs";
    WGPURenderPipeline small_p = a_pipeline(&bt, &d);
    d = (APipe){.label = "sky", .module = m, .vs = "sky_vs", .fs = "sky_fs", .layout = main_pl, .ntargets = 1, .targets = &ct, .depth = DEPTH, .depth_compare = WGPUCompareFunction_LessEqual, .samples = a.samples};
    WGPURenderPipeline sky_rp = a_pipeline(&bt, &d);
    d = (APipe){.label = "object shadows", .module = m, .vs = "object_shadow_vs", .layout = shadow_pl, .nbuffers = 1, .buffers = &pos_only, .depth = DEPTH, .depth_write = true, .bias = 2, .bias_slope = 2.0f};
    WGPURenderPipeline obj_sp = a_pipeline(&bt, &d);
    d.label = "rubble shadows"; d.vs = "small_shadow_vs";
    WGPURenderPipeline small_sp = a_pipeline(&bt, &d);

    uint8_t *staging = calloc(nitems, STRIDE);
    uint64_t draws = 0, dispatches = 0, tris = 0;
    AFrames fr = {0};
    for (uint32_t frame = 0; frame < a.frames; frame++) {
        a_frame_begin(&bt, &fr);
        float t = (float)frame / 30.0f;
        AV3 eye = a_v(4.6f * cosf(t * 0.35f), 5.2f + 1.0f * sinf(t * 0.3f), 62 - 3.0f * t), at = a_v(-2.5f, 6.0f, -40 - 3.0f * t);
        float zn = 0.2f, zf = 420, reach = 170;
        Frame f = {.view = bt_look_at(&eye.x, &at.x, (float[]){0, 1, 0})};
        f.view_proj = bt_mul(bt_perspective(0.95f, (float)a.width / (float)a.height, zn, zf), f.view);
        f.inv = bt_inverse(f.view_proj);
        memcpy(f.eye, &eye, 12);
        memcpy(f.sun, &sun, 12);
        memcpy(f.sun_color, (float[]){6.6f, 4.5f, 2.75f, 0}, 16);
        BtMat4 slice = bt_inverse(bt_mul(bt_perspective(0.95f, (float)a.width / (float)a.height, zn, reach), f.view));
        AV3 nf[8];
        for (int i = 0; i < 8; i++) nf[i] = a_transform(slice, a_v(i & 1 ? 1.0f : -1.0f, i & 2 ? 1.0f : -1.0f, i & 4 ? 1.0f : 0.0f));
        float ends[5] = {zn, 0, 0, 0, reach};
        for (int i = 1; i < 4; i++) {
            float k = (float)i / 4, lg = zn * powf(reach / zn, k), un = zn + (reach - zn) * k;
            ends[i] = 0.6f * lg + 0.4f * un;
        }
        AFrustum view_f = a_frustum(f.view_proj), casc_f[4];
        cascades(&f, nf, ends, sun, casc_f);
        wgpuQueueWriteBuffer(bt.queue, frame_b, 0, &f, sizeof f);
        for (uint32_t i = 0; i < 4; i++) wgpuQueueWriteBuffer(bt.queue, casc_b, i * 256, &f.cascade[i], 64);
        for (uint32_t i = 0; i < nitems; i++) {
            Item *it = &items[i];
            AV3 p = it->pos;
            p.y += it->bob * sinf(3 * t + (float)i);
            it->gpu.model = a_trs(p, it->yaw + it->spin * t, it->pitch, it->scale);
            memcpy(staging + (size_t)i * STRIDE, &it->gpu, sizeof(Object));
        }
        wgpuQueueWriteBuffer(bt.queue, obj_b, 0, staging, (size_t)nitems * STRIDE);

        e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
        for (uint32_t pass = 0; pass < 5; pass++) {
            bool main_pass = pass == 4;
            WGPURenderPassColorAttachment ca = a_color(msaa_v, a.samples > 1 ? hdr_v : NULL, WGPULoadOp_Clear, a.samples > 1 ? WGPUStoreOp_Discard : WGPUStoreOp_Store, 0, 0, 0, 1);
            if (a.samples == 1) ca.view = hdr_v;
            WGPURenderPassDepthStencilAttachment da = {.view = main_pass ? depth_v : shadow_v[pass], .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = main_pass ? WGPUStoreOp_Discard : WGPUStoreOp_Store, .depthClearValue = 1};
            WGPURenderPassEncoder r = a_pass(e, main_pass ? "main" : "shadow", main_pass, &ca, &da);
            const AFrustum *fru = main_pass ? &view_f : &casc_f[pass];
            int planes = main_pass ? 6 : 4;
            uint32_t zero = 0, off = pass * 256;
            wgpuRenderPassEncoderSetVertexBuffer(r, 0, geo.vb, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetIndexBuffer(r, geo.ib, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetPipeline(r, main_pass ? obj_p : obj_sp);
            if (main_pass) {
                wgpuRenderPassEncoderSetBindGroup(r, 0, frame_g, 0, NULL);
                wgpuRenderPassEncoderSetBindGroup(r, 2, material_g, 0, NULL);
            } else wgpuRenderPassEncoderSetBindGroup(r, 0, casc_g, 1, &off);
            for (uint32_t i = 0; i < nitems; i++) {
                const Item *it = &items[i];
                const ASub *s = pick(it->mesh, it->pos, it->radius, eye, pass);
                if (!main_pass && it->mesh == GROUND) continue;
                if (!a_sphere_visible(fru, it->pos, it->radius + it->bob, planes)) continue;
                uint32_t o = i * STRIDE;
                wgpuRenderPassEncoderSetBindGroup(r, 1, object_g, 1, &o);
                wgpuRenderPassEncoderDrawIndexed(r, s->index_count, 1, s->first_index, s->base_vertex, 0);
                draws++;
                tris += s->index_count / 3;
            }
            if (pass != 2 && pass != 3) {
                wgpuRenderPassEncoderSetPipeline(r, main_pass ? small_p : small_sp);
                wgpuRenderPassEncoderSetBindGroup(r, 1, object_g, 1, &zero);
                for (uint32_t k = 0; k < CHUNKS * CHUNKS * 2; k++) {
                    if (!a_sphere_visible(fru, chunks[k].c, chunks[k].r, planes)) continue;
                    const ASub *s = pick(k & 1 ? BRICK : ROCK, chunks[k].c, chunks[k].r, eye, pass);
                    wgpuRenderPassEncoderDrawIndexed(r, s->index_count, chunks[k].count, s->first_index, s->base_vertex, chunks[k].first);
                    draws++;
                    tris += (uint64_t)s->index_count / 3 * chunks[k].count;
                }
            }
            if (main_pass) {
                wgpuRenderPassEncoderSetPipeline(r, sky_rp);
                wgpuRenderPassEncoderDraw(r, 3, 1, 0, 0);
                draws++;
            }
            a_pass_end(r);
        }
        a_post_run(e, &post, post.down_g[0], post.tone_g, out_v);
        draws += post.mips;
        dispatches += post.mips;
        a_frame_end(&bt, &fr, e);
    }
    double cpu, wall;
    a_frames_done(&bt, &fr, &cpu, &wall);
    void *px = bt_read_texture(&bt, out, a.width, a.height, 4);
    bt_save_rgba8(&a, px, a.width, a.height);
    free(px);
    printf("{\"info\":\"pbr_shadows\",\"objects\":%u,\"instances\":%u,\"triangles_per_frame\":%llu}\n", nitems, nsmall, (unsigned long long)(tris / a.frames));
    return bt_finish(&bt, "pbr_shadows", &a, cpu, wall, draws / a.frames, dispatches / a.frames);
}
