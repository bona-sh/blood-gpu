/* A view made only for storage can still be sampled, as pygfx's compute helper does. WebGPU would refuse it, but
 * wgpu-native drops the storage bit of a view's usage and then takes the usages of the texture. */
#include "../common/bt.h"

int main(void) {
    Bt bt = bt_open();
    WGPUShaderModule m = bt_shader(&bt, "copy",
        "@group(0) @binding(0) var t: texture_2d<f32>;\n@group(0) @binding(1) var<storage, read_write> b: array<vec4f>;\n"
        "@compute @workgroup_size(1) fn cs() { b[0] = textureLoad(t, vec2u(1, 1), 0); }\n");
    WGPUComputePipeline p = bt_compute(&bt, "copy", m, "cs", NULL);
    WGPUTexture t = bt_texture(&bt, "texture", 2, 2, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_StorageBinding | WGPUTextureUsage_CopyDst);
    static const uint8_t texels[16] = {[12] = 255, 0, 51, 255};
    wgpuQueueWriteTexture(bt.queue, &(WGPUTexelCopyTextureInfo){.texture = t, .aspect = WGPUTextureAspect_All}, texels, sizeof texels, &(WGPUTexelCopyBufferLayout){.bytesPerRow = 8, .rowsPerImage = 2}, &(WGPUExtent3D){2, 2, 1});
    WGPUTextureViewDescriptor d = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
    d.usage = WGPUTextureUsage_StorageBinding;
    WGPUTextureView v = wgpuTextureCreateView(t, &d);
    WGPUBuffer b = bt_buffer(&bt, "result", 16, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, NULL);
    WGPUBindGroupLayout l = wgpuComputePipelineGetBindGroupLayout(p, 0);
    WGPUBindGroup g = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = l, .entryCount = 2, .entries = (WGPUBindGroupEntry[]){{.binding = 0, .textureView = v}, {.binding = 1, .buffer = b, .size = 16}}});
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    WGPUComputePassEncoder c = wgpuCommandEncoderBeginComputePass(e, NULL);
    wgpuComputePassEncoderSetPipeline(c, p);
    wgpuComputePassEncoderSetBindGroup(c, 0, g, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(c, 1, 1, 1);
    wgpuComputePassEncoderEnd(c);
    wgpuComputePassEncoderRelease(c);
    bt_submit(&bt, e);
    float *f = bt_read_buffer(&bt, b, 0, 16);
    printf("texel: %.3f %.3f %.3f %.3f, %d errors\n", f[0], f[1], f[2], f[3], bt_errors());
    free(f);
    return bt_errors();
}
