/* Compute path tracer: about 520k triangles in a BVH built here, rendered progressively. */
#include "../common/b_util.h"

typedef struct { float pos[3]; uint32_t normal; } Vertex;
typedef struct { uint32_t v[3], material; } Triangle;
typedef struct { float lo[3]; uint32_t first; float hi[3]; uint32_t count; } Node;
typedef struct { float albedo[3]; uint32_t kind; float emission[3], roughness, absorption[3], ior, params[2][4]; } Material;
typedef struct { float corner[3], area, eu[3], p0, ev[3], p1, emission[3], p2; } Light;
typedef struct {
    float camera[16], lens[4];
    uint32_t size[2], light_count, frame;
    Light lights[4];
    Material materials[16];
} Scene;
typedef struct { uint32_t first_row, rows, sample, bounces; } Band;
enum { MATTE, METAL, GLASS, COATED, EMITTER };
enum { M_FLOOR, M_WALL, M_GOLD, M_GLASS, M_CERAMIC, M_PLINTH, M_CHROME, M_RED, M_TEAL, M_GREEN_GLASS, M_COPPER, M_LIGHT0 };
#define BANDS 6u

static BVec3 *g_pos;
static Triangle *g_tri;
static uint32_t g_nv, g_nt, g_cap_v, g_cap_t;

static uint32_t add_vertex(BVec3 p) {
    if (g_nv == g_cap_v) g_pos = realloc(g_pos, (g_cap_v = g_cap_v ? g_cap_v * 2 : 65536) * sizeof *g_pos);
    g_pos[g_nv] = p;
    return g_nv++;
}
static void add_triangle(uint32_t a, uint32_t b, uint32_t c, uint32_t m) {
    if (g_nt == g_cap_t) g_tri = realloc(g_tri, (g_cap_t = g_cap_t ? g_cap_t * 2 : 65536) * sizeof *g_tri);
    g_tri[g_nt++] = (Triangle){{a, b, c}, m};
}

typedef BVec3 (*Surface)(float u, float v, const float *k);
/* Grid over [0,1]^2. Closed directions share their edge vertices so normals stay smooth. */
static void add_surface(Surface f, const float *k, uint32_t nu, uint32_t nv, bool wrap_u, bool wrap_v, uint32_t material) {
    uint32_t base = g_nv, cu = nu + !wrap_u, cv = nv + !wrap_v;
    for (uint32_t j = 0; j < cv; j++) for (uint32_t i = 0; i < cu; i++) add_vertex(f((float)i / nu, (float)j / nv, k));
    for (uint32_t j = 0; j < nv; j++) for (uint32_t i = 0; i < nu; i++) {
        uint32_t i1 = (i + 1) % cu, j1 = (j + 1) % cv;
        uint32_t a = base + j * cu + i, b = base + j * cu + i1, c = base + j1 * cu + i1, d = base + j1 * cu + i;
        add_triangle(a, b, c, material);
        add_triangle(a, c, d, material);
    }
}

#define TAU 6.28318530718f
static BVec3 knot_center(float t) {
    float p = 2, q = 3, r = 1 + 0.42f * cosf(q * t);
    return b_v3(r * cosf(p * t), r * sinf(p * t), 0.55f * sinf(q * t));
}
/* k: centre, scale, tube radius, ridges */
static BVec3 knot(float u, float v, const float *k) {
    float t = u * TAU, a = v * TAU;
    BVec3 c = knot_center(t), d = b_norm(b_sub(knot_center(t + 0.002f), knot_center(t - 0.002f)));
    BVec3 side = b_norm(b_cross(d, b_v3(0.1f, 0.2f, 1))), up = b_cross(side, d);
    float r = k[4] * (1 + 0.07f * cosf(k[5] * a + 60 * t));
    BVec3 p = b_add(c, b_add(b_scale(side, r * cosf(a)), b_scale(up, r * sinf(a))));
    return b_add(b_scale(p, k[3]), b_v3(k[0], k[1], k[2]));
}
/* k: centre, radius, bump height, bump frequency */
static BVec3 ball(float u, float v, const float *k) {
    float a = u * TAU, b = (0.9995f - 0.999f * v) * TAU / 2, s = sinf(b);
    BVec3 n = b_v3(s * cosf(a), cosf(b), -s * sinf(a));
    float r = k[3] * (1 + k[4] * sinf(k[5] * n.x) * sinf(k[5] * n.y + 1) * sinf(k[5] * n.z + 2));
    return b_add(b_scale(n, r), b_v3(k[0], k[1], k[2]));
}
/* Superformula vase. k: centre, scale */
static BVec3 vase(float u, float v, const float *k) {
    float a = u * TAU, h = v * 2.2f;
    float prof = 0.34f + 0.30f * sinf(h * 1.9f + 0.4f) * expf(-0.25f * h) + 0.10f * powf(v, 8);
    float twist = a + 1.1f * h, r = prof * (1 + 0.075f * cosf(9 * twist));
    if (v < 0.004f) r = 0.001f;
    return b_add(b_scale(b_v3(r * cosf(a), h, -r * sinf(a)), k[3]), b_v3(k[0], k[1], k[2]));
}
/* Floor that curves up into the back wall. k: half width, depth in front, depth behind, wall height, radius, part */
static BVec3 cyclorama(float u, float v, const float *k) {
    float x = (2 * u - 1) * k[0], r = k[4], z0 = -k[2] + r, a = v * TAU / 4;
    if (k[5] == 0) return b_v3(x, 0, k[1] + (z0 - k[1]) * v);
    if (k[5] == 1) return b_v3(x, r - r * cosf(a), z0 - r * sinf(a));
    return b_v3(x, r + (k[3] - r) * v, -k[2]);
}
/* Rounded cylinder. k: centre of base, radius, height, bevel */
static BVec3 plinth(float u, float v, const float *k) {
    float a = u * TAU, r = k[3], h = k[4], b = k[5], y, s;
    if (v < 0.4f) { s = r; y = v / 0.4f * (h - b); }
    else if (v < 0.7f) { float t = (v - 0.4f) / 0.3f * TAU / 4; s = r - b + b * cosf(t); y = h - b + b * sinf(t); }
    else { s = (r - b) * (1 - (v - 0.7f) / 0.3f) + 1e-4f; y = h; }
    return b_v3(k[0] + s * cosf(a), k[1] + y, k[2] - s * sinf(a));
}

static void add_light(Scene *s, BVec3 center, BVec3 eu, BVec3 ev, BVec3 emission) {
    uint32_t i = s->light_count++, m = M_LIGHT0 + i;
    BVec3 c = b_sub(center, b_scale(b_add(eu, ev), 0.5f)), n = b_cross(eu, ev);
    s->lights[i] = (Light){{c.x, c.y, c.z}, sqrtf(b_dot(n, n)), {eu.x, eu.y, eu.z}, 0, {ev.x, ev.y, ev.z}, 0, {emission.x, emission.y, emission.z}, 0};
    s->materials[m] = (Material){.kind = EMITTER, .emission = {emission.x, emission.y, emission.z}, .ior = (float)i};
    uint32_t a = add_vertex(c), b = add_vertex(b_add(c, eu)), d = add_vertex(b_add(c, ev)), e = add_vertex(b_add(b_add(c, eu), ev));
    add_triangle(a, b, e, m);
    add_triangle(a, e, d, m);
}

static void build_scene(Scene *s) {
    Material *m = s->materials;
    m[M_FLOOR] = (Material){.albedo = {0.62f, 0.60f, 0.57f}, .kind = COATED, .roughness = 0.22f, .params = {{0.055f, 0.060f, 0.075f, 1.25f}, {0.04f}}};
    m[M_WALL] = (Material){.albedo = {0.30f, 0.36f, 0.42f}, .kind = MATTE};
    m[M_GOLD] = (Material){.albedo = {1.00f, 0.71f, 0.29f}, .kind = METAL, .roughness = 0.26f};
    m[M_GLASS] = (Material){.kind = GLASS, .ior = 1.5f, .absorption = {0.10f, 0.03f, 0.02f}};
    m[M_CERAMIC] = (Material){.albedo = {0.72f, 0.16f, 0.07f}, .kind = COATED, .roughness = 0.12f, .params = {{0}, {0.05f}}};
    m[M_PLINTH] = (Material){.albedo = {0.75f, 0.73f, 0.70f}, .kind = COATED, .roughness = 0.45f, .params = {{0}, {0.04f}}};
    m[M_CHROME] = (Material){.albedo = {0.92f, 0.93f, 0.94f}, .kind = METAL, .roughness = 0.05f};
    m[M_RED] = (Material){.albedo = {0.75f, 0.05f, 0.05f}, .kind = COATED, .roughness = 0.2f, .params = {{0}, {0.04f}}};
    m[M_TEAL] = (Material){.albedo = {0.03f, 0.40f, 0.42f}, .kind = COATED, .roughness = 0.3f, .params = {{0}, {0.04f}}};
    m[M_GREEN_GLASS] = (Material){.kind = GLASS, .ior = 1.52f, .absorption = {9.0f, 0.8f, 5.0f}};
    m[M_COPPER] = (Material){.albedo = {0.95f, 0.56f, 0.42f}, .kind = METAL, .roughness = 0.35f};

    float room[6] = {14, 9, 5.5f, 11, 2.5f, 0};
    add_surface(cyclorama, room, 24, 24, false, false, M_FLOOR);
    room[5] = 1; add_surface(cyclorama, room, 24, 32, false, false, M_WALL);
    room[5] = 2; add_surface(cyclorama, room, 24, 8, false, false, M_WALL);
    add_surface(plinth, (float[]){0, 0, -0.2f, 1.25f, 0.35f, 0.05f}, 256, 40, true, false, M_PLINTH);
    add_surface(knot, (float[]){0, 1.78f, -0.2f, 0.88f, 0.26f, 6}, 1400, 56, true, true, M_GOLD);
    add_surface(ball, (float[]){-2.55f, 0.95f, 0.55f, 0.95f, 0, 0}, 192, 96, true, false, M_GLASS);
    add_surface(vase, (float[]){2.65f, 0, 0.05f, 1.05f}, 360, 160, true, false, M_CERAMIC);
    add_surface(ball, (float[]){-4.3f, 1.25f, -2.1f, 1.25f, 0, 0}, 128, 64, true, false, M_CHROME);
    add_surface(ball, (float[]){4.6f, 0.92f, -1.9f, 0.85f, 0.10f, 7}, 160, 96, true, false, M_TEAL);
    /* Marbles scattered by dart throwing, kept clear of the big objects. */
    static const float big[][3] = {{0, -0.2f, 1.3f}, {-2.55f, 0.55f, 1.0f}, {2.65f, 0.05f, 0.75f}, {-4.3f, -2.1f, 1.3f}, {4.6f, -1.9f, 1.0f}};
    static const uint32_t kinds[] = {M_RED, M_CHROME, M_TEAL, M_GREEN_GLASS, M_COPPER, M_GLASS, M_GOLD, M_CERAMIC};
    float placed[90][3];
    uint32_t n = 0, seed = 7;
    for (uint32_t tries = 0; tries < 4000 && n < 90; tries++) {
        float x = (bt_randf(&seed) * 2 - 1) * 5.6f, z = -2.8f + bt_randf(&seed) * 6.0f, r = 0.08f + 0.15f * bt_randf(&seed) * bt_randf(&seed);
        bool ok = true;
        for (uint32_t i = 0; i < B_COUNT(big); i++) ok &= hypotf(x - big[i][0], z - big[i][1]) > big[i][2] + r;
        for (uint32_t i = 0; i < n; i++) ok &= hypotf(x - placed[i][0], z - placed[i][1]) > placed[i][2] + r + 0.02f;
        if (!ok) continue;
        placed[n][0] = x; placed[n][1] = z; placed[n][2] = r;
        add_surface(ball, (float[]){x, r, z, r, 0, 0}, 40, 20, true, false, kinds[n++ % B_COUNT(kinds)]);
    }
    add_light(s, b_v3(-4.2f, 6.6f, 3.2f), b_v3(2.6f, 0, 2.6f), b_v3(-1.6f, -1.6f, 1.6f), b_v3(15, 12.6f, 9.6f));
    add_light(s, b_v3(5.6f, 4.2f, 1.6f), b_v3(-0.6f, 0, -2.6f), b_v3(0.5f, -2.4f, -0.1f), b_v3(4.5f, 6.6f, 10.5f));
    add_light(s, b_v3(0.3f, 7.4f, -1.6f), b_v3(3.4f, 0, 0), b_v3(0, 0, 1.0f), b_v3(5.5f, 5.3f, 5.0f));
    /* Area lights shine along eu x ev; make sure that is towards the set. */
    for (uint32_t i = 0; i < s->light_count; i++) {
        Light *l = &s->lights[i];
        BVec3 nn = b_cross(b_v3(l->eu[0], l->eu[1], l->eu[2]), b_v3(l->ev[0], l->ev[1], l->ev[2]));
        BVec3 to = b_sub(b_v3(0, 1, 0), b_v3(l->corner[0], l->corner[1], l->corner[2]));
        if (b_dot(nn, to) <= 0) { fprintf(stderr, "light %u faces away\n", i); exit(2); }
    }
}

typedef struct { BVec3 lo, hi; } Box;
static Box empty_box(void) { return (Box){{1e30f, 1e30f, 1e30f}, {-1e30f, -1e30f, -1e30f}}; }
static Box grow(Box a, Box b) {
    return (Box){{fminf(a.lo.x, b.lo.x), fminf(a.lo.y, b.lo.y), fminf(a.lo.z, b.lo.z)}, {fmaxf(a.hi.x, b.hi.x), fmaxf(a.hi.y, b.hi.y), fmaxf(a.hi.z, b.hi.z)}};
}
static float half_area(Box b) { BVec3 d = b_sub(b.hi, b.lo); return d.x < 0 ? 0 : d.x * d.y + d.y * d.z + d.z * d.x; }
static float axis_of(BVec3 v, int a) { return a == 0 ? v.x : a == 1 ? v.y : v.z; }

/* Binned surface-area-heuristic BVH. Reorders g_tri so leaves are ranges. */
static Node *build_bvh(uint32_t *node_count, uint32_t *max_depth) {
    enum { BINS = 24, LEAF = 4 };
    Box *boxes = malloc(g_nt * sizeof *boxes);
    uint32_t *order = malloc(g_nt * sizeof *order);
    for (uint32_t i = 0; i < g_nt; i++) {
        boxes[i] = empty_box();
        for (int k = 0; k < 3; k++) boxes[i] = grow(boxes[i], (Box){g_pos[g_tri[i].v[k]], g_pos[g_tri[i].v[k]]});
        order[i] = i;
    }
    Node *nodes = calloc(2 * g_nt, sizeof *nodes);
    uint32_t n = 1;
    struct { uint32_t node, first, count, depth; } stack[128];
    int top = 0;
    stack[top++] = (typeof(stack[0])){0, 0, g_nt, 1};
    *max_depth = 0;
    while (top) {
        typeof(stack[0]) it = stack[--top];
        if (it.depth > *max_depth) *max_depth = it.depth;
        Box all = empty_box(), mid = empty_box();
        for (uint32_t i = it.first; i < it.first + it.count; i++) {
            Box b = boxes[order[i]];
            BVec3 c = b_scale(b_add(b.lo, b.hi), 0.5f);
            all = grow(all, b);
            mid = grow(mid, (Box){c, c});
        }
        Node *nd = &nodes[it.node];
        memcpy(nd->lo, &all.lo, 12);
        memcpy(nd->hi, &all.hi, 12);
        float best = 1e30f, best_scale = 0, best_lo = 0;
        int best_axis = -1, best_bin = 0;
        for (int a = 0; a < 3 && it.count > LEAF; a++) {
            float lo = axis_of(mid.lo, a), span = axis_of(mid.hi, a) - lo;
            if (span < 1e-7f) continue;
            float scale = BINS * 0.9999f / span;
            Box bin[BINS], left = empty_box(), right = empty_box();
            uint32_t cnt[BINS] = {0}, cl = 0, cr = 0;
            float right_cost[BINS];
            for (int b = 0; b < BINS; b++) bin[b] = empty_box();
            for (uint32_t i = it.first; i < it.first + it.count; i++) {
                Box b = boxes[order[i]];
                int k = (int)(((axis_of(b.lo, a) + axis_of(b.hi, a)) * 0.5f - lo) * scale);
                cnt[k]++;
                bin[k] = grow(bin[k], b);
            }
            for (int b = BINS - 1; b > 0; b--) { right = grow(right, bin[b]); cr += cnt[b]; right_cost[b] = half_area(right) * cr; }
            for (int b = 0; b < BINS - 1; b++) {
                left = grow(left, bin[b]);
                cl += cnt[b];
                float cost = half_area(left) * cl + right_cost[b + 1];
                if (cl && cl < it.count && cost < best) { best = cost; best_axis = a; best_bin = b; best_scale = scale; best_lo = lo; }
            }
        }
        uint32_t split = it.first + it.count / 2;
        if (best_axis < 0 || it.depth > 28) {
            if (it.count <= 8) { nd->first = it.first; nd->count = it.count; continue; }
        } else {
            uint32_t i = it.first, j = it.first + it.count;
            while (i < j) {
                Box b = boxes[order[i]];
                int k = (int)(((axis_of(b.lo, best_axis) + axis_of(b.hi, best_axis)) * 0.5f - best_lo) * best_scale);
                if (k <= best_bin) i++;
                else { uint32_t t = order[i]; order[i] = order[--j]; order[j] = t; }
            }
            split = i;
        }
        nd->first = n;
        nd->count = 0;
        stack[top++] = (typeof(stack[0])){n, it.first, split - it.first, it.depth + 1};
        stack[top++] = (typeof(stack[0])){n + 1, split, it.first + it.count - split, it.depth + 1};
        n += 2;
    }
    Triangle *sorted = malloc(g_nt * sizeof *sorted);
    for (uint32_t i = 0; i < g_nt; i++) sorted[i] = g_tri[order[i]];
    free(g_tri);
    g_tri = sorted;
    free(order);
    free(boxes);
    *node_count = n;
    return nodes;
}

static uint32_t oct_encode(BVec3 n) {
    float s = fabsf(n.x) + fabsf(n.y) + fabsf(n.z), x = n.x / s, y = n.y / s;
    if (n.z < 0) {
        float ox = (1 - fabsf(y)) * (x >= 0 ? 1.f : -1.f), oy = (1 - fabsf(x)) * (y >= 0 ? 1.f : -1.f);
        x = ox; y = oy;
    }
    return (uint32_t)(uint16_t)(int16_t)lrintf(x * 32767) | (uint32_t)(uint16_t)(int16_t)lrintf(y * 32767) << 16;
}

static void set_camera(Scene *s, const BtArgs *a, uint32_t frame) {
    float angle = 0.10f + 0.6f * sinf(frame * 0.02f);
    BVec3 at = b_v3(0, 1.25f, -0.2f), eye = b_add(at, b_v3(8.2f * sinf(angle), 1.75f, 8.2f * cosf(angle)));
    BVec3 z = b_norm(b_sub(eye, at)), x = b_norm(b_cross(b_v3(0, 1, 0), z)), y = b_cross(z, x);
    float cam[16] = {x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, eye.x, eye.y, eye.z, 1};
    memcpy(s->camera, cam, sizeof cam);
    s->lens[0] = tanf(0.5f * 0.66f);
    s->lens[1] = (float)a->width / a->height;
    s->lens[2] = 0.035f;
    s->lens[3] = 7.6f;
    s->frame = frame;
}

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, 1920, 1080, 1, 128);
    if (!a.samples) a.samples = 1;
    static Scene scene;
    build_scene(&scene);
    scene.size[0] = a.width;
    scene.size[1] = a.height;
    BVec3 *normals = calloc(g_nv, sizeof *normals);
    for (uint32_t i = 0; i < g_nt; i++) {
        const uint32_t *v = g_tri[i].v;
        BVec3 n = b_cross(b_sub(g_pos[v[1]], g_pos[v[0]]), b_sub(g_pos[v[2]], g_pos[v[0]]));
        for (int k = 0; k < 3; k++) normals[v[k]] = b_add(normals[v[k]], n);
    }
    Vertex *vertices = malloc(g_nv * sizeof *vertices);
    for (uint32_t i = 0; i < g_nv; i++) vertices[i] = (Vertex){{g_pos[i].x, g_pos[i].y, g_pos[i].z}, oct_encode(b_norm(normals[i]))};
    uint32_t node_count, depth;
    double tb = bt_now_ms();
    Node *nodes = build_bvh(&node_count, &depth);
    fprintf(stderr, "%u triangles, %u nodes, depth %u, built in %.0f ms\n", g_nt, node_count, depth, bt_now_ms() - tb);
    if (depth > 32) { fprintf(stderr, "BVH deeper than the shader's stack\n"); return 2; }

    Bt bt = bt_open();
    WGPUShaderModule m = bt_shader_file(&bt, "path_tracer.wgsl");
    WGPUBuffer b_scene = bt_buffer(&bt, "scene", sizeof scene, WGPUBufferUsage_Uniform, NULL);
    WGPUBuffer b_vert = bt_buffer(&bt, "vertices", g_nv * sizeof *vertices, WGPUBufferUsage_Storage, vertices);
    WGPUBuffer b_tri = bt_buffer(&bt, "triangles", g_nt * sizeof *g_tri, WGPUBufferUsage_Storage, g_tri);
    WGPUBuffer b_node = bt_buffer(&bt, "nodes", node_count * sizeof *nodes, WGPUBufferUsage_Storage, nodes);
    WGPUBuffer b_accum = bt_buffer(&bt, "accumulation", (uint64_t)a.width * a.height * 16, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, NULL);
    WGPUTexture target = bt_texture(&bt, "target", a.width, a.height, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_StorageBinding | WGPUTextureUsage_CopySrc);
    WGPUTextureView target_view = wgpuTextureCreateView(target, NULL);

    /* One slot per band and sample, picked with a dynamic offset. */
    uint32_t slots = BANDS * a.samples, rows = (a.height + BANDS - 1) / BANDS;
    uint8_t *band_data = calloc(slots, 256);
    for (uint32_t i = 0; i < slots; i++)
        *(Band *)(band_data + i * 256) = (Band){i % BANDS * rows, rows, i / BANDS, 8};
    WGPUBuffer b_band = bt_buffer(&bt, "bands", slots * 256, WGPUBufferUsage_Uniform, band_data);

    WGPUBindGroupLayoutEntry le[5] = {{.binding = 0, .visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_Uniform}}};
    for (uint32_t i = 1; i < 5; i++)
        le[i] = (WGPUBindGroupLayoutEntry){.binding = i, .visibility = WGPUShaderStage_Compute,
                                           .buffer = {.type = i < 4 ? WGPUBufferBindingType_ReadOnlyStorage : WGPUBufferBindingType_Storage}};
    WGPUBindGroupLayout layouts[2] = {
        wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 5, .entries = le}),
        b_dynamic_uniform_layout(&bt, WGPUShaderStage_Compute, sizeof(Band))};
    WGPUPipelineLayout layout = b_pipeline_layout(&bt, layouts, 2);
    WGPUConstantEntry constants[] = {{.key = bt_sv("GROUP_X"), .value = 8}, {.key = bt_sv("GROUP_Y"), .value = 8}};
    WGPUComputePipeline trace = b_compute_const(&bt, "trace", m, "trace", layout, constants, 2);
    WGPUComputePipeline resolve = bt_compute(&bt, "resolve", m, "resolve", NULL);
    WGPUBindGroup g_scene = B_GROUP(&bt, layouts[0], B_BUF(0, b_scene), B_BUF(1, b_vert), B_BUF(2, b_tri), B_BUF(3, b_node), B_BUF(4, b_accum));
    WGPUBindGroup g_band = B_GROUP(&bt, layouts[1], B_RANGE(0, b_band, 0, sizeof(Band)));
    WGPUBindGroup g_resolve = B_CGROUP(&bt, resolve, 0, B_BUF(0, b_scene), B_BUF(4, b_accum), B_TEX(5, target_view));

    double t0 = bt_now_ms(), cpu = 0;
    uint64_t dispatches = 0;
    for (uint32_t f = 0; f < a.frames; f++) {
        set_camera(&scene, &a, f);
        wgpuQueueWriteBuffer(bt.queue, b_scene, 0, &scene, sizeof scene);
        for (uint32_t i = 0; i < slots; i++) {
            double c0 = bt_now_ms();
            WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
            WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
            wgpuComputePassEncoderSetPipeline(c, trace);
            wgpuComputePassEncoderSetBindGroup(c, 0, g_scene, 0, NULL);
            wgpuComputePassEncoderSetBindGroup(c, 1, g_band, 1, &(uint32_t){i * 256});
            wgpuComputePassEncoderDispatchWorkgroups(c, (a.width + 7) / 8, (rows + 7) / 8, 1);
            wgpuComputePassEncoderEnd(c);
            wgpuComputePassEncoderRelease(c);
            dispatches++;
            if (i + 1 == slots) { b_dispatch(e, resolve, &g_resolve, 1, (a.width + 7) / 8, (a.height + 7) / 8, 1); dispatches++; }
            cpu += bt_now_ms() - c0;
            b_submit(&bt, e);
        }
    }
    bt_wait(&bt);
    double wall = bt_now_ms() - t0;
    void *px = bt_read_texture(&bt, target, a.width, a.height, 4);
    bt_save_rgba8(&a, px, a.width, a.height);
    free(px);
    return bt_finish(&bt, "path_tracer", &a, cpu / a.frames, wall / a.frames, 0, dispatches);
}
