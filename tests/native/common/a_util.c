#include "a_util.h"
#include <stddef.h>

/* ---- maths ---- */
BtMat4 a_identity(void) { return (BtMat4){{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}}; }
BtMat4 a_trs(AV3 t, float yaw, float pitch, AV3 s) {
    float cy = cosf(yaw), sy = sinf(yaw), cx = cosf(pitch), sx = sinf(pitch);
    return (BtMat4){{cy * s.x, 0, -sy * s.x, 0, sy * sx * s.y, cx * s.y, cy * sx * s.y, 0,
                     sy * cx * s.z, -sx * s.z, cy * cx * s.z, 0, t.x, t.y, t.z, 1}};
}
AV3 a_transform(BtMat4 m, AV3 p) {
    float w = m.m[3] * p.x + m.m[7] * p.y + m.m[11] * p.z + m.m[15];
    return a_v((m.m[0] * p.x + m.m[4] * p.y + m.m[8] * p.z + m.m[12]) / w, (m.m[1] * p.x + m.m[5] * p.y + m.m[9] * p.z + m.m[13]) / w,
               (m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z + m.m[14]) / w);
}
AFrustum a_frustum(BtMat4 m) {
    AFrustum f;
    for (int i = 0; i < 4; i++) {
        float r0 = m.m[i * 4], r1 = m.m[i * 4 + 1], r2 = m.m[i * 4 + 2], r3 = m.m[i * 4 + 3];
        f.p[0][i] = r3 + r0; f.p[1][i] = r3 - r0; f.p[2][i] = r3 + r1;
        f.p[3][i] = r3 - r1; f.p[4][i] = r3 - r2; f.p[5][i] = r2;
    }
    for (int i = 0; i < 6; i++) {
        float l = sqrtf(f.p[i][0] * f.p[i][0] + f.p[i][1] * f.p[i][1] + f.p[i][2] * f.p[i][2]);
        for (int k = 0; k < 4; k++) f.p[i][k] /= l;
    }
    return f;
}
bool a_sphere_visible(const AFrustum *f, AV3 c, float r, int n) {
    for (int i = 0; i < n; i++) if (f->p[i][0] * c.x + f->p[i][1] * c.y + f->p[i][2] * c.z + f->p[i][3] < -r) return false;
    return true;
}

/* ---- meshes ---- */
uint32_t a_mesh_vertex(AMesh *m, AV3 p, AV3 n, float u, float v) {
    if (m->nv == m->cv) { m->cv = m->cv ? m->cv * 2 : 256; m->v = realloc(m->v, m->cv * sizeof *m->v); }
    m->v[m->nv] = (AVertex){p, n, u, v, {1, 0, 0}, 1};
    return m->nv++;
}
void a_mesh_tri(AMesh *m, uint32_t a, uint32_t b, uint32_t c) {
    if (m->ni + 3 > m->ci) { m->ci = m->ci ? m->ci * 2 : 768; m->i = realloc(m->i, m->ci * sizeof *m->i); }
    m->i[m->ni++] = a; m->i[m->ni++] = b; m->i[m->ni++] = c;
}
void a_mesh_grid(AMesh *m, uint32_t base, uint32_t cols, uint32_t rows) {
    for (uint32_t y = 0; y < rows; y++) for (uint32_t x = 0; x < cols; x++) {
        uint32_t a = base + y * (cols + 1) + x, b = a + 1, c = a + cols + 1, d = c + 1;
        a_mesh_tri(m, a, c, b);
        a_mesh_tri(m, b, c, d);
    }
}
AMesh a_mesh_sphere(float r, uint32_t slices, uint32_t stacks, float urep, float vrep) {
    AMesh m = {0};
    for (uint32_t y = 0; y <= stacks; y++) for (uint32_t x = 0; x <= slices; x++) {
        float th = A_PI * (float)y / (float)stacks, ph = 2 * A_PI * (float)x / (float)slices;
        AV3 n = a_v(sinf(th) * sinf(ph), cosf(th), sinf(th) * cosf(ph));
        a_mesh_vertex(&m, a_scale(n, r), n, urep * (float)x / (float)slices, vrep * (float)y / (float)stacks);
    }
    a_mesh_grid(&m, 0, slices, stacks);
    return m;
}
AMesh a_mesh_box(AV3 h, float bevel, uint32_t steps, float uvs) {
    /* Six grids whose lines crowd into the bevel; every point is pushed out from the inner box. */
    AMesh m = {0};
    static const AV3 N[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    static const AV3 U[6] = {{0, 0, -1}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}, {1, 0, 0}, {-1, 0, 0}};
    uint32_t lines = bevel > 0 ? 2 * steps + 1 : 1;
    AV3 in = a_v(h.x - bevel, h.y - bevel, h.z - bevel);
    for (int f = 0; f < 6; f++) {
        AV3 n = N[f], u = U[f], v = a_cross(n, u);
        float hu = fabsf(a_dot(u, h)), hv = fabsf(a_dot(v, h)), hn = fabsf(a_dot(n, h));
        uint32_t base = m.nv;
        for (uint32_t y = 0; y <= lines; y++) for (uint32_t x = 0; x <= lines; x++) {
            float c[2];
            uint32_t k[2] = {x, y};
            float hh[2] = {hu, hv};
            for (int j = 0; j < 2; j++) {
                if (bevel <= 0) c[j] = k[j] ? hh[j] : -hh[j];
                else {
                    /* tan spacing keeps the arc steps even after normalising */
                    bool lo = k[j] <= steps;
                    float t = lo ? 1 - (float)k[j] / (float)steps : (float)(k[j] - steps - 1) / (float)steps;
                    float e = hh[j] - bevel + bevel * tanf(t * A_PI / 4);
                    c[j] = lo ? -e : e;
                }
            }
            AV3 p = a_add(a_add(a_scale(n, hn), a_scale(u, c[0])), a_scale(v, c[1])), nn = n;
            if (bevel > 0) {
                AV3 q = a_v(fmaxf(-in.x, fminf(in.x, p.x)), fmaxf(-in.y, fminf(in.y, p.y)), fmaxf(-in.z, fminf(in.z, p.z)));
                nn = a_norm(a_sub(p, q));
                p = a_add(q, a_scale(nn, bevel));
            }
            a_mesh_vertex(&m, p, nn, (c[0] + hu) * uvs, (hv - c[1]) * uvs);
        }
        for (uint32_t y = 0; y < lines; y++) for (uint32_t x = 0; x < lines; x++) {
            uint32_t a = base + y * (lines + 1) + x, b = a + 1, c = a + lines + 1, d = c + 1;
            a_mesh_tri(&m, a, b, c);
            a_mesh_tri(&m, b, d, c);
        }
    }
    return m;
}
AMesh a_mesh_plane(float half, uint32_t cells, float uvs) {
    AMesh m = {0};
    for (uint32_t y = 0; y <= cells; y++) for (uint32_t x = 0; x <= cells; x++) {
        float px = ((float)x / (float)cells * 2 - 1) * half, pz = ((float)y / (float)cells * 2 - 1) * half;
        a_mesh_vertex(&m, a_v(px, 0, pz), a_v(0, 1, 0), px * uvs, pz * uvs);
    }
    a_mesh_grid(&m, 0, cells, cells);
    return m;
}
static AV3 knot_at(float t, float r, int p, int q) {
    float c = (2 + cosf((float)q * t)) * r / 3;
    return a_v(c * cosf((float)p * t), r / 3 * 1.4f * sinf((float)q * t), c * sinf((float)p * t));
}
AMesh a_mesh_knot(float r, float tube, int p, int q, uint32_t segs, uint32_t sides, float urep) {
    AMesh m = {0};
    for (uint32_t s = 0; s <= segs; s++) {
        float t = 2 * A_PI * (float)(s % segs) / (float)segs;
        AV3 a = knot_at(t, r, p, q), b = knot_at(t + 0.01f, r, p, q);
        AV3 d = a_norm(a_sub(b, a)), bi = a_norm(a_cross(d, a_add(a, b))), nn = a_cross(bi, d);
        for (uint32_t k = 0; k <= sides; k++) {
            float w = 2 * A_PI * (float)k / (float)sides;
            AV3 n = a_add(a_scale(nn, cosf(w)), a_scale(bi, -sinf(w)));
            a_mesh_vertex(&m, a_add(a, a_scale(n, tube)), n, (float)k / (float)sides, urep * (float)s / (float)segs);
        }
    }
    a_mesh_grid(&m, 0, sides, segs);
    return m;
}
AMesh a_mesh_lathe(const float (*pr)[2], uint32_t points, uint32_t slices, float urep, uint32_t flutes, float depth, uint32_t mask) {
    AMesh m = {0};
    float along = 0;
    for (uint32_t s = 0; s + 1 < points; s++) {
        float r0 = pr[s][0], y0 = pr[s][1], r1 = pr[s + 1][0], y1 = pr[s + 1][1], len = hypotf(r1 - r0, y1 - y0);
        bool fl = flutes && (mask >> s & 1);
        uint32_t base = m.nv;
        for (int e = 0; e < 2; e++) for (uint32_t k = 0; k <= slices; k++) {
            float w = 2 * A_PI * (float)(k % slices) / (float)slices, r = e ? r1 : r0, dr = 0;
            if (fl) {
                float ph = (float)flutes * w, c = 0.5f - 0.5f * cosf(ph);
                r -= depth * sqrtf(c);
                dr = -depth * 0.25f * (float)flutes * sinf(ph) / sqrtf(c + 0.02f);
            }
            AV3 out = a_v(sinf(w), 0, cosf(w)), side = a_v(cosf(w), 0, -sinf(w));
            AV3 n = a_add(a_scale(out, (y1 - y0) / len), a_v(0, (r0 - r1) / len, 0));
            if (fl) n = a_add(n, a_scale(side, -dr / r));
            a_mesh_vertex(&m, a_v(out.x * r, e ? y1 : y0, out.z * r), a_norm(n), urep * (float)k / (float)slices, -(along + (e ? len : 0)));
        }
        for (uint32_t k = 0; k < slices; k++) {
            uint32_t a = base + k, b = a + 1, c = a + slices + 1, d = c + 1;
            if (r0 > 0) a_mesh_tri(&m, a, b, c);
            if (r1 > 0) a_mesh_tri(&m, b, d, c);
        }
        along += len;
    }
    return m;
}
static float lattice(uint32_t seed, int x, int y, int z) {
    uint32_t h = seed + (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)z * 83492791u;
    h = (h ^ h >> 15) * 0x2c1b3c6du; h = (h ^ h >> 12) * 0x297a2d39u; h ^= h >> 15;
    return (float)(h >> 8) / 16777216.0f;
}
static float noise3(uint32_t seed, AV3 p) {
    int x = (int)floorf(p.x), y = (int)floorf(p.y), z = (int)floorf(p.z);
    float f[3] = {p.x - (float)x, p.y - (float)y, p.z - (float)z}, r = 0;
    for (int i = 0; i < 3; i++) f[i] = f[i] * f[i] * (3 - 2 * f[i]);
    for (int i = 0; i < 8; i++)
        r += lattice(seed, x + (i & 1), y + (i >> 1 & 1), z + (i >> 2)) * (i & 1 ? f[0] : 1 - f[0]) * (i & 2 ? f[1] : 1 - f[1]) * (i & 4 ? f[2] : 1 - f[2]);
    return r;
}
AMesh a_mesh_rock(uint32_t seed, uint32_t slices, uint32_t stacks) {
    AMesh m = a_mesh_sphere(1, slices, stacks, 2, 1);
    for (uint32_t i = 0; i < m.nv; i++) {
        AV3 d = m.v[i].p;
        if (i % (slices + 1) == slices) d = m.v[i - slices].n;                        /* close the seam exactly */
        float r = 0.55f + 0.6f * noise3(seed, a_add(a_scale(d, 1.3f), a_v(9, 9, 9))) + 0.25f * noise3(seed + 7, a_add(a_scale(d, 3.1f), a_v(20, 20, 20)));
        m.v[i].p = a_v(d.x * r, d.y * r * 0.8f, d.z * r);
    }
    a_mesh_normals(&m);
    for (uint32_t y = 0; y <= stacks; y++) {
        AVertex *a = &m.v[y * (slices + 1)], *b = a + slices;
        a->n = b->n = a_norm(a_add(a->n, b->n));
    }
    return m;
}
void a_mesh_append(AMesh *d, const AMesh *s, BtMat4 x) {
    uint32_t base = d->nv;
    AV3 c0 = a_v(x.m[0], x.m[1], x.m[2]), c1 = a_v(x.m[4], x.m[5], x.m[6]), c2 = a_v(x.m[8], x.m[9], x.m[10]);
    for (uint32_t i = 0; i < s->nv; i++) {
        AV3 n = s->v[i].n;   /* columns are orthogonal: the inverse transpose divides by their squared length */
        n = a_add(a_add(a_scale(c0, n.x / a_dot(c0, c0)), a_scale(c1, n.y / a_dot(c1, c1))), a_scale(c2, n.z / a_dot(c2, c2)));
        a_mesh_vertex(d, a_transform(x, s->v[i].p), a_norm(n), s->v[i].u, s->v[i].v);
    }
    for (uint32_t i = 0; i < s->ni; i += 3) a_mesh_tri(d, base + s->i[i], base + s->i[i + 1], base + s->i[i + 2]);
}
void a_mesh_normals(AMesh *m) {
    for (uint32_t i = 0; i < m->nv; i++) m->v[i].n = a_v(0, 0, 0);
    for (uint32_t i = 0; i < m->ni; i += 3) {
        AVertex *a = &m->v[m->i[i]], *b = &m->v[m->i[i + 1]], *c = &m->v[m->i[i + 2]];
        AV3 n = a_cross(a_sub(b->p, a->p), a_sub(c->p, a->p));
        a->n = a_add(a->n, n); b->n = a_add(b->n, n); c->n = a_add(c->n, n);
    }
    for (uint32_t i = 0; i < m->nv; i++) m->v[i].n = a_norm(m->v[i].n);
}
void a_mesh_tangents(AMesh *m) {
    AV3 *t = calloc(m->nv, sizeof *t), *s = calloc(m->nv, sizeof *s);
    for (uint32_t i = 0; i < m->ni; i += 3) {
        uint32_t k[3] = {m->i[i], m->i[i + 1], m->i[i + 2]};
        AVertex *a = &m->v[k[0]], *b = &m->v[k[1]], *c = &m->v[k[2]];
        AV3 e1 = a_sub(b->p, a->p), e2 = a_sub(c->p, a->p);
        float u1 = b->u - a->u, v1 = b->v - a->v, u2 = c->u - a->u, v2 = c->v - a->v, d = u1 * v2 - u2 * v1;
        if (fabsf(d) < 1e-12f) continue;
        AV3 tt = a_scale(a_sub(a_scale(e1, v2), a_scale(e2, v1)), 1 / d), bb = a_scale(a_sub(a_scale(e2, u1), a_scale(e1, u2)), 1 / d);
        for (int j = 0; j < 3; j++) { t[k[j]] = a_add(t[k[j]], tt); s[k[j]] = a_add(s[k[j]], bb); }
    }
    for (uint32_t i = 0; i < m->nv; i++) {
        AV3 n = m->v[i].n, o = a_sub(t[i], a_scale(n, a_dot(n, t[i])));
        if (a_dot(o, o) < 1e-12f) o = a_cross(n, fabsf(n.y) < 0.9f ? a_v(0, 1, 0) : a_v(1, 0, 0));
        m->v[i].t = a_norm(o);
        m->v[i].tw = a_dot(a_cross(n, m->v[i].t), s[i]) < 0 ? -1.0f : 1.0f;
    }
    free(t); free(s);
}
float a_mesh_radius(const AMesh *m) {
    float r = 0;
    for (uint32_t i = 0; i < m->nv; i++) r = fmaxf(r, a_dot(m->v[i].p, m->v[i].p));
    return sqrtf(r);
}
void a_mesh_free(AMesh *m) { free(m->v); free(m->i); *m = (AMesh){0}; }

static const WGPUVertexAttribute PACKED_ATTRS[4] = {
    {.format = WGPUVertexFormat_Float32x3, .offset = 0, .shaderLocation = 0},
    {.format = WGPUVertexFormat_Snorm16x4, .offset = 12, .shaderLocation = 1},
    {.format = WGPUVertexFormat_Snorm16x4, .offset = 20, .shaderLocation = 2},
    {.format = WGPUVertexFormat_Float32x2, .offset = 28, .shaderLocation = 3}};
const WGPUVertexBufferLayout A_VERTEX_LAYOUT = {.stepMode = WGPUVertexStepMode_Vertex, .arrayStride = sizeof(APacked), .attributeCount = 4, .attributes = PACKED_ATTRS};
_Static_assert(sizeof(APacked) == 36 && offsetof(APacked, uv) == 28, "vertex layout");
static int16_t sn(float f) { return (int16_t)lrintf(fmaxf(-1, fminf(1, f)) * 32767); }
APacked *a_mesh_pack(const AMesh *m) {
    APacked *p = malloc(m->nv * sizeof *p);
    for (uint32_t i = 0; i < m->nv; i++) {
        const AVertex *v = &m->v[i];
        p[i] = (APacked){{v->p.x, v->p.y, v->p.z}, {sn(v->n.x), sn(v->n.y), sn(v->n.z), 0}, {sn(v->t.x), sn(v->t.y), sn(v->t.z), sn(v->tw)}, {v->u, v->v}};
    }
    return p;
}
uint32_t a_geo_add(AGeo *g, AMesh m) {
    if (g->count == A_MAX_SUBS) { fprintf(stderr, "too many meshes\n"); exit(2); }
    g->sub[g->count] = (ASub){g->all.ni, m.ni, (int32_t)g->all.nv, a_mesh_radius(&m)};
    a_mesh_tangents(&m);
    for (uint32_t i = 0; i < m.nv; i++) {
        a_mesh_vertex(&g->all, m.v[i].p, m.v[i].n, m.v[i].u, m.v[i].v);
        g->all.v[g->all.nv - 1] = m.v[i];
    }
    for (uint32_t i = 0; i < m.ni; i += 3) a_mesh_tri(&g->all, m.i[i], m.i[i + 1], m.i[i + 2]);
    a_mesh_free(&m);
    return g->count++;
}
void a_geo_upload(Bt *bt, AGeo *g) {
    APacked *p = a_mesh_pack(&g->all);
    g->vb = bt_buffer(bt, "vertices", g->all.nv * sizeof *p, WGPUBufferUsage_Vertex, p);
    g->ib = bt_buffer(bt, "indices", g->all.ni * 4ull, WGPUBufferUsage_Index, g->all.i);
    free(p);
    a_mesh_free(&g->all);
}

/* ---- short descriptors ---- */
WGPUBindGroupLayoutEntry a_l_uniform(uint32_t b, WGPUShaderStage vis, bool dyn, uint64_t size) {
    return (WGPUBindGroupLayoutEntry){.binding = b, .visibility = vis, .buffer = {.type = WGPUBufferBindingType_Uniform, .hasDynamicOffset = dyn, .minBindingSize = size}};
}
WGPUBindGroupLayoutEntry a_l_storage(uint32_t b, WGPUShaderStage vis, bool ro) {
    return (WGPUBindGroupLayoutEntry){.binding = b, .visibility = vis, .buffer = {.type = ro ? WGPUBufferBindingType_ReadOnlyStorage : WGPUBufferBindingType_Storage}};
}
WGPUBindGroupLayoutEntry a_l_tex(uint32_t b, WGPUShaderStage vis, WGPUTextureSampleType t, WGPUTextureViewDimension d) {
    return (WGPUBindGroupLayoutEntry){.binding = b, .visibility = vis, .texture = {.sampleType = t, .viewDimension = d}};
}
WGPUBindGroupLayoutEntry a_l_store(uint32_t b, WGPUTextureFormat f, WGPUTextureViewDimension d) {
    return (WGPUBindGroupLayoutEntry){.binding = b, .visibility = WGPUShaderStage_Compute, .storageTexture = {.access = WGPUStorageTextureAccess_WriteOnly, .format = f, .viewDimension = d}};
}
WGPUBindGroupLayoutEntry a_l_sampler(uint32_t b, WGPUShaderStage vis, WGPUSamplerBindingType t) {
    return (WGPUBindGroupLayoutEntry){.binding = b, .visibility = vis, .sampler = {.type = t}};
}
WGPUBindGroupLayout a_layout(Bt *bt, const char *label, size_t n, const WGPUBindGroupLayoutEntry *e) {
    return wgpuDeviceCreateBindGroupLayout(bt->device, &(WGPUBindGroupLayoutDescriptor){.label = bt_sv(label), .entryCount = n, .entries = e});
}
WGPUPipelineLayout a_pipeline_layout(Bt *bt, size_t n, const WGPUBindGroupLayout *l) {
    return wgpuDeviceCreatePipelineLayout(bt->device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = n, .bindGroupLayouts = l});
}
WGPUBindGroupEntry a_e_buf(uint32_t b, WGPUBuffer buf, uint64_t off, uint64_t size) { return (WGPUBindGroupEntry){.binding = b, .buffer = buf, .offset = off, .size = size}; }
WGPUBindGroupEntry a_e_view(uint32_t b, WGPUTextureView v) { return (WGPUBindGroupEntry){.binding = b, .textureView = v}; }
WGPUBindGroupEntry a_e_sampler(uint32_t b, WGPUSampler s) { return (WGPUBindGroupEntry){.binding = b, .sampler = s}; }
WGPUBindGroup a_group(Bt *bt, const char *label, WGPUBindGroupLayout l, size_t n, const WGPUBindGroupEntry *e) {
    return wgpuDeviceCreateBindGroup(bt->device, &(WGPUBindGroupDescriptor){.label = bt_sv(label), .layout = l, .entryCount = n, .entries = e});
}
WGPUTextureView a_view(WGPUTexture t, WGPUTextureFormat f, WGPUTextureViewDimension d, uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers) {
    /* an sRGB view cannot inherit the texture's storage usage */
    WGPUTextureUsage u = f == WGPUTextureFormat_RGBA8UnormSrgb ? wgpuTextureGetUsage(t) & ~WGPUTextureUsage_StorageBinding : WGPUTextureUsage_None;
    return wgpuTextureCreateView(t, &(WGPUTextureViewDescriptor){.usage = u, .format = f, .dimension = d, .baseMipLevel = mip, .mipLevelCount = mips, .baseArrayLayer = layer, .arrayLayerCount = layers, .aspect = WGPUTextureAspect_All});
}
WGPUTextureView a_view_all(WGPUTexture t) { return wgpuTextureCreateView(t, NULL); }
WGPUSampler a_sampler(Bt *bt, WGPUFilterMode f, WGPUAddressMode m, WGPUCompareFunction cmp, uint16_t aniso) {
    return wgpuDeviceCreateSampler(bt->device, &(WGPUSamplerDescriptor){.addressModeU = m, .addressModeV = m, .addressModeW = m, .magFilter = f, .minFilter = f,
        .mipmapFilter = f == WGPUFilterMode_Linear ? WGPUMipmapFilterMode_Linear : WGPUMipmapFilterMode_Nearest, .lodMaxClamp = 32, .compare = cmp, .maxAnisotropy = aniso ? aniso : 1});
}
WGPURenderPipeline a_pipeline(Bt *bt, const APipe *p) {
    WGPUStencilFaceState keep = {.compare = WGPUCompareFunction_Always, .failOp = WGPUStencilOperation_Keep, .depthFailOp = WGPUStencilOperation_Keep, .passOp = WGPUStencilOperation_Keep};
    WGPUDepthStencilState ds = {.format = p->depth, .depthWriteEnabled = p->depth_write ? WGPUOptionalBool_True : WGPUOptionalBool_False,
        .depthCompare = p->depth_compare ? p->depth_compare : WGPUCompareFunction_Less, .stencilFront = keep, .stencilBack = keep,
        .stencilReadMask = ~0u, .stencilWriteMask = ~0u, .depthBias = p->bias, .depthBiasSlopeScale = p->bias_slope};
    WGPUFragmentState fs = {.module = p->module, .entryPoint = bt_sv(p->fs), .targetCount = p->ntargets, .targets = p->targets, .constantCount = p->nconst, .constants = p->constants};
    WGPURenderPipelineDescriptor d = {
        .label = bt_sv(p->label), .layout = p->layout,
        .vertex = {.module = p->module, .entryPoint = bt_sv(p->vs), .bufferCount = p->nbuffers, .buffers = p->buffers},
        .primitive = {.topology = p->topology ? p->topology : WGPUPrimitiveTopology_TriangleList, .frontFace = WGPUFrontFace_CCW, .cullMode = p->cull ? p->cull : WGPUCullMode_Back},
        .depthStencil = p->depth_stencil ? p->depth_stencil : p->depth ? &ds : NULL,
        .multisample = {.count = p->samples ? p->samples : 1, .mask = ~0u}, .fragment = p->fs ? &fs : NULL};
    return wgpuDeviceCreateRenderPipeline(bt->device, &d);
}
WGPUShaderModule a_shader(Bt *bt, const char *label, size_t n, const char *const *files) {
    const char *dir = getenv("BT_SHADER_DIR");
    char base[1024], path[2048];
    if (dir) snprintf(base, sizeof base, "%s", dir);
    else {
        snprintf(base, sizeof base, "%s", __FILE__);
        char *cut = strrchr(base, '/');
        snprintf(cut ? cut : base, sizeof base - (size_t)(cut ? cut - base : 0), "%s", cut ? "/../scenes" : "../scenes");
    }
    char *all = calloc(1, 1);
    size_t len = 0;
    for (size_t i = 0; i < n; i++) {
        snprintf(path, sizeof path, "%s/%s", base, files[i]);
        char *s = bt_read_file(path);
        size_t k = strlen(s);
        all = realloc(all, len + k + 2);
        memcpy(all + len, s, k);
        len += k;
        all[len++] = '\n';
        all[len] = 0;
        free(s);
    }
    WGPUShaderModule m = bt_shader(bt, label, all);
    free(all);
    return m;
}
WGPURenderPassColorAttachment a_color(WGPUTextureView v, WGPUTextureView res, WGPULoadOp load, WGPUStoreOp store, double r, double g, double b, double al) {
    return (WGPURenderPassColorAttachment){.view = v, .resolveTarget = res, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = load, .storeOp = store, .clearValue = {r, g, b, al}};
}
WGPURenderPassEncoder a_pass(WGPUCommandEncoder e, const char *label, size_t n, const WGPURenderPassColorAttachment *c, const WGPURenderPassDepthStencilAttachment *d) {
    return wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.label = bt_sv(label), .colorAttachmentCount = n, .colorAttachments = c, .depthStencilAttachment = d});
}
void a_pass_end(WGPURenderPassEncoder p) { wgpuRenderPassEncoderEnd(p); wgpuRenderPassEncoderRelease(p); }
WGPUComputePassEncoder a_compute_pass(WGPUCommandEncoder e, const char *label) {
    return wgpuCommandEncoderBeginComputePass(e, &(WGPUComputePassDescriptor){.label = bt_sv(label)});
}
void a_compute_end(WGPUComputePassEncoder p) { wgpuComputePassEncoderEnd(p); wgpuComputePassEncoderRelease(p); }
void a_dispatch(WGPUComputePassEncoder p, WGPUComputePipeline pipe, WGPUBindGroup g, uint32_t x, uint32_t y, uint32_t z) {
    wgpuComputePassEncoderSetPipeline(p, pipe);
    wgpuComputePassEncoderSetBindGroup(p, 0, g, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(p, x, y, z);
}

/* ---- frames ---- */
void a_frame_begin(Bt *bt, AFrames *f) {
    if (!f->n) f->start = bt_now_ms();
    if (f->n >= 2) wgpuDevicePoll(bt->device, true, &f->ring[f->n % 2]);
    f->frame_start = bt_now_ms();
}
void a_frame_end(Bt *bt, AFrames *f, WGPUCommandEncoder e) {
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
    f->ring[f->n % 2] = wgpuQueueSubmitForIndex(bt->queue, 1, &cb);
    wgpuCommandBufferRelease(cb);
    wgpuCommandEncoderRelease(e);
    double now = bt_now_ms();
    if (f->n) f->cpu += now - f->frame_start;
    else { f->first_done = now; f->cpu = 0; }
    f->n++;
}
void a_frames_done(Bt *bt, AFrames *f, double *cpu, double *wall) {
    bt_wait(bt);
    double now = bt_now_ms(), n = f->n > 1 ? f->n - 1 : 1;
    *cpu = f->n > 1 ? f->cpu / n : f->first_done - f->start;
    *wall = f->n > 1 ? (now - f->first_done) / n : now - f->start;
}

/* ---- post ---- */
#define POST_LAYERS(bt, l, vis, ...) a_layout(bt, l, A_LIST(WGPUBindGroupLayoutEntry, a_l_tex(0, vis, WGPUTextureSampleType_Float, WGPUTextureViewDimension_2D), a_l_sampler(1, vis, WGPUSamplerBindingType_Filtering), __VA_ARGS__))
void a_post_source(Bt *bt, const APost *p, WGPUTextureView hdr, WGPUBindGroup *down0, WGPUBindGroup *tone) {
    WGPUTextureView all = a_view_all(p->bloom);
    *down0 = a_group(bt, "bloom first", p->down_l, A_LIST(WGPUBindGroupEntry, a_e_view(0, hdr), a_e_sampler(1, p->linear), a_e_view(2, p->mip[0]), a_e_buf(3, p->params, 256, 16)));
    *tone = a_group(bt, "tone map", p->tone_l, A_LIST(WGPUBindGroupEntry, a_e_view(0, hdr), a_e_sampler(1, p->linear), a_e_buf(3, p->params, 0, 16), a_e_view(4, all)));
    wgpuTextureViewRelease(all);
}
APost a_post_create(Bt *bt, WGPUTextureView hdr, uint32_t w, uint32_t h, WGPUTextureFormat out, float exposure, float strength) {
    APost p = {.w = w / 2, .h = h / 2};
    const WGPUTextureFormat F = WGPUTextureFormat_RGBA16Float;
    p.module = a_shader(bt, "post", A_LIST(const char *, "a_post.wgsl"));
    for (p.mips = 1; p.mips < 7 && (p.w >> p.mips) > 4 && (p.h >> p.mips) > 4;) p.mips++;
    p.bloom = bt_texture(bt, "bloom", p.w, p.h, 1, p.mips, 1, F, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_StorageBinding | WGPUTextureUsage_TextureBinding);
    p.linear = a_sampler(bt, WGPUFilterMode_Linear, WGPUAddressMode_ClampToEdge, WGPUCompareFunction_Undefined, 1);
    float block[3][64] = {{exposure, strength / (float)p.mips}, {1}, {0}};       /* tone map, first downsample, others */
    p.params = bt_buffer(bt, "post params", sizeof block, WGPUBufferUsage_Uniform, block);
    p.down_l = POST_LAYERS(bt, "bloom down", WGPUShaderStage_Compute, a_l_store(2, F, WGPUTextureViewDimension_2D), a_l_uniform(3, WGPUShaderStage_Compute, false, 16));
    p.up_l = POST_LAYERS(bt, "bloom up", WGPUShaderStage_Fragment);
    p.tone_l = POST_LAYERS(bt, "tone map", WGPUShaderStage_Fragment, a_l_uniform(3, WGPUShaderStage_Fragment, false, 16), a_l_tex(4, WGPUShaderStage_Fragment, WGPUTextureSampleType_Float, WGPUTextureViewDimension_2D));
    WGPUPipelineLayout dl = a_pipeline_layout(bt, 1, &p.down_l), ul = a_pipeline_layout(bt, 1, &p.up_l), tl = a_pipeline_layout(bt, 1, &p.tone_l);
    p.down = bt_compute(bt, "bloom down", p.module, "bloom_down", dl);
    WGPUBlendComponent one = {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_One};
    WGPUBlendState add = {one, one};
    p.up = a_pipeline(bt, &(APipe){.label = "bloom up", .module = p.module, .vs = "full_vs", .fs = "bloom_up", .layout = ul, .ntargets = 1,
        .targets = &(WGPUColorTargetState){.format = F, .blend = &add, .writeMask = WGPUColorWriteMask_All}});
    p.tone = a_pipeline(bt, &(APipe){.label = "tone map", .module = p.module, .vs = "full_vs", .fs = "tone_map", .layout = tl, .ntargets = 1,
        .targets = &(WGPUColorTargetState){.format = out, .writeMask = WGPUColorWriteMask_All}});
    for (uint32_t i = 0; i < p.mips; i++) p.mip[i] = a_view(p.bloom, F, WGPUTextureViewDimension_2D, i, 1, 0, 1);
    for (uint32_t i = 1; i < p.mips; i++) {
        p.down_g[i] = a_group(bt, "bloom down", p.down_l, A_LIST(WGPUBindGroupEntry, a_e_view(0, p.mip[i - 1]), a_e_sampler(1, p.linear), a_e_view(2, p.mip[i]), a_e_buf(3, p.params, 512, 16)));
        p.up_g[i] = a_group(bt, "bloom up", p.up_l, A_LIST(WGPUBindGroupEntry, a_e_view(0, p.mip[i]), a_e_sampler(1, p.linear)));
    }
    a_post_source(bt, &p, hdr, &p.down_g[0], &p.tone_g);
    wgpuPipelineLayoutRelease(dl); wgpuPipelineLayoutRelease(ul); wgpuPipelineLayoutRelease(tl);
    return p;
}
void a_post_run(WGPUCommandEncoder e, const APost *p, WGPUBindGroup down0, WGPUBindGroup tone, WGPUTextureView out) {
    WGPUComputePassEncoder c = a_compute_pass(e, "bloom down");
    for (uint32_t i = 0; i < p->mips; i++) a_dispatch(c, p->down, i ? p->down_g[i] : down0, ((p->w >> i) + 7) / 8, ((p->h >> i) + 7) / 8, 1);
    a_compute_end(c);
    for (uint32_t i = p->mips - 1; i > 0; i--) {
        WGPURenderPassColorAttachment ca = a_color(p->mip[i - 1], NULL, WGPULoadOp_Load, WGPUStoreOp_Store, 0, 0, 0, 0);
        WGPURenderPassEncoder r = a_pass(e, "bloom up", 1, &ca, NULL);
        wgpuRenderPassEncoderSetPipeline(r, p->up);
        wgpuRenderPassEncoderSetBindGroup(r, 0, p->up_g[i], 0, NULL);
        wgpuRenderPassEncoderDraw(r, 3, 1, 0, 0);
        a_pass_end(r);
    }
    WGPURenderPassColorAttachment ca = a_color(out, NULL, WGPULoadOp_Clear, WGPUStoreOp_Store, 0, 0, 0, 1);
    WGPURenderPassEncoder r = a_pass(e, "tone map", 1, &ca, NULL);
    wgpuRenderPassEncoderSetPipeline(r, p->tone);
    wgpuRenderPassEncoderSetBindGroup(r, 0, tone, 0, NULL);
    wgpuRenderPassEncoderDraw(r, 3, 1, 0, 0);
    a_pass_end(r);
}
void a_make_mips(Bt *bt, WGPUTexture t, WGPUTextureFormat f, uint32_t layers, uint32_t mips) {
    WGPUShaderModule m = a_shader(bt, "mips", A_LIST(const char *, "a_post.wgsl"));
    WGPUSampler s = a_sampler(bt, WGPUFilterMode_Linear, WGPUAddressMode_ClampToEdge, WGPUCompareFunction_Undefined, 1);
    /* automatic layout on purpose: many engines blit this way */
    WGPURenderPipeline p = a_pipeline(bt, &(APipe){.label = "mip blit", .module = m, .vs = "full_vs", .fs = "blit", .ntargets = 1,
        .targets = &(WGPUColorTargetState){.format = f, .writeMask = WGPUColorWriteMask_All}});
    WGPUBindGroupLayout l = wgpuRenderPipelineGetBindGroupLayout(p, 0);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt->device, NULL);
    for (uint32_t layer = 0; layer < layers; layer++) for (uint32_t i = 1; i < mips; i++) {
        WGPUTextureView src = a_view(t, f, WGPUTextureViewDimension_2D, i - 1, 1, layer, 1), dst = a_view(t, f, WGPUTextureViewDimension_2D, i, 1, layer, 1);
        WGPUBindGroup g = a_group(bt, "mip blit", l, A_LIST(WGPUBindGroupEntry, a_e_view(0, src), a_e_sampler(1, s)));
        WGPURenderPassColorAttachment ca = a_color(dst, NULL, WGPULoadOp_Clear, WGPUStoreOp_Store, 0, 0, 0, 0);
        WGPURenderPassEncoder r = a_pass(e, "mip blit", 1, &ca, NULL);
        wgpuRenderPassEncoderSetPipeline(r, p);
        wgpuRenderPassEncoderSetBindGroup(r, 0, g, 0, NULL);
        wgpuRenderPassEncoderDraw(r, 3, 1, 0, 0);
        a_pass_end(r);
        wgpuBindGroupRelease(g); wgpuTextureViewRelease(src); wgpuTextureViewRelease(dst);
    }
    bt_submit(bt, e);
    wgpuBindGroupLayoutRelease(l); wgpuRenderPipelineRelease(p); wgpuSamplerRelease(s); wgpuShaderModuleRelease(m);
}
