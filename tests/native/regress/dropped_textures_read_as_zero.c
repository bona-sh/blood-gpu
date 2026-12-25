/* A texture that a pass dropped with WGPUStoreOp_Discard reads as zero in the same command encoder, whoever reads it: a
 * bind group used before as well, a render bundle, a copy, a pass that has the texture as its read-only depth buffer. */
#include "../common/bt.h"

enum { N = 8, SLOTS = 12 };
static Bt bt;
static WGPUBuffer out;
static WGPUCommandEncoder e;
static uint32_t used;
static const char *names[SLOTS];

static WGPUTexture texture(WGPUTextureFormat f, uint32_t layers, WGPUTextureUsage more) {
    return wgpuDeviceCreateTexture(bt.device, &(WGPUTextureDescriptor){.usage = WGPUTextureUsage_RenderAttachment | more, .dimension = WGPUTextureDimension_2D,
        .size = {N, N, layers}, .format = f, .mipLevelCount = 1, .sampleCount = 1});
}
static WGPUTextureView view(WGPUTexture t, uint32_t layer, WGPUTextureAspect a) {
    return wgpuTextureCreateView(t, &(WGPUTextureViewDescriptor){.dimension = WGPUTextureViewDimension_2D, .mipLevelCount = 1, .baseArrayLayer = layer, .arrayLayerCount = 1, .aspect = a});
}
static WGPURenderPassEncoder color_pass(WGPUTextureView v, WGPULoadOp load, WGPUStoreOp store, double red, const WGPURenderPassDepthStencilAttachment *ds) {
    WGPURenderPassColorAttachment a = {.view = v, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = load, .storeOp = store, .clearValue = {red, 0, 0, 1}};
    return wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = v != NULL, .colorAttachments = &a, .depthStencilAttachment = ds});
}
static void end(WGPURenderPassEncoder p) { wgpuRenderPassEncoderEnd(p); wgpuRenderPassEncoderRelease(p); }
static void depth_only(WGPUTextureView v, WGPUStoreOp store, float depth) {
    WGPURenderPassDepthStencilAttachment a = {.view = v, .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = store, .depthClearValue = depth, .stencilLoadOp = WGPULoadOp_Clear, .stencilStoreOp = store, .stencilClearValue = 7};
    end(color_pass(NULL, 0, 0, 0, &a));
}
static WGPUBindGroup group(WGPUBindGroupLayout l, WGPUTextureView v) {
    return wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = l, .entryCount = 1, .entries = &(WGPUBindGroupEntry){.binding = 0, .textureView = v}});
}
static void copy_out(const char *name, WGPUTexture t, uint32_t layer) {
    names[used] = name;
    wgpuCommandEncoderCopyTextureToBuffer(e, &(WGPUTexelCopyTextureInfo){.texture = t, .origin = {0, 0, layer}, .aspect = WGPUTextureAspect_All},
        &(WGPUTexelCopyBufferInfo){.buffer = out, .layout = {.offset = used++ * 2048, .bytesPerRow = 256, .rowsPerImage = N}}, &(WGPUExtent3D){N, N, 1});
}
static WGPURenderPipeline show(const char *fs, WGPUTextureFormat depth, bool stencil) {
    char code[900];
    snprintf(code, sizeof code, "@group(0) @binding(0) var t: %s;\n@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, 0.5, 1.0); }\n"
        "@fragment fn fs(@builtin(position) p: vec4f) -> @location(0) vec4f { return vec4f(%s, 1.0, 0.0, 1.0); }\n", depth ? "texture_depth_2d" : "texture_2d<f32>", fs);
    WGPUShaderModule m = bt_shader(&bt, "show", code);
    WGPUStencilFaceState face = {.compare = stencil ? WGPUCompareFunction_Equal : WGPUCompareFunction_Always, .failOp = WGPUStencilOperation_Keep, .depthFailOp = WGPUStencilOperation_Keep, .passOp = WGPUStencilOperation_Keep};
    WGPUDepthStencilState ds = {.format = depth, .depthWriteEnabled = WGPUOptionalBool_False, .depthCompare = WGPUCompareFunction_Always, .stencilFront = face, .stencilBack = face, .stencilReadMask = 0xff};
    WGPURenderPipeline p = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){.vertex = {.module = m, .entryPoint = bt_sv("vs")}, .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .multisample = {.count = 1, .mask = ~0u},
        .depthStencil = depth ? &ds : NULL, .fragment = &(WGPUFragmentState){.module = m, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &(WGPUColorTargetState){.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All}}});
    wgpuShaderModuleRelease(m);
    return p;
}

int main(void) {
    const WGPUTextureFormat RGBA = WGPUTextureFormat_RGBA8Unorm, DS = WGPUTextureFormat_Depth24PlusStencil8;
    const WGPUTextureUsage SAMPLED = WGPUTextureUsage_TextureBinding, SRC = WGPUTextureUsage_CopySrc;
    bt = bt_open();
    out = bt_buffer(&bt, "out", SLOTS * 2048, WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst, NULL);
    WGPUTexture color = texture(RGBA, 2, SAMPLED | SRC), depth = texture(DS, 1, SAMPLED), target = texture(RGBA, 1, SRC);
    WGPUTextureView layer[2] = {view(color, 0, WGPUTextureAspect_All), view(color, 1, WGPUTextureAspect_All)}, dv = view(depth, 0, WGPUTextureAspect_All), dread = view(depth, 0, WGPUTextureAspect_DepthOnly), tv = view(target, 0, WGPUTextureAspect_All), only = view(texture(DS, 1, 0), 0, WGPUTextureAspect_All);
    WGPURenderPipeline show_color = show("textureLoad(t, vec2i(p.xy), 0).x", 0, false), show_depth = show("textureLoad(t, vec2i(p.xy), 0)", DS, false), if_stencil_0 = show("textureLoad(t, vec2i(p.xy), 0) + 0.25", DS, true);
    WGPUBindGroupLayout cl = wgpuRenderPipelineGetBindGroupLayout(show_color, 0), dl = wgpuRenderPipelineGetBindGroupLayout(show_depth, 0), sl = wgpuRenderPipelineGetBindGroupLayout(if_stencil_0, 0);
    WGPUBindGroup g[2] = {group(cl, layer[0]), group(cl, layer[1])}, dg = group(dl, dread), sg = group(sl, dread);
    WGPUShaderModule m = bt_shader(&bt, "sum", "@group(0) @binding(0) var t: texture_2d<f32>;\n@group(0) @binding(1) var<storage, read_write> o: array<vec4f>;\n@compute @workgroup_size(1) fn main() { o[0] = textureLoad(t, vec2i(3, 3), 0); }\n");
    WGPUComputePipeline sum = bt_compute(&bt, "sum", m, "main", NULL);
    WGPUBindGroupLayout ul = wgpuComputePipelineGetBindGroupLayout(sum, 0);
    WGPUBuffer sums = bt_buffer(&bt, "sums", 16, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, NULL);
    WGPUBindGroup ug = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = ul, .entryCount = 2, .entries = (WGPUBindGroupEntry[]){{.binding = 0, .textureView = layer[1]}, {.binding = 1, .buffer = sums, .size = 16}}});
    WGPURenderBundleEncoder be = wgpuDeviceCreateRenderBundleEncoder(bt.device, &(WGPURenderBundleEncoderDescriptor){.colorFormatCount = 1, .colorFormats = &RGBA, .sampleCount = 1});
    wgpuRenderBundleEncoderSetPipeline(be, show_color);
    wgpuRenderBundleEncoderSetBindGroup(be, 0, g[1], 0, NULL);
    wgpuRenderBundleEncoderDraw(be, 3, 1, 0, 0);
    WGPURenderBundle bundle = wgpuRenderBundleEncoderFinish(be, NULL);

    e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    for (int i = 0; i < 2; i++) end(color_pass(layer[i], WGPULoadOp_Clear, WGPUStoreOp_Store, 1, NULL));
#define SHOW(name, pipe, bg, ds) do { \
        WGPURenderPassEncoder p = color_pass(tv, WGPULoadOp_Clear, WGPUStoreOp_Store, 0.5, ds); \
        wgpuRenderPassEncoderSetPipeline(p, pipe); wgpuRenderPassEncoderSetBindGroup(p, 0, bg, 0, NULL); wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0); end(p); copy_out(name, target, 0); \
    } while (0)
#define DROP(i) end(color_pass(layer[i], WGPULoadOp_Load, WGPUStoreOp_Discard, 1, NULL))
    SHOW("stored", show_color, g[1], NULL);
    DROP(1);
    SHOW("dropped", show_color, g[1], NULL);
    SHOW("its neighbour", show_color, g[0], NULL);
    end(color_pass(layer[1], WGPULoadOp_Clear, WGPUStoreOp_Store, 1, NULL));
    SHOW("stored again", show_color, g[1], NULL);
    DROP(1);
    WGPURenderPassEncoder p = color_pass(tv, WGPULoadOp_Clear, WGPUStoreOp_Store, 0.5, NULL);
    wgpuRenderPassEncoderExecuteBundles(p, 1, &bundle);
    end(p);
    copy_out("dropped, in a bundle", target, 0);
    end(color_pass(layer[1], WGPULoadOp_Clear, WGPUStoreOp_Store, 1, NULL));
    DROP(1);
    copy_out("dropped, copied", color, 1);
    end(color_pass(layer[1], WGPULoadOp_Clear, WGPUStoreOp_Store, 1, NULL));
    DROP(1);
    WGPUComputePassEncoder cp = wgpuCommandEncoderBeginComputePass(e, NULL);
    wgpuComputePassEncoderSetPipeline(cp, sum);
    wgpuComputePassEncoderSetBindGroup(cp, 0, ug, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(cp, 1, 1, 1);
    wgpuComputePassEncoderEnd(cp);
    depth_only(dv, WGPUStoreOp_Store, 1);
    WGPURenderPassDepthStencilAttachment ro = {.view = dv, .depthReadOnly = true, .stencilReadOnly = true};
    SHOW("depth stored", show_depth, dg, &ro);
    depth_only(dv, WGPUStoreOp_Discard, 1);
    SHOW("depth dropped", show_depth, dg, &ro);
    depth_only(dv, WGPUStoreOp_Store, 1);
    depth_only(dv, WGPUStoreOp_Discard, 1);
    SHOW("depth dropped, stencil 0", if_stencil_0, sg, &ro);
    /* Nothing but a pass can read this one, so it is only zeroed when a pass loads it. */
    depth_only(only, WGPUStoreOp_Store, 1);
    depth_only(only, WGPUStoreOp_Discard, 1);
    WGPURenderPassDepthStencilAttachment loaded = {.view = only, .depthLoadOp = WGPULoadOp_Load, .depthStoreOp = WGPUStoreOp_Store, .stencilLoadOp = WGPULoadOp_Load, .stencilStoreOp = WGPUStoreOp_Store};
    SHOW("dropped and loaded, stencil 0", if_stencil_0, sg, &loaded);
    DROP(0);
    bt_submit(&bt, e);
    e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    SHOW("dropped by an earlier submit", show_color, g[0], NULL);
    bt_submit(&bt, e);

    uint8_t *px = bt_read_buffer(&bt, out, 0, SLOTS * 2048);
    for (uint32_t i = 0; i < used; i++) {
        const uint8_t *q = px + i * 2048;
        bool even = true;
        for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) even &= !memcmp(q, q + y * 256 + x * 4, 4);
        printf("%s: %u %u %u %u%s\n", names[i], q[0], q[1], q[2], q[3], even ? "" : ", not everywhere");
    }
    float *f = bt_read_buffer(&bt, sums, 0, 16);
    printf("dropped, in a compute pass: %g %g %g %g\n", f[0], f[1], f[2], f[3]);
    printf("errors: %d\n", bt_errors());
    free(px); free(f);
    return 0;
}
