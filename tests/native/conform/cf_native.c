/* wgpu.h additions, other shader languages, optional shader features, and the functions
 * wgpu-native exports but doesn't implement (they abort there). */
#include "cf.h"
#include <unistd.h>

static void show_u32(const char *sub, WGPUBuffer b, uint32_t n) {
    uint32_t *p = bt_read_buffer(&g, b, 0, n * 4);
    char s[400];
    int k = 0;
    for (uint32_t i = 0; i < n; i++) k += snprintf(s + k, sizeof s - (size_t)k, "%s%u", i ? " " : "", p[i]);
    cf_out(sub, "%s", s);
    free(p);
}
/* Runs a module's entry point with one 32-byte storage buffer at group 0 binding 0. */
static void run_module(const char *sub, WGPUShaderModule m, const char *entry) {
    WGPUComputePipeline p = wgpuDeviceCreateComputePipeline(g.device, &(WGPUComputePipelineDescriptor){.compute = {.module = m, .entryPoint = {entry, WGPU_STRLEN}}});
    if (cf_pending_errors()) { cf_out(sub, "not allowed"); return; }
    WGPUBindGroupLayout l = wgpuComputePipelineGetBindGroupLayout(p, 0);
    WGPUBuffer b = cf_buf(32, NULL);
    WGPUBindGroup bg = cf_group(l, &(WGPUBindGroupEntry)CF_BIND_BUF(0, b), 1);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
    wgpuComputePassEncoderSetPipeline(c, p);
    wgpuComputePassEncoderSetBindGroup(c, 0, bg, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(c, 1, 1, 1);
    wgpuComputePassEncoderEnd(c);
    wgpuComputePassEncoderRelease(c);
    bt_submit(&g, e);
    show_u32(sub, b, 8);
    wgpuBindGroupRelease(bg); wgpuBufferRelease(b); wgpuBindGroupLayoutRelease(l); wgpuComputePipelineRelease(p);
}

#define OP(WORDS, CODE) ((WORDS) << 16 | (CODE))
/* layout(set = 0, binding = 0) buffer { uint a[]; }; void main() { a[1] = 42; } */
static const uint32_t SPIRV[] = {
    0x07230203, 0x00010300, 0, 15, 0,
    OP(2, 17), 1,  OP(3, 14), 0, 1,  OP(5, 15), 5, 1, 0x6e69616d, 0,  OP(6, 16), 1, 17, 1, 1, 1,
    OP(4, 71), 5, 6, 4,  OP(5, 72), 6, 0, 35, 0,  OP(3, 71), 6, 2,  OP(4, 71), 8, 34, 0,  OP(4, 71), 8, 33, 0,
    OP(2, 19), 2,  OP(3, 33), 3, 2,  OP(4, 21), 4, 32, 0,  OP(3, 29), 5, 4,  OP(3, 30), 6, 5,  OP(4, 32), 7, 12, 6,  OP(4, 59), 7, 8, 12,
    OP(4, 43), 4, 9, 0,  OP(4, 43), 4, 10, 1,  OP(4, 43), 4, 11, 42,  OP(4, 32), 12, 12, 4,
    OP(5, 54), 2, 1, 0, 3,  OP(2, 248), 13,  OP(6, 65), 12, 14, 8, 9, 10,  OP(3, 62), 14, 11,  OP(1, 253),  OP(1, 56)};
static void languages(uint32_t n) {
    static const char *const NAME[] = {"spirv", "spirv-function", "spirv-garbage", "glsl-compute", "glsl-defines", "glsl-broken", "glsl-render"};
    cf_name("shader-language/%s", NAME[n]);
    WGPUShaderModule m;
    if (n == 0 || n == 2) {
        uint32_t junk[8] = {0x07230203, 0x00010300, 0, 15, 0, 0xffffffff, 7, 7};
        WGPUShaderSourceSPIRV s = {.chain = {.sType = WGPUSType_ShaderSourceSPIRV}, .codeSize = n ? 8 : sizeof SPIRV / 4, .code = n ? junk : SPIRV};
        m = wgpuDeviceCreateShaderModule(g.device, &(WGPUShaderModuleDescriptor){.nextInChain = &s.chain});
    } else if (n == 1) m = wgpuDeviceCreateShaderModuleSpirV(g.device, &(WGPUShaderModuleDescriptorSpirV){.sourceSize = sizeof SPIRV / 4, .source = SPIRV});
    else {
        static const char *const SRC[] = {
            "#version 450\nlayout(local_size_x = 1) in;\nlayout(set = 0, binding = 0) buffer B { uint a[8]; };\nvoid main() { for (int i = 0; i < 8; i++) a[i] = uint(i * i); }\n",
            "#version 450\nlayout(local_size_x = 1) in;\nlayout(set = 0, binding = 0) buffer B { uint a[8]; };\n#ifdef TWICE\nconst uint k = 2u;\n#else\nconst uint k = 1u;\n#endif\nvoid main() { a[0] = k; a[1] = uint(NUMBER); }\n",
            "#version 450\nvoid main() { gibberish }\n"};
        if (n == 6) {
            WGPUShaderSourceGLSL v = {.chain = {.sType = (WGPUSType)WGPUSType_ShaderSourceGLSL}, .stage = WGPUShaderStage_Vertex, .code = bt_sv("#version 450\nvoid main() { gl_Position = vec4(float(gl_VertexIndex / 2) * 4.0 - 1.0, float(gl_VertexIndex % 2) * 4.0 - 1.0, 0.0, 1.0); }\n")},
                                 f = {.chain = {.sType = (WGPUSType)WGPUSType_ShaderSourceGLSL}, .stage = WGPUShaderStage_Fragment, .code = bt_sv("#version 450\nlayout(location = 0) out vec4 o;\nvoid main() { o = vec4(gl_FragCoord.x / 4.0, 0.5, 0.0, 1.0); }\n")};
            WGPUShaderModule vm = wgpuDeviceCreateShaderModule(g.device, &(WGPUShaderModuleDescriptor){.nextInChain = &v.chain}), fm = wgpuDeviceCreateShaderModule(g.device, &(WGPUShaderModuleDescriptor){.nextInChain = &f.chain});
            WGPURenderPipeline p = wgpuDeviceCreateRenderPipeline(g.device, &(WGPURenderPipelineDescriptor){.vertex = {.module = vm, .entryPoint = bt_sv("main")}, .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .multisample = {.count = 1, .mask = ~0u},
                .fragment = &(WGPUFragmentState){.module = fm, .entryPoint = bt_sv("main"), .targetCount = 1, .targets = &(WGPUColorTargetState){.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All}}});
            if (cf_pending_errors()) { cf_out(NULL, "not allowed"); return; }
            CfTarget t = cf_target(4, 1, WGPUTextureFormat_RGBA8Unorm, 1, 0);
            WGPURenderPassEncoder r = cf_begin(&t);
            wgpuRenderPassEncoderSetPipeline(r, p);
            wgpuRenderPassEncoderDraw(r, 3, 1, 0, 0);
            cf_end(&t, r);
            uint8_t *px = cf_pixels(&t, 4);
            cf_hex(NULL, px, 16);
            free(px);
            cf_target_free(&t);
            wgpuRenderPipelineRelease(p); wgpuShaderModuleRelease(vm); wgpuShaderModuleRelease(fm);
            return;
        }
        WGPUShaderDefine d[2] = {{bt_sv("TWICE"), bt_sv("")}, {bt_sv("NUMBER"), bt_sv("77")}};
        WGPUShaderSourceGLSL s = {.chain = {.sType = (WGPUSType)WGPUSType_ShaderSourceGLSL}, .stage = WGPUShaderStage_Compute, .code = bt_sv(SRC[n - 3]), .defineCount = n == 4 ? 2 : 0, .defines = d};
        m = wgpuDeviceCreateShaderModule(g.device, &(WGPUShaderModuleDescriptor){.nextInChain = &s.chain});
    }
    cf_out("create", "%s", cf_errors());
    if (n == 2 || n == 5) return;
    run_module(NULL, m, "main");
    wgpuShaderModuleRelease(m);
}
/* Entry point chosen by name, and left out when there is only one. */
static void entry_points(uint32_t n) {
    static const char *const NAME[] = {"named", "only-one", "ambiguous", "missing"};
    cf_name("entry-point/%s", NAME[n]);
    const char *two = "@group(0) @binding(0) var<storage, read_write> a: array<u32, 8>;\n@compute @workgroup_size(1) fn one() { a[0] = 1u; }\n@compute @workgroup_size(1) fn two() { a[0] = 2u; }\n";
    WGPUShaderModule m = bt_shader(&g, "e", n == 1 ? "@group(0) @binding(0) var<storage, read_write> a: array<u32, 8>;\n@compute @workgroup_size(1) fn single() { a[0] = 1u; }\n" : two);
    run_module(NULL, m, n == 0 ? "two" : n == 3 ? "three" : NULL);
    wgpuShaderModuleRelease(m);
}
static void trusted(uint32_t i0) {
    (void)i0;
    WGPUShaderSourceWGSL s = {.chain = {.sType = WGPUSType_ShaderSourceWGSL}, .code = bt_sv("@group(0) @binding(0) var<storage, read_write> a: array<u32, 8>;\n@compute @workgroup_size(1) fn main() { for (var i = 0u; i < 8u; i++) { a[i] = i + 3u; } }\n")};
    for (int i = 0; i < 2; i++) {
        WGPUShaderModule m = wgpuDeviceCreateShaderModuleTrusted(g.device, &(WGPUShaderModuleDescriptor){.nextInChain = &s.chain}, i ? WGPUShaderRuntimeChecks_BoundsChecks | WGPUShaderRuntimeChecks_ForceLoopBounding : WGPUShaderRuntimeChecks_None);
        run_module(i ? "checked" : "unchecked", m, "main");
        wgpuShaderModuleRelease(m);
    }
}

/* Optional shader features, each a small compute program writing up to 8 words to `o`. */
static const struct { const char *name; uint32_t feature; const char *src; } PROGRAMS[] = {
#define O "@group(0) @binding(0) var<storage, read_write> o: array<u32, 8>;\n"
#define MAIN "@compute @workgroup_size(1) fn main() "
    {"f16", WGPUFeatureName_ShaderF16, "enable f16;\n" O MAIN "{ let a = vec4h(1.5h, -2.25h, 0.1h, 3000.0h); o[0] = bitcast<u32>(vec2h(a.x, a.y)); o[1] = bitcast<u32>(f32(a.z)); o[2] = bitcast<u32>(f32(a.w * 2.0h)); o[3] = pack2x16float(vec2f(a.zw)); o[4] = u32(dot(a, vec4h(2.0h))); }\n"},
    {"int64", WGPUNativeFeature_ShaderInt64, O MAIN "{ var a = 0xfedcba9876543210lu; o[0] = u32(a >> 32u); a = a * 3lu + u64(o[0]); o[1] = u32(a); o[2] = u32(a >> 32u); let s = -5000000000li / 7li; o[3] = u32(s); o[4] = u32(a % 1000003lu); }\n"},
    {"int16", WGPUNativeFeature_ShaderI16, "enable wgpu_int16;\n" O MAIN "{ let a = i16(o[7]) - 5; let b = u16(70000u); o[0] = u32(a); o[1] = u32(b); }\n"},
    {"int64-atomic-min-max", WGPUNativeFeature_ShaderInt64AtomicMinMax, "struct S { a: atomic<u64>, b: array<u32, 6> }\n@group(0) @binding(0) var<storage, read_write> o: S;\n@compute @workgroup_size(32) fn main(@builtin(local_invocation_index) i: u32) { atomicMax(&o.a, (u64(i) << 33u) + 5lu); }\n"},
    {"coherent", WGPUNativeFeature_MemoryDecorationCoherent, "@group(0) @binding(0) @coherent var<storage, read_write> o: array<atomic<u32>, 8>;\n@compute @workgroup_size(32) fn main(@builtin(local_invocation_index) i: u32) { atomicAdd(&o[i % 8u], i); }\n"},
    {"float32-atomic", WGPUNativeFeature_ShaderFloat32Atomic, "@group(0) @binding(0) var<storage, read_write> o: array<atomic<f32>, 8>;\n@compute @workgroup_size(32) fn main() { atomicAdd(&o[0], 0.5); }\n"},
    {"subgroups", WGPUFeatureName_Subgroups, "enable subgroups;\n" "@group(0) @binding(0) var<storage, read_write> o: array<atomic<u32>, 8>;\n@compute @workgroup_size(64) fn main(@builtin(local_invocation_index) i: u32, @builtin(subgroup_size) n: u32, @builtin(subgroup_invocation_id) s: u32) {\n"
        "  let sum = subgroupAdd(1u); if (sum == n) { atomicAdd(&o[0], 1u); } if (subgroupBroadcastFirst(s) == 0u) { atomicAdd(&o[1], 1u); } if (subgroupExclusiveAdd(1u) == s) { atomicAdd(&o[2], 1u); }\n"
        "  if (subgroupElect()) { atomicAdd(&o[3], n); } if (subgroupMax(s) == n - 1u) { atomicAdd(&o[4], 1u); } if (countOneBits(subgroupBallot(true).x) == min(n, 32u)) { atomicAdd(&o[5], 1u); } if (subgroupAll(i < 64u) && !subgroupAny(i > 64u)) { atomicAdd(&o[6], 1u); } if (subgroupShuffleXor(s, 1u) == (s ^ 1u)) { atomicAdd(&o[7], 1u); } }\n"},
    {"subgroup-barrier", WGPUNativeFeature_SubgroupBarrier, O "var<workgroup> w: array<u32, 64>;\n@compute @workgroup_size(64) fn main(@builtin(local_invocation_index) i: u32) { w[i] = 1u; subgroupBarrier(); if (i == 0u) { o[0] = w[0]; } }\n"},
    {"subgroup-barrier-enabled", WGPUNativeFeature_SubgroupBarrier, "enable subgroups;\n" O "var<workgroup> w: array<u32, 64>;\n@compute @workgroup_size(64) fn main(@builtin(local_invocation_index) i: u32) { w[i] = 1u; subgroupBarrier(); if (i == 0u) { o[0] = w[0]; } }\n"},
    {"packed", 0, O MAIN "{ o[0] = dot4U8Packed(0x01020304u, 0x05060708u); o[1] = u32(dot4I8Packed(0xff020304u, 0x05060708u)); o[2] = pack4xI8(vec4i(1, -1, 127, -128)); o[3] = pack4xU8Clamp(vec4u(1, 300, 5, 255)); let v = unpack4xI8(0x80ff017fu); o[4] = u32(v.x + v.y + v.z + v.w); }\n"},
    {"bits", 0, O MAIN "{ o[0] = countOneBits(0xf0f0u); o[1] = countLeadingZeros(0x00010000u); o[2] = countTrailingZeros(0u); o[3] = reverseBits(1u); o[4] = firstLeadingBit(0u); o[5] = u32(firstLeadingBit(-2)); o[6] = extractBits(0xabcdef12u, 8u, 12u); o[7] = insertBits(0xffffffffu, 0u, 28u, 10u); }\n"},
    {"integer-edges", 0, O MAIN "{ var z = 0; var m = -2147483647 - 1; o[0] = u32(m / z); o[1] = u32(m % z); o[2] = u32(m / (z - 1)); o[3] = u32(m % (z - 1)); o[4] = 7u / u32(z); o[5] = u32(abs(m)); o[6] = 1u << (33u + u32(z)) % 32u; o[7] = u32(i32(1e20 + f32(z))); }\n"},
    {"zeroed-variables", 0, O "struct S { a: vec3f, b: mat2x3f, c: array<bool, 3> }\nvar<private> p: S;\nvar<workgroup> w: S;\n" MAIN "{ var f: S; o[0] = select(0u, 1u, all(f.a == vec3f()) && !f.c[1]); o[1] = select(0u, 1u, all(p.b[1] == vec3f()) && !p.c[2]); o[2] = select(0u, 1u, all(w.b[1] == vec3f()) && !w.c[2]); }\n"},
};
static void programs(uint32_t n) {
    cf_name("program/%s", PROGRAMS[n].name);
    if (!cf_has(PROGRAMS[n].feature)) { cf_out(NULL, "not supported"); return; }
    WGPUShaderModule m = bt_shader(&g, "p", PROGRAMS[n].src);
    run_module(NULL, m, "main");
    wgpuShaderModuleRelease(m);
}
/* Fragment and vertex stage features, drawn over a 4x1 target. */
static void stages(uint32_t n) {
#define FULL "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(f32(i / 2u) * 4.0 - 1.0, f32(i % 2u) * 4.0 - 1.0, 0.5, 1.0); }\n"
    static const struct { const char *name; uint32_t feature; const char *src; uint32_t vertices; } C[] = {
        {"dual-source", WGPUFeatureName_DualSourceBlending, "enable dual_source_blending;\nstruct F { @location(0) @blend_src(0) a: vec4f, @location(0) @blend_src(1) b: vec4f }\n" FULL "@fragment fn fs() -> F { return F(vec4f(1.0, 0.5, 0.0, 1.0), vec4f(0.5, 0.5, 1.0, 1.0)); }\n", 3},
        {"clip-distances", WGPUFeatureName_ClipDistances, "enable clip_distances;\nstruct V { @builtin(position) p: vec4f, @builtin(clip_distances) c: array<f32, 1> }\n@vertex fn vs(@builtin(vertex_index) i: u32) -> V { let p = vec4f(f32(i / 2u) * 4.0 - 1.0, f32(i % 2u) * 4.0 - 1.0, 0.5, 1.0); return V(p, array<f32, 1>(p.x)); }\n@fragment fn fs() -> @location(0) vec4f { return vec4f(1.0); }\n", 3},
        {"primitive-index", WGPUFeatureName_PrimitiveIndex, "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(f32(i / 6u) * 0.5 - 1.0 + f32(array(0u, 0u, 1u, 1u, 0u, 1u)[i % 6u]) * 0.5, f32(array(0u, 1u, 0u, 0u, 1u, 1u)[i % 6u]) * 2.0 - 1.0, 0.5, 1.0); }\n@fragment fn fs(@builtin(primitive_index) i: u32) -> @location(0) vec4f { return vec4f(f32(i / 2u) / 5.0, 0.0, 0.0, 1.0); }\n", 24},
        {"primitive-index-enabled", WGPUFeatureName_PrimitiveIndex, "enable primitive_index;\n@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(f32(i / 6u) * 0.5 - 1.0 + f32(array(0u, 0u, 1u, 1u, 0u, 1u)[i % 6u]) * 0.5, f32(array(0u, 1u, 0u, 0u, 1u, 1u)[i % 6u]) * 2.0 - 1.0, 0.5, 1.0); }\n@fragment fn fs(@builtin(primitive_index) i: u32) -> @location(0) vec4f { return vec4f(f32(i / 2u) / 5.0, 0.0, 0.0, 1.0); }\n", 24},
        {"barycentrics", WGPUNativeFeature_ShaderBarycentrics, FULL "@fragment fn fs(@builtin(barycentric) b: vec3f) -> @location(0) vec4f { return vec4f(floor(b * 4.0 + 0.5) / 4.0, 1.0); }\n", 3},
        {"early-depth", WGPUNativeFeature_ShaderEarlyDepthTest, FULL "@fragment @early_depth_test(force) fn fs() -> @location(0) vec4f { return vec4f(0.2, 0.4, 0.6, 1.0); }\n", 3},
        {"derivatives", 0, FULL "@fragment fn fs(@builtin(position) p: vec4f) -> @location(0) vec4f { return vec4f(dpdx(p.x * p.x) / 8.0, dpdxCoarse(p.x) / 2.0, dpdyFine(p.y * 3.0) / 8.0, fwidth(p.x) / 4.0); }\n", 3},
        {"discard", 0, FULL "@fragment fn fs(@builtin(position) p: vec4f) -> @location(0) vec4f { if (u32(p.x) == 2u) { discard; } return vec4f(1.0, 0.0, 0.0, 1.0); }\n", 3},
        {"front-facing", 0, FULL "@fragment fn fs(@builtin(front_facing) f: bool) -> @location(0) vec4f { return select(vec4f(1.0, 0.0, 0.0, 1.0), vec4f(0.0, 1.0, 0.0, 1.0), f); }\n", 3},
        {"vertex-storage-write", WGPUNativeFeature_VertexWritableStorage, "@group(0) @binding(0) var<storage, read_write> o: array<atomic<u32>, 8>;\n@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { atomicAdd(&o[i], i + 1u); return vec4f(f32(i / 2u) * 4.0 - 1.0, f32(i % 2u) * 4.0 - 1.0, 0.5, 1.0); }\n@fragment fn fs() -> @location(0) vec4f { atomicAdd(&o[7], 1u); return vec4f(1.0); }\n", 3}};
    cf_name("stage/%s", C[n].name);
    if (!cf_has(C[n].feature)) { cf_out(NULL, "not supported"); return; }
    WGPUBlendState dual = {.color = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_One, .dstFactor = WGPUBlendFactor_OneMinusSrc1}, .alpha = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_One, .dstFactor = WGPUBlendFactor_Zero}};
    WGPURenderPipeline p = cf_pipe((CfPipe){.wgsl = C[n].src, .blend = n == 0 ? &dual : NULL});
    if (cf_pending_errors()) { cf_out(NULL, "not allowed"); return; }
    CfTarget t = cf_target(4, 1, WGPUTextureFormat_RGBA8Unorm, 1, 0);
    t.clear = (WGPUColor){0.2, 0.8, 0.4, 0};
    WGPURenderPassEncoder r = cf_begin(&t);
    wgpuRenderPassEncoderSetPipeline(r, p);
    WGPUBuffer b = NULL;
    if (n == 9) {
        b = cf_buf(32, NULL);
        WGPUBindGroupLayout l = wgpuRenderPipelineGetBindGroupLayout(p, 0);
        WGPUBindGroup bg = cf_group(l, &(WGPUBindGroupEntry)CF_BIND_BUF(0, b), 1);
        wgpuRenderPassEncoderSetBindGroup(r, 0, bg, 0, NULL);
        wgpuBindGroupRelease(bg); wgpuBindGroupLayoutRelease(l);
    }
    wgpuRenderPassEncoderDraw(r, C[n].vertices, 1, 0, 0);
    cf_end(&t, r);
    uint8_t *px = cf_pixels(&t, 4);
    cf_hex(NULL, px, 16);
    free(px);
    if (b) { show_u32("buffer", b, 8); wgpuBufferRelease(b); }
    cf_target_free(&t);
    wgpuRenderPipelineRelease(p);
}
/* One draw to every layer of an array texture. */
static void multiview(uint32_t i0) {
    (void)i0;
    if (!cf_has(WGPUNativeFeature_Multiview)) { cf_out(NULL, "not supported"); return; }
    cf_out(NULL, "supported, not tested: webgpu.h has no field to ask for it");
}

static void submissions(uint32_t i0) {
    (void)i0;
    WGPUBuffer b = cf_buf(1 << 20, NULL);
    WGPUSubmissionIndex s[3];
    for (int i = 0; i < 3; i++) {
        WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
        wgpuCommandEncoderClearBuffer(e, b, 0, 1 << 20);
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e, NULL);
        s[i] = wgpuQueueSubmitForIndex(g.queue, 1, &cb);
        wgpuCommandBufferRelease(cb); wgpuCommandEncoderRelease(e);
    }
    cf_out("indices", "%s", s[0] < s[1] && s[1] < s[2] ? "rising" : "WRONG");
    cf_out("wait-second", "%s", (wgpuDevicePoll(g.device, true, &s[1]), cf_errors()));
    cf_out("wait-all", "%d", (int)wgpuDevicePoll(g.device, true, NULL));
    cf_out("poll-idle", "%d", (int)wgpuDevicePoll(g.device, false, NULL));
    wgpuBufferRelease(b);
}
static void report(uint32_t i0) {
    (void)i0;
    WGPUGlobalReport r0 = {0}, r = {0}, r2 = {0};
    wgpuGenerateReport(g.instance, &r0);
    WGPUBuffer b[3];
    for (int i = 0; i < 3; i++) b[i] = cf_buf(16, NULL);
    WGPUSampler s = cf_sampler(WGPUFilterMode_Linear, 0, 0);
    WGPUTexture t = cf_tex(1, 1, 1, 1, WGPUTextureFormat_R8Unorm, WGPUTextureUsage_TextureBinding);
    WGPUTextureView v = wgpuTextureCreateView(t, NULL);
    wgpuGenerateReport(g.instance, &r);
#define D(F) (long)(r.hub.F.numKeptFromUser - r0.hub.F.numKeptFromUser)
    cf_out("created", "buffers %ld, samplers %ld, textures %ld, views %ld, devices %ld", D(buffers), D(samplers), D(textures), D(textureViews), D(devices));
    for (int i = 0; i < 3; i++) wgpuBufferRelease(b[i]);
    wgpuSamplerRelease(s); wgpuTextureViewRelease(v); wgpuTextureRelease(t);
    wgpuGenerateReport(g.instance, &r2);
    cf_out("released", "%s", r2.hub.buffers.numKeptFromUser == r0.hub.buffers.numKeptFromUser && r2.hub.textures.numKeptFromUser == r0.hub.textures.numKeptFromUser ? "back to the start" : "WRONG");
    cf_out("one-each", "adapters %zu, devices %zu, queues %zu", r2.hub.adapters.numKeptFromUser, r2.hub.devices.numKeptFromUser, r2.hub.queues.numKeptFromUser);
}
static int g_logged[6];
static void *g_log_user;
static void logged(WGPULogLevel l, WGPUStringView m, void *u) { (void)m; if (l <= 5) g_logged[l]++; g_log_user = u; }
static void logging(uint32_t i0) {
    (void)i0;
    int x;
    wgpuSetLogCallback(logged, &x);
    for (int l = 0; l < 6; l += 5) {
        memset(g_logged, 0, sizeof g_logged);
        wgpuSetLogLevel((WGPULogLevel)l);
        WGPUBuffer b = cf_buf(16, NULL);
        uint32_t *r = bt_read_buffer(&g, b, 0, 16);
        free(r);
        wgpuBufferRelease(b);
        int n = 0;
        for (int i = 0; i < 6; i++) n += g_logged[i];
        cf_out(l ? "trace" : "off", "%s", n ? "messages" : "silent");
    }
    wgpuSetLogLevel(WGPULogLevel_Off);
    cf_out("userdata", "%s", g_log_user == &x ? "ok" : "WRONG");
}
static void handles(uint32_t i0) {
    (void)i0;
    WGPUTexture t = cf_tex(1, 1, 1, 1, WGPUTextureFormat_R8Unorm, WGPUTextureUsage_TextureBinding);
    cf_out("metal-device", "%s", wgpuDeviceGetNativeMetalDevice(g.device) ? "given" : "null");
    cf_out("metal-queue", "%s", wgpuQueueGetNativeMetalCommandQueue(g.queue) ? "given" : "null");
    cf_out("metal-texture", "%s", wgpuTextureGetNativeMetalTexture(t) ? "given" : "null");
    cf_out("timestamp-period", "%g", (double)wgpuQueueGetTimestampPeriod(g.queue));
    wgpuTextureRelease(t);
}
/* Without MTL_CAPTURE_ENABLED=1 the system refuses to capture. */
static void capture(uint32_t i0) {
    (void)i0;
    cf_out("start", "%d", (int)wgpuDeviceStartGraphicsDebuggerCapture(g.device));
    WGPUBuffer b = cf_buf(16, "0123456789abcdef");
    void *p = bt_read_buffer(&g, b, 0, 16);
    wgpuDeviceStopGraphicsDebuggerCapture(g.device);
    cf_expect("work", p, "0123456789abcdef", 16);
    free(p);
    wgpuBufferRelease(b);
}
static void debug_groups(uint32_t i0) {
    (void)i0;
    WGPUStringView s = bt_sv("group");
    CfTarget t = cf_target(1, 1, WGPUTextureFormat_RGBA8Unorm, 1, 0);
    WGPUCommandEncoder e = t.enc = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    wgpuCommandEncoderPushDebugGroup(e, s); wgpuCommandEncoderInsertDebugMarker(e, s);
    WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, &(WGPUComputePassDescriptor){.label = s});
    wgpuComputePassEncoderPushDebugGroup(c, s); wgpuComputePassEncoderInsertDebugMarker(c, s); wgpuComputePassEncoderPopDebugGroup(c);
    wgpuComputePassEncoderEnd(c); wgpuComputePassEncoderRelease(c);
    WGPURenderPassEncoder r = cf_begin(&t);
    wgpuRenderPassEncoderPushDebugGroup(r, s); wgpuRenderPassEncoderInsertDebugMarker(r, s); wgpuRenderPassEncoderPopDebugGroup(r);
    wgpuRenderPassEncoderEnd(r); wgpuRenderPassEncoderRelease(r);
    wgpuCommandEncoderPopDebugGroup(e);
    t.enc = NULL;
    bt_submit(&g, e);
    cf_out(NULL, "%s", cf_errors());
    cf_target_free(&t);
}

/* ---- Not implemented by wgpu-native: each call aborts there ---- */
static void on_compute(WGPUCreatePipelineAsyncStatus s, WGPUComputePipeline p, WGPUStringView m, void *u1, void *u2) { (void)m; (void)u2; *(int *)u1 = (int)s; if (p) wgpuComputePipelineRelease(p); }
static void on_render(WGPUCreatePipelineAsyncStatus s, WGPURenderPipeline p, WGPUStringView m, void *u1, void *u2) { (void)m; (void)u2; *(int *)u1 = (int)s; if (p) wgpuRenderPipelineRelease(p); }
static void on_info(WGPUCompilationInfoRequestStatus s, WGPUCompilationInfo const *i, void *u1, void *u2) { (void)u2; *(int *)u1 = (int)s * 100 + (i ? (int)i->messageCount : 99); }
static void unimplemented(uint32_t n) {
    static const char *const NAME[] = {"GetProcAddress", "BindGroupSetLabel", "BindGroupLayoutSetLabel", "BufferSetLabel", "CommandBufferSetLabel", "CommandEncoderSetLabel", "ComputePassEncoderSetLabel", "ComputePipelineSetLabel",
        "DeviceSetLabel", "PipelineLayoutSetLabel", "QuerySetSetLabel", "QueueSetLabel", "RenderBundleEncoderSetLabel", "RenderBundleSetLabel", "RenderPassEncoderSetLabel", "RenderPipelineSetLabel", "SamplerSetLabel", "ShaderModuleSetLabel",
        "TextureSetLabel", "TextureViewSetLabel", "DeviceCreateComputePipelineAsync", "DeviceCreateRenderPipelineAsync", "DeviceGetAdapterInfo", "DeviceGetLostFuture", "InstanceGetWGSLLanguageFeatures", "InstanceHasWGSLLanguageFeature",
        "ShaderModuleGetCompilationInfo", "InstanceWaitAny", "GetInstanceFeatures", "HasInstanceFeature", "TextureGetTextureBindingViewDimension",
        "SurfaceSetLabel", "ExternalTextureSetLabel", "ExternalTextureAddRef", "ExternalTextureRelease", "SupportedInstanceFeaturesFreeMembers", "SupportedWGSLLanguageFeaturesFreeMembers"};
    cf_name("unimplemented/%s", NAME[n]);
    WGPUStringView l = bt_sv("label");
    WGPUShaderModule m = bt_shader(&g, "u", "@compute @workgroup_size(1) fn main() {}\n@vertex fn vs() -> @builtin(position) vec4f { return vec4f(); }\n");
    WGPUTexture t = cf_tex(1, 1, 1, 1, WGPUTextureFormat_R8Unorm, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_RenderAttachment);
    WGPUTextureView v = wgpuTextureCreateView(t, NULL);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPUBindGroupLayout bl = wgpuDeviceCreateBindGroupLayout(g.device, &(WGPUBindGroupLayoutDescriptor){0});
    WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(g.device, &(WGPUPipelineLayoutDescriptor){0});
    WGPUTextureFormat f = WGPUTextureFormat_R8Unorm;
    int st = 0;
    switch (n) {
    case 0: { WGPUProc p = wgpuGetProcAddress(bt_sv("wgpuCreateInstance")), q = wgpuGetProcAddress(bt_sv("wgpuNonsense")); cf_out(NULL, "%s, unknown %s", p == (WGPUProc)wgpuCreateInstance ? "right" : p ? "another function" : "null", q ? "given" : "null"); return; }
    case 1: wgpuBindGroupSetLabel(cf_group(bl, NULL, 0), l); break;
    case 2: wgpuBindGroupLayoutSetLabel(bl, l); break;
    case 3: wgpuBufferSetLabel(cf_buf(4, NULL), l); break;
    case 4: wgpuCommandBufferSetLabel(wgpuCommandEncoderFinish(e, NULL), l); break;
    case 5: wgpuCommandEncoderSetLabel(e, l); break;
    case 6: wgpuComputePassEncoderSetLabel(wgpuCommandEncoderBeginComputePass(e, NULL), l); break;
    case 7: wgpuComputePipelineSetLabel(bt_compute(&g, "u", m, "main", NULL), l); break;
    case 8: wgpuDeviceSetLabel(g.device, l); break;
    case 9: wgpuPipelineLayoutSetLabel(pl, l); break;
    case 10: wgpuQuerySetSetLabel(wgpuDeviceCreateQuerySet(g.device, &(WGPUQuerySetDescriptor){.type = WGPUQueryType_Occlusion, .count = 1}), l); break;
    case 11: wgpuQueueSetLabel(g.queue, l); break;
    case 12: case 13: {
        WGPURenderBundleEncoder b = wgpuDeviceCreateRenderBundleEncoder(g.device, &(WGPURenderBundleEncoderDescriptor){.colorFormatCount = 1, .colorFormats = &f, .sampleCount = 1});
        if (n == 12) wgpuRenderBundleEncoderSetLabel(b, l); else wgpuRenderBundleSetLabel(wgpuRenderBundleEncoderFinish(b, NULL), l);
        break;
    }
    case 14: wgpuRenderPassEncoderSetLabel(wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &(WGPURenderPassColorAttachment){.view = v, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store}}), l); break;
    case 15: wgpuRenderPipelineSetLabel(cf_pipe((CfPipe){.wgsl = CF_QUAD_WGSL CF_QUAD_FS, .vb = &cf_quad_layout, .nvb = 1}), l); break;
    case 16: wgpuSamplerSetLabel(cf_sampler(WGPUFilterMode_Linear, 0, 0), l); break;
    case 17: wgpuShaderModuleSetLabel(m, l); break;
    case 18: wgpuTextureSetLabel(t, l); break;
    case 19: wgpuTextureViewSetLabel(v, l); break;
    case 20: wgpuDeviceCreateComputePipelineAsync(g.device, &(WGPUComputePipelineDescriptor){.compute = {.module = m, .entryPoint = bt_sv("main")}}, (WGPUCreateComputePipelineAsyncCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_compute, .userdata1 = &st}); break;
    case 21: wgpuDeviceCreateRenderPipelineAsync(g.device, &(WGPURenderPipelineDescriptor){.vertex = {.module = m, .entryPoint = bt_sv("vs")}, .primitive = {.topology = WGPUPrimitiveTopology_PointList}, .multisample = {.count = 1, .mask = 1}, .depthStencil = &(WGPUDepthStencilState){.format = WGPUTextureFormat_Depth32Float, .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Less}}, (WGPUCreateRenderPipelineAsyncCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_render, .userdata1 = &st}); break;
    case 22: { WGPUAdapterInfo i = {0}; WGPUStatus s = wgpuDeviceGetAdapterInfo(g.device, &i); cf_out(NULL, "status %d, '%.*s'", (int)s, (int)i.device.length, i.device.data); return; }
    case 23: wgpuDeviceGetLostFuture(g.device); break;
    case 24: { WGPUSupportedWGSLLanguageFeatures w = {0}; wgpuInstanceGetWGSLLanguageFeatures(g.instance, &w); cf_out(NULL, "%zu features", w.featureCount); return; }
    case 25: cf_out(NULL, "%d", (int)wgpuInstanceHasWGSLLanguageFeature(g.instance, WGPUWGSLLanguageFeatureName_ReadonlyAndReadwriteStorageTextures)); return;
    case 26: wgpuShaderModuleGetCompilationInfo(m, (WGPUCompilationInfoCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_info, .userdata1 = &st}); break;
    case 27: { WGPUFutureWaitInfo w = {0}; cf_out(NULL, "%d", (int)wgpuInstanceWaitAny(g.instance, 1, &w, 0)); return; }
    case 28: { WGPUSupportedInstanceFeatures w = {0}; wgpuGetInstanceFeatures(&w); cf_out(NULL, "%zu features", w.featureCount); return; }
    case 29: cf_out(NULL, "%d", (int)wgpuHasInstanceFeature(WGPUInstanceFeatureName_TimedWaitAny)); return;
    case 30: cf_out(NULL, "%d", (int)wgpuTextureGetTextureBindingViewDimension(t)); return;
    /* Nothing hands out these objects; both libraries must abort before looking at them. */
    case 31: wgpuSurfaceSetLabel((WGPUSurface)(void *)&st, l); break;
    case 32: wgpuExternalTextureSetLabel((WGPUExternalTexture)(void *)&st, l); break;
    case 33: wgpuExternalTextureAddRef((WGPUExternalTexture)(void *)&st); break;
    case 34: wgpuExternalTextureRelease((WGPUExternalTexture)(void *)&st); break;
    case 35: wgpuSupportedInstanceFeaturesFreeMembers((WGPUSupportedInstanceFeatures){0}); break;
    case 36: wgpuSupportedWGSLLanguageFeaturesFreeMembers((WGPUSupportedWGSLLanguageFeatures){0}); break;
    }
    for (int i = 0; !st && (n == 20 || n == 21 || n == 26) && i < 1000; i++) { wgpuInstanceProcessEvents(g.instance); usleep(1000); }
    cf_out(NULL, "returned, status %d", st);
}
static const CfCheck CHECKS[] = {{"shader-language", languages, 7}, {"entry-point", entry_points, 4}, {"trusted", trusted, 0}, {"program", programs, sizeof PROGRAMS / sizeof PROGRAMS[0]}, {"stage", stages, 10}, {"multiview", multiview, 0}, {"submissions", submissions, 0},
                                 {"report", report, 0}, {"handles", handles, 0}, {"debug-groups", debug_groups, 0}, {"unimplemented", unimplemented, 37}, {"capture", capture, 0}, {"logging", logging, 0}};
CF_GROUP(cf_native, CHECKS, false);
