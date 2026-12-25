/* Attributes of one interleaved buffer, each in a slot of its own: the last vertex has all of its data even though the
 * second slot ends before a whole stride. The reference gives that vertex zeros (naga compares its index with size / stride). */
#include "../common/bt.h"

int main(void) {
    Bt bt = bt_open();
    enum { N = 4 };
    struct { float x, y; uint8_t color[4]; } v[N];
    for (int i = 0; i < N; i++) { v[i].x = (i * 2 + 1) / (float)N - 1; v[i].y = 0; for (int k = 0; k < 4; k++) v[i].color[k] = (uint8_t)(10 * i + k + 1); }
    WGPUBuffer b = bt_buffer(&bt, "vertices", sizeof v, WGPUBufferUsage_Vertex, v);
    WGPUShaderModule m = bt_shader(&bt, "points",
        "struct V { @builtin(position) p: vec4f, @location(0) c: vec4f }\n"
        "@vertex fn vs(@location(0) p: vec2f, @location(1) c: vec4f) -> V { return V(vec4f(p, 0, 1), c); }\n"
        "@fragment fn fs(v: V) -> @location(0) vec4f { return v.c; }\n");
    WGPUTexture t = bt_texture(&bt, "target", N, 1, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
    WGPUVertexAttribute a[2] = {{.format = WGPUVertexFormat_Float32x2, .shaderLocation = 0}, {.format = WGPUVertexFormat_Unorm8x4, .shaderLocation = 1}};
    WGPURenderPipeline p = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){
        .vertex = {.module = m, .entryPoint = bt_sv("vs"), .bufferCount = 2, .buffers = (WGPUVertexBufferLayout[]){
            {.arrayStride = sizeof v[0], .stepMode = WGPUVertexStepMode_Vertex, .attributeCount = 1, .attributes = &a[0]},
            {.arrayStride = sizeof v[0], .stepMode = WGPUVertexStepMode_Vertex, .attributeCount = 1, .attributes = &a[1]}}},
        .primitive = {.topology = WGPUPrimitiveTopology_PointList}, .multisample = {.count = 1, .mask = ~0u},
        .fragment = &(WGPUFragmentState){.module = m, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &(WGPUColorTargetState){.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All}}});
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    WGPURenderPassEncoder r = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &(WGPURenderPassColorAttachment){
        .view = wgpuTextureCreateView(t, NULL), .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {1, 1, 1, 1}}});
    wgpuRenderPassEncoderSetPipeline(r, p);
    wgpuRenderPassEncoderSetVertexBuffer(r, 0, b, 0, sizeof v);
    wgpuRenderPassEncoderSetVertexBuffer(r, 1, b, 8, sizeof v - 8);
    wgpuRenderPassEncoderDraw(r, N, 1, 0, 0);
    wgpuRenderPassEncoderEnd(r);
    wgpuRenderPassEncoderRelease(r);
    bt_submit(&bt, e);
    uint8_t *x = bt_read_texture(&bt, t, N, 1, 4);
    for (int i = 0; i < N; i++) printf("%d %d %d %d\n", x[4 * i], x[4 * i + 1], x[4 * i + 2], x[4 * i + 3]);
    free(x);
    return bt_errors();
}
