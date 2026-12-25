/* The stride of a vertex buffer without attributes is checked too, a bind group layout entry has one kind, and rows of
 * no bytes or images of no rows are errors only where something is copied. */
#include "../common/bt.h"

int main(void) {
    Bt bt = bt_open();
    int n = bt_errors();
    WGPUShaderModule m = bt_shader(&bt, "v", "@vertex fn vs() -> @builtin(position) vec4f { return vec4f(); }\n@fragment fn fs() {}\n");
    WGPUDepthStencilState ds = {.format = WGPUTextureFormat_Depth32Float, .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Always};
    uint64_t strides[] = {0, 16, 2048, 2052, 18};
    for (int i = 0; i < 5; i++) {
        WGPUVertexBufferLayout b = {.stepMode = WGPUVertexStepMode_Vertex, .arrayStride = strides[i]};
        WGPURenderPipeline p = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){.vertex = {.module = m, .entryPoint = bt_sv("vs"), .bufferCount = 1, .buffers = &b}, .primitive = {.topology = WGPUPrimitiveTopology_TriangleList}, .depthStencil = &ds, .multisample = {.count = 1, .mask = ~0u}});
        printf("stride %d without attributes: %d\n", (int)strides[i], bt_errors() - n);
        wgpuRenderPipelineRelease(p);
        n = bt_errors();
    }
    WGPUBindGroupLayoutEntry one = {.visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_Uniform}}, two = one;
    two.texture = (WGPUTextureBindingLayout){.sampleType = WGPUTextureSampleType_Float, .viewDimension = WGPUTextureViewDimension_2D};
    wgpuBindGroupLayoutRelease(wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 1, .entries = &one}));
    printf("a buffer: %d\n", bt_errors() - n);
    n = bt_errors();
    wgpuBindGroupLayoutRelease(wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 1, .entries = &two}));
    printf("a buffer and a texture: %d\n", bt_errors() - n);
    n = bt_errors();
    WGPUTexture t = bt_texture(&bt, "t", 4, 4, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_CopyDst);
    static const struct { uint32_t w, h, row, rows; } C[] = {{4, 4, 0, 4}, {4, 4, 16, 0}, {4, 4, 16, 4}, {0, 0, 0, 0}};
    for (int i = 0; i < 4; i++) {
        wgpuQueueWriteTexture(bt.queue, &(WGPUTexelCopyTextureInfo){.texture = t, .aspect = WGPUTextureAspect_All}, (uint8_t[64]){0}, 64, &(WGPUTexelCopyBufferLayout){0, C[i].row, C[i].rows}, &(WGPUExtent3D){C[i].w, C[i].h, 1});
        printf("%ux%u texels, %u bytes per row, %u rows: %d\n", C[i].w, C[i].h, C[i].row, C[i].rows, bt_errors() - n);
        n = bt_errors();
    }
    return 0;
}
