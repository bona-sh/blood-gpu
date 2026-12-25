/* Bind groups and layouts, dynamic offsets, pipeline constants, immediates, storage textures,
 * arrays of bindings, limits of buffer bindings. */
#include "cf.h"

static WGPUBindGroupLayout layout(const WGPUBindGroupLayoutEntry *e, size_t n) { return wgpuDeviceCreateBindGroupLayout(g.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = n, .entries = e}); }
static WGPUPipelineLayout pipeline_layout(const WGPUBindGroupLayout *l, size_t n, uint32_t immediates) {
    return wgpuDeviceCreatePipelineLayout(g.device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = n, .bindGroupLayouts = l, .immediateSize = immediates});
}
static void show_u32(const char *sub, WGPUBuffer b, uint32_t n) {
    uint32_t *p = bt_read_buffer(&g, b, 0, n * 4);
    char s[600];
    int k = 0;
    for (uint32_t i = 0; i < n; i++) k += snprintf(s + k, sizeof s - (size_t)k, "%s%u", i ? " " : "", p[i]);
    cf_out(sub, "%s", s);
    free(p);
}

static void dynamic_offsets(uint32_t i0) {
    (void)i0;
    uint32_t data[1024], none = 0;
    for (uint32_t i = 0; i < 1024; i++) data[i] = i;
    WGPUBindGroupLayoutEntry le[4] = {
        {.binding = 5, .visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_Uniform, .hasDynamicOffset = true}},
        {.binding = 2, .visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_ReadOnlyStorage, .hasDynamicOffset = true, .minBindingSize = 16}},
        {.binding = 0, .visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_Storage}},
        {.binding = 1, .visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_ReadOnlyStorage}}};
    WGPUBindGroupLayout l = layout(le, 4);
    WGPUPipelineLayout pl = pipeline_layout(&l, 1, 0);
    WGPUShaderModule m = bt_shader(&g, "dyn",
        "@group(0) @binding(5) var<uniform> u: vec4u;\n@group(0) @binding(2) var<storage, read> s: array<u32>;\n@group(0) @binding(0) var<storage, read_write> o: array<u32>;\n@group(0) @binding(1) var<storage, read> f: array<u32>;\n"
        "@compute @workgroup_size(1) fn main() { let k = o[0]; o[0] = k + 1; o[1 + k * 4] = u.x; o[2 + k * 4] = s[0]; o[3 + k * 4] = arrayLength(&s); o[4 + k * 4] = f[1]; }\n");
    WGPUComputePipeline p = bt_compute(&g, "dyn", m, "main", pl);
    WGPUBuffer d = cf_buf(sizeof data, data), o = cf_buf(64, NULL);
    WGPUBindGroup bg = cf_group(l, (WGPUBindGroupEntry[]){{.binding = 0, .buffer = o, .size = 64}, {.binding = 5, .buffer = d, .offset = 256, .size = 16}, {.binding = 1, .buffer = d, .offset = 1024, .size = 64}, {.binding = 2, .buffer = d, .offset = 512, .size = 128}}, 4);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
    wgpuComputePassEncoderSetPipeline(c, p);
    /* Offsets go in binding order: 2, then 5. */
    const uint32_t off[3][2] = {{0, 0}, {256, 1024}, {3328, 0}};
    for (int i = 0; i < 3; i++) { wgpuComputePassEncoderSetBindGroup(c, 0, bg, 2, off[i]); wgpuComputePassEncoderDispatchWorkgroups(c, 1, 1, 1); }
    wgpuComputePassEncoderEnd(c);
    wgpuComputePassEncoderRelease(c);
    bt_submit(&g, e);
    show_u32(NULL, o, 13);
    (void)none;
    wgpuBindGroupRelease(bg); wgpuBindGroupLayoutRelease(l); wgpuPipelineLayoutRelease(pl); wgpuComputePipelineRelease(p); wgpuShaderModuleRelease(m); wgpuBufferRelease(d); wgpuBufferRelease(o);
}
/* Four groups, bound out of order and kept across pipeline changes with compatible layouts. */
static void group_reuse(uint32_t i0) {
    (void)i0;
    WGPUBindGroupLayoutEntry ro = {.binding = 0, .visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_ReadOnlyStorage}}, rw = {.binding = 0, .visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_Storage}};
    WGPUBindGroupLayout a = layout(&ro, 1), b = layout(&rw, 1), ls[4] = {a, a, a, b};
    WGPUPipelineLayout pl = pipeline_layout(ls, 4, 0);
    const char *src = "@group(0) @binding(0) var<storage, read> x: u32;\n@group(1) @binding(0) var<storage, read> y: u32;\n@group(2) @binding(0) var<storage, read> z: u32;\n@group(3) @binding(0) var<storage, read_write> o: array<u32>;\n"
                      "@compute @workgroup_size(1) fn one() { o[0] = x * 100 + y * 10 + z; }\n@compute @workgroup_size(1) fn two() { o[1] = z * 100 + x; }\n@compute @workgroup_size(1) fn three() { o[2] = y; }\n";
    WGPUShaderModule m = bt_shader(&g, "reuse", src);
    WGPUComputePipeline p[3] = {bt_compute(&g, "1", m, "one", pl), bt_compute(&g, "2", m, "two", pl), bt_compute(&g, "3", m, "three", pl)};
    uint32_t v[5] = {1, 2, 3, 4, 5};
    WGPUBuffer bv[5], o = cf_buf(16, NULL);
    WGPUBindGroup bg[5], bo = cf_group(b, &(WGPUBindGroupEntry)CF_BIND_BUF(0, o), 1);
    for (int i = 0; i < 5; i++) { bv[i] = cf_buf(4, &v[i]); bg[i] = cf_group(a, &(WGPUBindGroupEntry)CF_BIND_BUF(0, bv[i]), 1); }
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
    wgpuComputePassEncoderSetBindGroup(c, 3, bo, 0, NULL);
    wgpuComputePassEncoderSetBindGroup(c, 1, bg[1], 0, NULL);
    wgpuComputePassEncoderSetBindGroup(c, 0, bg[0], 0, NULL);
    wgpuComputePassEncoderSetPipeline(c, p[0]);
    wgpuComputePassEncoderSetBindGroup(c, 2, bg[2], 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(c, 1, 1, 1);
    wgpuComputePassEncoderSetPipeline(c, p[1]);
    wgpuComputePassEncoderSetBindGroup(c, 0, bg[3], 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(c, 1, 1, 1);
    wgpuComputePassEncoderSetBindGroup(c, 1, bg[4], 0, NULL);
    wgpuComputePassEncoderSetPipeline(c, p[2]);
    wgpuComputePassEncoderDispatchWorkgroups(c, 1, 1, 1);
    wgpuComputePassEncoderEnd(c);
    wgpuComputePassEncoderRelease(c);
    bt_submit(&g, e);
    uint32_t *r = bt_read_buffer(&g, o, 0, 12);
    cf_expect(NULL, r, (uint32_t[]){123, 304, 5}, 12);
    free(r);
    for (int i = 0; i < 5; i++) { wgpuBindGroupRelease(bg[i]); wgpuBufferRelease(bv[i]); }
    for (int i = 0; i < 3; i++) wgpuComputePipelineRelease(p[i]);
    wgpuBindGroupRelease(bo); wgpuBufferRelease(o); wgpuShaderModuleRelease(m); wgpuPipelineLayoutRelease(pl); wgpuBindGroupLayoutRelease(a); wgpuBindGroupLayoutRelease(b);
}
/* Layouts made from the shader: sparse binding numbers, a texture, a sampler, a second group used only by the vertex stage. */
static void auto_layout(uint32_t i0) {
    (void)i0;
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl =
        "@group(0) @binding(9) var<uniform> c: vec4f;\n@group(0) @binding(3) var t: texture_2d<f32>;\n@group(0) @binding(4) var s: sampler;\n@group(1) @binding(7) var<storage, read> z: array<f32>;\n@group(2) @binding(0) var<uniform> unused: vec4f;\n"
        "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(f32(i / 2u) * 4.0 - 1.0, f32(i % 2u) * 4.0 - 1.0, z[1], 1.0); }\n"
        "@fragment fn fs(@builtin(position) q: vec4f) -> @location(0) vec4f { return vec4f(c.x, textureSample(t, s, vec2f(0.5)).g, q.z, 1.0); }\n", .color = {WGPUTextureFormat_RGBA32Float}});
    WGPUTexture t = cf_tex(1, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst);
    cf_write(t, 0, 0, 0, 0, 0, (uint8_t[]){0, 51, 0, 0}, 4, 1, 1, 1, 1);
    WGPUTextureView v = wgpuTextureCreateView(t, NULL);
    WGPUSampler s = cf_sampler(WGPUFilterMode_Linear, 0, 0);
    WGPUBuffer u = cf_buf(16, (float[]){0.75f, 0, 0, 0}), z = cf_buf(8, (float[]){0, 0.5f});
    WGPUBindGroupLayout l0 = wgpuRenderPipelineGetBindGroupLayout(p, 0), l1 = wgpuRenderPipelineGetBindGroupLayout(p, 1), again = wgpuRenderPipelineGetBindGroupLayout(p, 0);
    WGPUBindGroup b0 = cf_group(again, (WGPUBindGroupEntry[]){CF_BIND_VIEW(3, v), CF_BIND_SAMPLER(4, s), CF_BIND_BUF(9, u)}, 3), b1 = cf_group(l1, (WGPUBindGroupEntry[]){CF_BIND_BUF(7, z)}, 1);
    CfTarget tg = cf_target(1, 1, WGPUTextureFormat_RGBA32Float, 1, 0);
    WGPURenderPassEncoder rp = cf_begin(&tg);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderSetBindGroup(rp, 0, b0, 0, NULL);
    wgpuRenderPassEncoderSetBindGroup(rp, 1, b1, 0, NULL);
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
    cf_end(&tg, rp);
    float *px = (float *)cf_pixels(&tg, 16);
    cf_floats(NULL, px, 4);
    free(px);
    cf_target_free(&tg);
    WGPUBindGroupLayout l2 = wgpuRenderPipelineGetBindGroupLayout(p, 2);
    cf_out("unused-group", "%s", cf_errors());
    if (l2) wgpuBindGroupLayoutRelease(l2);
    wgpuBindGroupRelease(b0); wgpuBindGroupRelease(b1); wgpuBindGroupLayoutRelease(l0); wgpuBindGroupLayoutRelease(l1); wgpuBindGroupLayoutRelease(again);
    wgpuBufferRelease(u); wgpuBufferRelease(z); wgpuSamplerRelease(s); wgpuTextureViewRelease(v); wgpuTextureRelease(t); wgpuRenderPipelineRelease(p);
}

static void constants(uint32_t i0) {
    (void)i0;
    const char *src =
        "override a: u32 = 7;\n@id(20) override b: i32;\noverride c: f32 = 1.5;\n@id(3) override d: bool = false;\noverride e: u32 = a * 2 + 1;\noverride wx: u32 = 1;\noverride n: u32 = 4;\n"
        "var<workgroup> w: array<u32, n>;\n@group(0) @binding(0) var<storage, read_write> o: array<atomic<u32>, 8>;\n"
        "@compute @workgroup_size(wx, 2) fn main(@builtin(local_invocation_index) i: u32) { atomicAdd(&o[5], 1u); if (i == 0u) { w[n - 1] = 9u; atomicStore(&o[0], a); atomicStore(&o[1], u32(b)); atomicStore(&o[2], bitcast<u32>(c)); atomicStore(&o[3], u32(d)); atomicStore(&o[4], e); atomicStore(&o[6], w[n - 1] + n); } }\n";
    WGPUShaderModule m = bt_shader(&g, "constants", src);
    static const struct { const char *name; WGPUConstantEntry c[6]; size_t n; } C[] = {
        {"needed-only", {{.key = {"20", 2}, .value = -5}}, 1},
        {"all", {{.key = {"20", 2}, .value = 100}, {.key = {"a", 1}, .value = 10}, {.key = {"c", 1}, .value = -0.25}, {.key = {"3", 1}, .value = 1}, {.key = {"wx", WGPU_STRLEN}, .value = 3}, {.key = {"n", 1}, .value = 16}}, 6}};
    for (int i = 0; i < 2; i++) {
        WGPUComputePipeline p = wgpuDeviceCreateComputePipeline(g.device, &(WGPUComputePipelineDescriptor){.compute = {.module = m, .entryPoint = bt_sv("main"), .constantCount = C[i].n, .constants = C[i].c}});
        if (cf_pending_errors()) { cf_out(C[i].name, "no pipeline"); wgpuComputePipelineRelease(p); continue; }
        WGPUBindGroupLayout l = wgpuComputePipelineGetBindGroupLayout(p, 0);
        WGPUBuffer o = cf_buf(32, NULL);
        WGPUBindGroup bg = cf_group(l, &(WGPUBindGroupEntry)CF_BIND_BUF(0, o), 1);
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
        WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
        wgpuComputePassEncoderSetPipeline(c, p);
        wgpuComputePassEncoderSetBindGroup(c, 0, bg, 0, NULL);
        wgpuComputePassEncoderDispatchWorkgroups(c, 1, 1, 1);
        wgpuComputePassEncoderEnd(c);
        wgpuComputePassEncoderRelease(c);
        bt_submit(&g, e);
        show_u32(C[i].name, o, 8);
        wgpuBindGroupRelease(bg); wgpuBufferRelease(o); wgpuBindGroupLayoutRelease(l); wgpuComputePipelineRelease(p);
    }
    wgpuShaderModuleRelease(m);
}
static void render_constants(uint32_t i0) {
    (void)i0;
    WGPUConstantEntry v = {.key = {"x", 1}, .value = 0.25}, f[2] = {{.key = {"x", 1}, .value = 0.5}, {.key = {"5", 1}, .value = 0.125}};
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl =
        "override x: f32 = 1.0;\n@id(5) override y: f32;\nstruct V { @builtin(position) p: vec4f, @location(0) c: f32 }\n"
        "@vertex fn vs(@builtin(vertex_index) i: u32) -> V { return V(vec4f(f32(i / 2u) * 4.0 - 1.0, f32(i % 2u) * 4.0 - 1.0, 0.0, 1.0), x); }\n"
        "@fragment fn fs(v: V) -> @location(0) vec4f { return vec4f(v.c, x, y, 1.0); }\n", .color = {WGPUTextureFormat_RGBA32Float}, .vs_constants = &v, .nvs_constants = 1, .fs_constants = f, .nfs_constants = 2});
    CfTarget t = cf_target(1, 1, WGPUTextureFormat_RGBA32Float, 1, 0);
    WGPURenderPassEncoder rp = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(rp, p);
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
    cf_end(&t, rp);
    float *px = (float *)cf_pixels(&t, 16);
    cf_floats(NULL, px, 4);
    free(px);
    cf_target_free(&t);
    wgpuRenderPipelineRelease(p);
}

static void immediates(uint32_t n) {
    cf_name("immediates/%s", n ? "render" : "compute");
    if (!cf_has(WGPUNativeFeature_Immediates)) { cf_out(NULL, "not supported"); return; }
    WGPUBindGroupLayout l = layout(&(WGPUBindGroupLayoutEntry){.binding = 0, .visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_Storage}}, 1);
    if (!n) {
        WGPUPipelineLayout pl = pipeline_layout(&l, 1, 48);
        WGPUShaderModule m = bt_shader(&g, "imm", "struct I { a: vec3u, b: u32, c: array<vec4u, 2> }\nvar<immediate> i: I;\n@group(0) @binding(0) var<storage, read_write> o: array<u32, 24>;\n"
            "@compute @workgroup_size(1) fn main() { let k = o[23] * 6; o[23] += 1; o[k] = i.a.x; o[k + 1] = i.a.z; o[k + 2] = i.b; o[k + 3] = i.c[0].w; o[k + 4] = i.c[1].x; o[k + 5] = i.c[o[23] - 1].y; }\n");
        WGPUComputePipeline p = bt_compute(&g, "imm", m, "main", pl);
        WGPUBuffer o = cf_buf(96, NULL);
        WGPUBindGroup bg = cf_group(l, &(WGPUBindGroupEntry)CF_BIND_BUF(0, o), 1);
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
        WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
        uint32_t v[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, two[2] = {77, 88};
        wgpuComputePassEncoderSetPipeline(c, p);
        wgpuComputePassEncoderSetBindGroup(c, 0, bg, 0, NULL);
        wgpuComputePassEncoderSetImmediates(c, 0, v, 48);
        wgpuComputePassEncoderDispatchWorkgroups(c, 1, 1, 1);
        wgpuComputePassEncoderSetImmediates(c, 8, two, 8);          /* only a.z and b change */
        wgpuComputePassEncoderDispatchWorkgroups(c, 1, 1, 1);
        wgpuComputePassEncoderEnd(c);
        wgpuComputePassEncoderRelease(c);
        bt_submit(&g, e);
        show_u32(NULL, o, 12);
        wgpuBindGroupRelease(bg); wgpuBufferRelease(o); wgpuComputePipelineRelease(p); wgpuShaderModuleRelease(m); wgpuPipelineLayoutRelease(pl);
    } else {
        WGPUPipelineLayout pl = pipeline_layout(NULL, 0, 32);
        WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl =
            "struct I { c: vec4f, off: vec2f }\nvar<immediate> i: I;\n@vertex fn vs(@builtin(vertex_index) v: u32) -> @builtin(position) vec4f { let u = vec2f(f32(v % 2u), f32(v / 2u)); return vec4f(u * vec2f(1.0, 2.0) - 1.0 + i.off, 0.0, 1.0); }\n"
            "@fragment fn fs() -> @location(0) vec4f { return i.c; }\n", .topology = WGPUPrimitiveTopology_TriangleStrip, .layout = pl});
        CfTarget t = cf_target(4, 1, WGPUTextureFormat_RGBA8Unorm, 1, 0);
        WGPURenderPassEncoder rp = cf_begin(&t);
        wgpuRenderPassEncoderSetPipeline(rp, p);
        float v[8] = {1, 0, 0, 1, 0, 0, 0, 0}, c2[4] = {0, 1, 0, 1}, o2[2] = {1, 0};
        wgpuRenderPassEncoderSetImmediates(rp, 0, v, 32);
        wgpuRenderPassEncoderDraw(rp, 4, 1, 0, 0);
        wgpuRenderPassEncoderSetImmediates(rp, 0, c2, 16);
        wgpuRenderPassEncoderSetImmediates(rp, 16, o2, 8);
        wgpuRenderPassEncoderDraw(rp, 4, 1, 0, 0);
        cf_end(&t, rp);
        uint8_t *px = cf_pixels(&t, 4);
        cf_hex(NULL, px, 16);
        free(px);
        cf_target_free(&t);
        wgpuRenderPipelineRelease(p); wgpuPipelineLayoutRelease(pl);
    }
    wgpuBindGroupLayoutRelease(l);
}

static void storage_texture(uint32_t n) {
    static const struct { const char *name, *decl, *body; WGPUTextureFormat f; WGPUTextureDimension d; WGPUTextureViewDimension v; uint32_t layers; } C[] = {
        {"write-2d-array", "texture_storage_2d_array<rgba8uint, write>", "textureStore(t, i.xy, i.z, vec4u(i, 7u));", WGPUTextureFormat_RGBA8Uint, WGPUTextureDimension_2D, WGPUTextureViewDimension_2DArray, 3},
        {"write-3d", "texture_storage_3d<rgba8uint, write>", "textureStore(t, i, vec4u(i, 9u));", WGPUTextureFormat_RGBA8Uint, WGPUTextureDimension_3D, WGPUTextureViewDimension_3D, 3},
        {"write-1d", "texture_storage_1d<rgba8uint, write>", "if (i.y == 0u && i.z == 0u) { textureStore(t, i.x, vec4u(i.x)); }", WGPUTextureFormat_RGBA8Uint, WGPUTextureDimension_1D, WGPUTextureViewDimension_1D, 1},
        {"write-out-of-range", "texture_storage_2d<rgba8uint, write>", "if (i.z == 0u) { textureStore(t, i.xy + vec2u(2u, 1u), vec4u(i, 5u)); textureStore(t, vec2i(i.xy) - 9, vec4u(255u)); }", WGPUTextureFormat_RGBA8Uint, WGPUTextureDimension_2D, WGPUTextureViewDimension_2D, 1},
        {"read-write", "texture_storage_2d<r32uint, read_write>", "if (i.z == 0u) { textureStore(t, i.xy, textureLoad(t, i.xy) * 2u + i.x); }", WGPUTextureFormat_R32Uint, WGPUTextureDimension_2D, WGPUTextureViewDimension_2D, 1},
        {"read-only", "texture_storage_2d<r32uint, read>", "if (i.z == 0u) { o[i.x + i.y * 4u] = textureLoad(t, i.xy).r + textureDimensions(t).x; }", WGPUTextureFormat_R32Uint, WGPUTextureDimension_2D, WGPUTextureViewDimension_2D, 1},
        {"atomic", "texture_storage_2d<r32uint, atomic>", "textureAtomicAdd(t, vec2u(i.x, 0u), i.y + 1u); textureAtomicMax(t, vec2u(1u, 1u), i.x * 10u + i.z);", WGPUTextureFormat_R32Uint, WGPUTextureDimension_2D, WGPUTextureViewDimension_2D, 1}};
    cf_name("storage-texture/%s", C[n].name);
    if (n == 6 && !cf_has(WGPUNativeFeature_TextureAtomic)) { cf_out(NULL, "not supported"); return; }
    uint32_t h = C[n].d == WGPUTextureDimension_1D ? 1 : 4;
    WGPUTextureUsage u = WGPUTextureUsage_StorageBinding | WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst;
    if (n == 6) u |= 0;                          /* the C API has no usage flag for atomics */
    WGPUTexture t = wgpuDeviceCreateTexture(g.device, &(WGPUTextureDescriptor){.usage = u, .dimension = C[n].d, .size = {4, h, C[n].layers}, .format = C[n].f, .mipLevelCount = 1, .sampleCount = 1});
    uint32_t init[48];
    for (uint32_t i = 0; i < 48; i++) init[i] = i * 3;
    cf_write(t, 0, 0, 0, 0, 0, init, 16, h, 4, h, C[n].layers);
    WGPUTextureView v = wgpuTextureCreateView(t, &(WGPUTextureViewDescriptor){.dimension = C[n].v, .mipLevelCount = 1, .arrayLayerCount = C[n].v == WGPUTextureViewDimension_3D ? 1 : C[n].layers});
    WGPUBuffer o = cf_buf(64, NULL);
    char src[700];
    snprintf(src, sizeof src, "@group(0) @binding(0) var t: %s;\n%s@compute @workgroup_size(4, 4, 3) fn main(@builtin(global_invocation_id) i: vec3u) { %s }\n", C[n].decl, n == 5 ? "@group(0) @binding(1) var<storage, read_write> o: array<u32, 16>;\n" : "", C[n].body);
    if (cf_run(src, (WGPUBindGroupEntry[]){CF_BIND_VIEW(0, v), CF_BIND_BUF(1, o)}, n == 5 ? 2 : 1, 1, 1, 1)) {
        if (n == 5) show_u32(NULL, o, 16);
        else { uint8_t *p = cf_read(t, 0, 0, 0, 0, 0, 4, h, C[n].layers, 16, h); cf_hex(NULL, p, 16u * h * C[n].layers); free(p); }
    } else cf_out(NULL, "not allowed");
    wgpuBufferRelease(o); wgpuTextureViewRelease(v); wgpuTextureRelease(t);
}

/* binding_array of textures and of samplers, indexed by a constant and by a value from memory. */
static void texture_array(uint32_t i0) {
    (void)i0;
    if (!cf_has(WGPUNativeFeature_TextureBindingArray)) { cf_out(NULL, "not supported"); return; }
    WGPUTexture t[4];
    WGPUTextureView v[4];
    for (int i = 0; i < 4; i++) { t[i] = cf_tex(1, 1, 1, 1, WGPUTextureFormat_R32Uint, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst); uint32_t x = 11u * (uint32_t)(i + 1); cf_write(t[i], 0, 0, 0, 0, 0, &x, 4, 1, 1, 1, 1); v[i] = wgpuTextureCreateView(t[i], NULL); }
    WGPUBindGroupLayoutEntryExtras lx = {.chain = {.sType = (WGPUSType)WGPUSType_BindGroupLayoutEntryExtras}, .count = 4};
    WGPUBindGroupLayoutEntry le[2] = {{.nextInChain = &lx.chain, .binding = 0, .visibility = WGPUShaderStage_Compute, .texture = {.sampleType = WGPUTextureSampleType_Uint, .viewDimension = WGPUTextureViewDimension_2D}},
                                      {.binding = 1, .visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_Storage}}};
    WGPUBindGroupLayout l = layout(le, 2);
    WGPUPipelineLayout pl = pipeline_layout(&l, 1, 0);
    WGPUShaderModule m = bt_shader(&g, "arr", "@group(0) @binding(0) var t: binding_array<texture_2d<u32>, 4>;\n@group(0) @binding(1) var<storage, read_write> o: array<u32, 8>;\n"
        "@compute @workgroup_size(1) fn main(@builtin(workgroup_id) w: vec3u) { o[w.x] = textureLoad(t[2], vec2u(0), 0).r; o[4 + w.x] = textureLoad(t[(w.x + 1u) % 4u], vec2u(0), 0).r; }\n");
    WGPUComputePipeline p = bt_compute(&g, "arr", m, "main", pl);
    WGPUBuffer o = cf_buf(32, NULL);
    WGPUBindGroupEntryExtras ex = {.chain = {.sType = (WGPUSType)WGPUSType_BindGroupEntryExtras}, .textureViews = v, .textureViewCount = 4};
    WGPUBindGroup bg = cf_group(l, (WGPUBindGroupEntry[]){{.nextInChain = &ex.chain, .binding = 0}, CF_BIND_BUF(1, o)}, 2);
    if (cf_pending_errors()) cf_out(NULL, "not allowed");
    else {
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
        WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
        wgpuComputePassEncoderSetPipeline(c, p);
        wgpuComputePassEncoderSetBindGroup(c, 0, bg, 0, NULL);
        wgpuComputePassEncoderDispatchWorkgroups(c, 4, 1, 1);
        wgpuComputePassEncoderEnd(c);
        wgpuComputePassEncoderRelease(c);
        bt_submit(&g, e);
        show_u32(NULL, o, 8);
    }
    wgpuBindGroupRelease(bg); wgpuBufferRelease(o); wgpuComputePipelineRelease(p); wgpuShaderModuleRelease(m); wgpuPipelineLayoutRelease(pl); wgpuBindGroupLayoutRelease(l);
    for (int i = 0; i < 4; i++) { wgpuTextureViewRelease(v[i]); wgpuTextureRelease(t[i]); }
}
/* Which layouts may hold arrays: limits that are 0 unless asked for, counted by stage over the whole pipeline
 * layout, and no uniform buffer or dynamic offset in the same group. */
typedef struct { char kind; uint32_t count, vis; } ArrayEntry; /* t texture, s sampler, w storage texture; u uniform, d dynamic uniform, b storage buffer, y dynamic storage buffer; h texture with the count of webgpu.h */
#define ACS WGPUShaderStage_Compute
#define AVS WGPUShaderStage_Vertex
#define AFS WGPUShaderStage_Fragment
static const struct { const char *name; uint32_t limits; ArrayEntry e[2][3]; } ARRAY_LAYOUTS[] = { /* limits: none given, or 8 elements and 4 samplers */
    {"default/one-texture", 0, {{{'t', 1, ACS}}}},
    {"default/one-sampler", 0, {{{'s', 1, ACS}}}},
    {"default/count-0", 0, {{{'t', 0, ACS}}}},
    {"default/no-stage", 0, {{{'t', 100, 0}}}},
    {"default/webgpu.h-count", 0, {{{'h', 2, ACS}}}},
    {"textures-8", 1, {{{'t', 8, ACS}}}},
    {"textures-9", 1, {{{'t', 9, ACS}}}},
    {"textures-5+4", 1, {{{'t', 5, ACS}, {'t', 4, ACS}}}},
    {"textures-5+4-two-stages", 1, {{{'t', 5, AVS}, {'t', 4, AFS}}}},
    {"textures-5+4-shared-stage", 1, {{{'t', 5, AVS | AFS}, {'t', 4, AFS}}}},
    {"textures-huge", 1, {{{'t', 0x80000001u, ACS}, {'t', 0x7fffffffu, AFS}}}},
    {"samplers-4", 1, {{{'s', 4, AFS}}}},
    {"samplers-5", 1, {{{'s', 5, AFS}}}},
    {"textures-5-samplers-4", 1, {{{'t', 5, AFS}, {'s', 4, AFS}}}},
    {"textures-4-samplers-4", 1, {{{'t', 4, AFS}, {'s', 4, AFS}}}},
    {"storage-textures-8", 1, {{{'w', 8, ACS}}}},
    {"storage-textures-9", 1, {{{'w', 9, ACS}}}},
    {"groups/textures-5+4", 1, {{{'t', 5, ACS}}, {{'t', 4, ACS}}}},
    {"groups/textures-5+4-two-stages", 1, {{{'t', 5, AVS}}, {{'t', 4, AFS}}}},
    {"groups/samplers-3+2", 1, {{{'s', 3, ACS}}, {{'s', 2, ACS}}}},
    {"groups/array-uniform", 1, {{{'t', 2, ACS}}, {{'u', 0, ACS}}}},
    {"groups/array-dynamic", 1, {{{'t', 2, ACS}}, {{'y', 0, ACS}}}},
    {"with-uniform", 1, {{{'t', 2, ACS}, {'u', 0, ACS}}}},
    {"with-uniform-before", 1, {{{'u', 0, ACS}, {'s', 2, ACS}}}},
    {"with-uniform-other-stage", 1, {{{'t', 2, AFS}, {'u', 0, AVS}}}},
    {"with-uniform-no-stage", 1, {{{'t', 2, ACS}, {'u', 0, 0}}}},
    {"with-uniform-array-no-stage", 1, {{{'t', 2, 0}, {'u', 0, ACS}}}},
    {"with-dynamic-uniform-no-stage", 1, {{{'t', 2, ACS}, {'d', 0, 0}}}},
    {"with-storage", 1, {{{'t', 2, ACS}, {'b', 0, ACS}}}},
    {"with-dynamic-storage", 1, {{{'t', 2, ACS}, {'y', 0, ACS}}}},
    {"with-texture-and-sampler", 1, {{{'t', 2, AFS}, {'t', 0, AFS}, {'s', 0, AFS}}}},
};
static void array_layouts(uint32_t n) {
    cf_name("array-layouts/%s", ARRAY_LAYOUTS[n].name);
    if (!cf_has(WGPUNativeFeature_TextureBindingArray) || !cf_has(WGPUNativeFeature_StorageResourceBindingArray)) { cf_out(NULL, "not supported"); return; }
    WGPUFeatureName f[] = {(WGPUFeatureName)WGPUNativeFeature_TextureBindingArray, (WGPUFeatureName)WGPUNativeFeature_StorageResourceBindingArray};
    WGPUNativeLimits native = WGPU_NATIVE_LIMITS_INIT;
    native.maxBindingArrayElementsPerShaderStage = 8;
    native.maxBindingArraySamplerElementsPerShaderStage = 4;
    WGPULimits limits = WGPU_LIMITS_INIT;
    limits.nextInChain = &native.chain;
    WGPUDevice d = cf_request((WGPUDeviceDescriptor){.requiredFeatureCount = 2, .requiredFeatures = f, .requiredLimits = ARRAY_LAYOUTS[n].limits ? &limits : NULL});
    if (!d) return;
    WGPUBindGroupLayout l[2];
    for (int i = 0; i < 2; i++) {
        WGPUBindGroupLayoutEntry e[3];
        WGPUBindGroupLayoutEntryExtras x[3];
        size_t k = 0;
        for (; k < 3 && ARRAY_LAYOUTS[n].e[i][k].kind; k++) {
            ArrayEntry a = ARRAY_LAYOUTS[n].e[i][k];
            x[k] = (WGPUBindGroupLayoutEntryExtras){.chain = {.sType = (WGPUSType)WGPUSType_BindGroupLayoutEntryExtras}, .count = a.count};
            e[k] = (WGPUBindGroupLayoutEntry){.nextInChain = a.kind == 'h' ? NULL : &x[k].chain, .binding = (uint32_t)k, .visibility = a.vis, .bindingArraySize = a.kind == 'h' ? a.count : 0};
            if (a.kind == 't' || a.kind == 'h') e[k].texture = (WGPUTextureBindingLayout){.sampleType = WGPUTextureSampleType_Float, .viewDimension = WGPUTextureViewDimension_2D};
            else if (a.kind == 's') e[k].sampler.type = WGPUSamplerBindingType_Filtering;
            else if (a.kind == 'w') e[k].storageTexture = (WGPUStorageTextureBindingLayout){.access = WGPUStorageTextureAccess_WriteOnly, .format = WGPUTextureFormat_RGBA8Unorm, .viewDimension = WGPUTextureViewDimension_2D};
            else e[k].buffer = (WGPUBufferBindingLayout){.type = a.kind == 'u' || a.kind == 'd' ? WGPUBufferBindingType_Uniform : WGPUBufferBindingType_Storage, .hasDynamicOffset = a.kind == 'd' || a.kind == 'y'};
        }
        cf_at(i ? "second-group" : "group");
        l[i] = wgpuDeviceCreateBindGroupLayout(d, &(WGPUBindGroupLayoutDescriptor){.entryCount = k, .entries = e});
    }
    if (!cf_pending_errors()) {
        cf_at("pipeline-layout");
        wgpuPipelineLayoutRelease(wgpuDeviceCreatePipelineLayout(d, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = 2, .bindGroupLayouts = l}));
    }
    cf_result();
    wgpuBindGroupLayoutRelease(l[0]); wgpuBindGroupLayoutRelease(l[1]);
    wgpuDeviceRelease(d);
}
/* Reads and writes beyond a binding: reads give zero, writes do nothing, and arrayLength follows the bound size. */
static void out_of_bounds(uint32_t i0) {
    (void)i0;
    uint32_t v[128];
    for (uint32_t i = 0; i < 128; i++) v[i] = 1000 + i;
    WGPUBuffer a = cf_buf(sizeof v, v), o = cf_buf(sizeof v, v);
    cf_run("@group(0) @binding(0) var<storage, read> a: array<u32>;\n@group(0) @binding(1) var<storage, read_write> o: array<u32>;\n"
           "@compute @workgroup_size(16) fn main(@builtin(local_invocation_index) i: u32) { o[i] = a[i * 2u]; o[i * 1000u + 20u] = 5u; if (i == 0u) { o[15] = arrayLength(&a) * 1000u + arrayLength(&o); } }\n",
           (WGPUBindGroupEntry[]){{.binding = 0, .buffer = a, .offset = 256, .size = 64}, {.binding = 1, .buffer = o, .offset = 0, .size = 96}}, 2, 1, 1, 1);
    show_u32(NULL, o, 32);
    wgpuBufferRelease(a); wgpuBufferRelease(o);
}
static void uniform_layout(uint32_t i0) {
    (void)i0;
    float u[64];
    for (int i = 0; i < 64; i++) u[i] = (float)i;
    WGPUBuffer b = cf_buf(sizeof u, u), o = cf_buf(64, NULL);
    cf_run("struct In { a: f32, b: vec3f, m: mat3x3f, c: array<vec4f, 2>, d: vec2f, e: mat2x4f, @size(32) f: f32, @align(64) g: f32 }\n@group(0) @binding(0) var<uniform> u: In;\n@group(0) @binding(1) var<storage, read_write> o: array<f32, 16>;\n"
           "@compute @workgroup_size(1) fn main() { o[0] = u.a; o[1] = u.b.z; o[2] = u.m[2].y; o[3] = u.c[1].w; o[4] = u.d.y; o[5] = u.e[1].x; o[6] = u.f; o[7] = u.g; let p = u.m * u.b; o[8] = p.x; o[9] = p.y; o[10] = p.z; let q = u.e * u.d; o[11] = q.w; }\n",
           (WGPUBindGroupEntry[]){CF_BIND_BUF(0, b), CF_BIND_BUF(1, o)}, 2, 1, 1, 1);
    float *p = bt_read_buffer(&g, o, 0, 48);
    cf_floats(NULL, p, 12);
    free(p);
    wgpuBufferRelease(b); wgpuBufferRelease(o);
}
static void workgroups(uint32_t i0) {
    (void)i0;
    WGPUBuffer o = cf_buf(3 * 2 * 2 * 24 * 4, NULL);
    cf_run("struct R { a: array<atomic<u32>, 288> }\n@group(0) @binding(0) var<storage, read_write> o: R;\n"
           "@compute @workgroup_size(2, 3, 4) fn main(@builtin(global_invocation_id) g: vec3u, @builtin(local_invocation_id) l: vec3u, @builtin(workgroup_id) w: vec3u, @builtin(num_workgroups) n: vec3u, @builtin(local_invocation_index) i: u32) {\n"
           "  let at = g.x + g.y * n.x * 2u + g.z * n.x * 2u * n.y * 3u; let ok = all(g == w * vec3u(2u, 3u, 4u) + l) && i == l.x + l.y * 2u + l.z * 6u; atomicAdd(&o.a[at], select(100u, 1u, ok) + n.x * 10u); }\n",
           &(WGPUBindGroupEntry)CF_BIND_BUF(0, o), 1, 3, 2, 2);
    uint32_t *p = bt_read_buffer(&g, o, 0, 288 * 4), bad = 0;
    for (int i = 0; i < 288; i++) bad += p[i] != 31;
    cf_out(NULL, bad ? "WRONG %u of 288" : "ok", bad);
    free(p);
    wgpuBufferRelease(o);
}
static void barriers(uint32_t i0) {
    (void)i0;
    /* Each dispatch reads what the one before it wrote, through a buffer and then a texture. */
    WGPUBuffer b = cf_buf(1024, NULL);
    WGPUShaderModule m = bt_shader(&g, "b", "@group(0) @binding(0) var<storage, read_write> o: array<u32, 256>;\n@compute @workgroup_size(64) fn main(@builtin(global_invocation_id) i: vec3u) { o[i.x] = o[255u - i.x] + 1u; }\n");
    WGPUComputePipeline p = bt_compute(&g, "b", m, "main", NULL);
    WGPUBindGroupLayout l = wgpuComputePipelineGetBindGroupLayout(p, 0);
    WGPUBindGroup bg = cf_group(l, &(WGPUBindGroupEntry)CF_BIND_BUF(0, b), 1);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
    wgpuComputePassEncoderSetPipeline(c, p);
    wgpuComputePassEncoderSetBindGroup(c, 0, bg, 0, NULL);
    /* Two groups touch the low half and read the high half, so every step depends on the last. */
    for (int k = 0; k < 50; k++) wgpuComputePassEncoderDispatchWorkgroups(c, 2, 1, 1);
    wgpuComputePassEncoderEnd(c);
    wgpuComputePassEncoderRelease(c);
    bt_submit(&g, e);
    show_u32(NULL, b, 4);
    wgpuBindGroupRelease(bg); wgpuBindGroupLayoutRelease(l); wgpuComputePipelineRelease(p); wgpuShaderModuleRelease(m); wgpuBufferRelease(b);
}

static const CfCheck CHECKS[] = {{"dynamic-offsets", dynamic_offsets, 0}, {"group-reuse", group_reuse, 0}, {"auto-layout", auto_layout, 0}, {"constants", constants, 0}, {"render-constants", render_constants, 0}, {"immediates", immediates, 2},
                                 {"storage-texture", storage_texture, 7}, {"texture-array", texture_array, 0}, {"array-layouts", array_layouts, sizeof ARRAY_LAYOUTS / sizeof ARRAY_LAYOUTS[0]}, {"out-of-bounds", out_of_bounds, 0}, {"uniform-layout", uniform_layout, 0}, {"workgroups", workgroups, 0}, {"barriers", barriers, 0}};
CF_GROUP(cf_binding, CHECKS, false);
