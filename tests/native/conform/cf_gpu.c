#include "cf.h"

WGPUBuffer cf_buf(uint64_t size, const void *data) { return bt_buffer(&g, "buffer", size, CF_BUF, data); }

WGPUTexture cf_tex(uint32_t w, uint32_t h, uint32_t layers, uint32_t mips, WGPUTextureFormat f, WGPUTextureUsage usage) {
    return bt_texture(&g, "texture", w, h, layers, mips, 1, f, usage);
}
WGPUTextureView cf_view(WGPUTexture t, WGPUTextureViewDimension dim, WGPUTextureAspect aspect, uint32_t mip, uint32_t mips, uint32_t layer, uint32_t layers) {
    WGPUTextureViewDescriptor d = {.dimension = dim, .aspect = aspect, .baseMipLevel = mip, .mipLevelCount = mips, .baseArrayLayer = layer, .arrayLayerCount = layers};
    return wgpuTextureCreateView(t, &d);
}
void cf_write(WGPUTexture t, uint32_t mip, uint32_t x, uint32_t y, uint32_t z, WGPUTextureAspect aspect, const void *data, uint32_t row, uint32_t rows, uint32_t w, uint32_t h, uint32_t d) {
    WGPUTexelCopyTextureInfo dst = {.texture = t, .mipLevel = mip, .origin = {x, y, z}, .aspect = aspect};
    WGPUTexelCopyBufferLayout l = {.bytesPerRow = row, .rowsPerImage = rows};
    wgpuQueueWriteTexture(g.queue, &dst, data, (size_t)row * rows * d, &l, &(WGPUExtent3D){w, h, d});
}
uint8_t *cf_read(WGPUTexture t, WGPUTextureAspect aspect, uint32_t mip, uint32_t x, uint32_t y, uint32_t z, uint32_t w, uint32_t h, uint32_t d, uint32_t row, uint32_t rows) {
    uint32_t pitch = (row + 255) & ~255u;
    uint64_t size = (uint64_t)pitch * rows * d;
    WGPUBuffer b = bt_buffer(&g, "readback", size, WGPUBufferUsage_CopySrc, NULL);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPUTexelCopyTextureInfo src = {.texture = t, .mipLevel = mip, .origin = {x, y, z}, .aspect = aspect};
    WGPUTexelCopyBufferInfo dst = {.buffer = b, .layout = {.bytesPerRow = pitch, .rowsPerImage = rows}};
    wgpuCommandEncoderCopyTextureToBuffer(e, &src, &dst, &(WGPUExtent3D){w, h, d});
    bt_submit(&g, e);
    uint8_t *p = bt_read_buffer(&g, b, 0, size);
    wgpuBufferRelease(b);
    for (uint32_t i = 1; i < rows * d; i++) memmove(p + (size_t)i * row, p + (size_t)i * pitch, row);
    return p;
}
WGPUSampler cf_sampler(WGPUFilterMode f, WGPUAddressMode a, WGPUCompareFunction c) {
    WGPUSamplerDescriptor d = {.addressModeU = a, .addressModeV = a, .addressModeW = a, .magFilter = f, .minFilter = f,
                               .mipmapFilter = f == WGPUFilterMode_Linear ? WGPUMipmapFilterMode_Linear : WGPUMipmapFilterMode_Nearest,
                               .lodMaxClamp = 32, .compare = c, .maxAnisotropy = 1};
    return wgpuDeviceCreateSampler(g.device, &d);
}
WGPUBindGroup cf_group(WGPUBindGroupLayout layout, const WGPUBindGroupEntry *e, size_t n) {
    WGPUBindGroupDescriptor d = {.layout = layout, .entryCount = n, .entries = e};
    return wgpuDeviceCreateBindGroup(g.device, &d);
}
bool cf_run(const char *wgsl, const WGPUBindGroupEntry *e, size_t n, uint32_t x, uint32_t y, uint32_t z) {
    WGPUShaderModule m = bt_shader(&g, "compute", wgsl);
    WGPUComputePipeline p = bt_compute(&g, "compute", m, "main", NULL);
    WGPUBindGroupLayout l = wgpuComputePipelineGetBindGroupLayout(p, 0);
    WGPUBindGroup bg = cf_group(l, e, n);
    bool ok = !cf_pending_errors();     /* submitting work with invalid objects aborts in wgpu-native */
    if (ok) {
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(g.device, NULL);
        WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(enc, NULL);
        wgpuComputePassEncoderSetPipeline(c, p);
        wgpuComputePassEncoderSetBindGroup(c, 0, bg, 0, NULL);
        wgpuComputePassEncoderDispatchWorkgroups(c, x, y, z);
        wgpuComputePassEncoderEnd(c);
        wgpuComputePassEncoderRelease(c);
        bt_submit(&g, enc);
    }
    wgpuBindGroupRelease(bg);
    wgpuBindGroupLayoutRelease(l);
    wgpuComputePipelineRelease(p);
    wgpuShaderModuleRelease(m);
    return ok;
}

WGPURenderPipeline cf_pipe(CfPipe p) {
    WGPUShaderModule m = bt_shader(&g, "render", p.wgsl);
    uint32_t nc = p.ncolor == ~0u ? 0 : p.ncolor ? p.ncolor : 1;
    WGPUColorTargetState ct[4];
    for (uint32_t i = 0; i < nc; i++)
        ct[i] = (WGPUColorTargetState){.format = p.color[i] ? p.color[i] : i ? 0 : WGPUTextureFormat_RGBA8Unorm, .blend = p.blend,
                                       .writeMask = p.mask_none ? WGPUColorWriteMask_None : p.mask ? p.mask : WGPUColorWriteMask_All};
    WGPUFragmentState fs = {.module = m, .entryPoint = bt_sv(p.fs ? p.fs : "fs"), .targetCount = nc, .targets = ct,
                            .constantCount = p.nfs_constants, .constants = p.fs_constants};
    WGPURenderPipelineDescriptor d = {
        .label = bt_sv("pipeline"), .layout = p.layout,
        .vertex = {.module = m, .entryPoint = bt_sv(p.vs ? p.vs : "vs"), .bufferCount = p.nvb, .buffers = p.vb, .constantCount = p.nvs_constants, .constants = p.vs_constants},
        .primitive = {.nextInChain = (WGPUChainedStruct *)p.primitive_next, .topology = p.topology ? p.topology : WGPUPrimitiveTopology_TriangleList,
                      .stripIndexFormat = p.strip, .frontFace = p.front ? p.front : WGPUFrontFace_CCW, .cullMode = p.cull ? p.cull : WGPUCullMode_None, .unclippedDepth = p.unclipped},
        .depthStencil = p.ds, .multisample = {.count = p.samples ? p.samples : 1, .mask = p.sample_mask ? p.sample_mask : ~0u, .alphaToCoverageEnabled = p.a2c},
        .fragment = p.fs && !*p.fs ? NULL : &fs};
    WGPURenderPipeline r = wgpuDeviceCreateRenderPipeline(g.device, &d);
    wgpuShaderModuleRelease(m);
    return r;
}

static bool has_stencil(WGPUTextureFormat f) { return f == WGPUTextureFormat_Stencil8 || f == WGPUTextureFormat_Depth24PlusStencil8 || f == WGPUTextureFormat_Depth32FloatStencil8; }

CfTarget cf_target(uint32_t w, uint32_t h, WGPUTextureFormat f, uint32_t samples, WGPUTextureFormat ds) {
    CfTarget t = {.w = w, .h = h, .samples = samples, .format = f, .dsformat = ds, .zclear = 1, .load = WGPULoadOp_Clear, .store = WGPUStoreOp_Store};
    WGPUTextureUsage u = WGPUTextureUsage_RenderAttachment;
    if (f) {
        t.color = bt_texture(&g, "color", w, h, 1, 1, samples, f, samples > 1 ? u | WGPUTextureUsage_TextureBinding : u | WGPUTextureUsage_CopySrc | WGPUTextureUsage_TextureBinding);
        t.cview = wgpuTextureCreateView(t.color, NULL);
        if (samples > 1) {
            t.resolve = bt_texture(&g, "resolve", w, h, 1, 1, 1, f, u | WGPUTextureUsage_CopySrc);
            t.rview = wgpuTextureCreateView(t.resolve, NULL);
        }
    }
    if (ds) {
        t.depth = bt_texture(&g, "depth", w, h, 1, 1, samples, ds, samples > 1 ? u | WGPUTextureUsage_TextureBinding : u | WGPUTextureUsage_CopySrc | WGPUTextureUsage_TextureBinding);
        t.dview = wgpuTextureCreateView(t.depth, NULL);
    }
    return t;
}
WGPURenderPassEncoder cf_begin(CfTarget *t) {
    if (!t->enc) t->enc = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPURenderPassColorAttachment ca = {.view = t->cview, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .resolveTarget = t->rview, .loadOp = t->load, .storeOp = t->store, .clearValue = t->clear};
    WGPURenderPassDepthStencilAttachment da = {.view = t->dview, .depthClearValue = t->zclear, .stencilClearValue = t->sclear};
    if (t->dsformat != WGPUTextureFormat_Stencil8) { da.depthLoadOp = t->load; da.depthStoreOp = t->store; }
    if (has_stencil(t->dsformat)) { da.stencilLoadOp = t->load; da.stencilStoreOp = t->store; }
    WGPURenderPassDescriptor d = {.colorAttachmentCount = t->cview ? 1 : 0, .colorAttachments = &ca, .depthStencilAttachment = t->dview ? &da : NULL,
                                  .occlusionQuerySet = t->occlusion, .timestampWrites = t->timestamps};
    return wgpuCommandEncoderBeginRenderPass(t->enc, &d);
}
void cf_end(CfTarget *t, WGPURenderPassEncoder p) {
    wgpuRenderPassEncoderEnd(p);
    wgpuRenderPassEncoderRelease(p);
    bt_submit(&g, t->enc);
    t->enc = NULL;
}
uint8_t *cf_pixels(CfTarget *t, uint32_t bpp) { return bt_read_texture(&g, t->resolve ? t->resolve : t->color, t->w, t->h, bpp); }
void cf_target_free(CfTarget *t) {
    if (t->cview) { wgpuTextureViewRelease(t->cview); wgpuTextureRelease(t->color); }
    if (t->rview) { wgpuTextureViewRelease(t->rview); wgpuTextureRelease(t->resolve); }
    if (t->dview) { wgpuTextureViewRelease(t->dview); wgpuTextureRelease(t->depth); }
    *t = (CfTarget){0};
}

static const WGPUVertexAttribute QUAD_ATTRS[] = {
    {.format = WGPUVertexFormat_Float32x4, .offset = 0, .shaderLocation = 0},
    {.format = WGPUVertexFormat_Float32, .offset = 16, .shaderLocation = 1},
    {.format = WGPUVertexFormat_Float32x4, .offset = 20, .shaderLocation = 2}};
const WGPUVertexBufferLayout cf_quad_layout = {.stepMode = WGPUVertexStepMode_Instance, .arrayStride = sizeof(CfQuad), .attributeCount = 3, .attributes = QUAD_ATTRS};
void cf_quads(WGPURenderPassEncoder p, const CfTarget *t, const CfQuad *q, uint32_t n) {
    CfQuad v[64];
    if (n > 64) abort();
    for (uint32_t i = 0; i < n; i++) {
        v[i] = q[i];
        v[i].x0 = q[i].x0 / (float)t->w * 2 - 1; v[i].x1 = q[i].x1 / (float)t->w * 2 - 1;
        v[i].y0 = 1 - q[i].y0 / (float)t->h * 2; v[i].y1 = 1 - q[i].y1 / (float)t->h * 2;
    }
    WGPUBuffer b = bt_buffer(&g, "quads", n * sizeof(CfQuad), WGPUBufferUsage_Vertex, v);
    wgpuRenderPassEncoderSetVertexBuffer(p, 0, b, 0, WGPU_WHOLE_SIZE);
    wgpuRenderPassEncoderDraw(p, 6, n, 0, 0);
    wgpuBufferRelease(b);
}
