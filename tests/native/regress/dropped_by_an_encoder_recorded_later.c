/* Whether a texture reads as zero is decided by the order of the submits, not by the order of recording: an encoder that
 * was recorded while the texture still had contents may run after another one has dropped them. wgpu-native decides it
 * while recording. There such an encoder reads what was dropped, and what it stores is zeroed before the next use. */
#include "../common/bt.h"

enum { N = 8, SLOTS = 8, SLOT = 2048 };
static Bt bt;
static WGPUBuffer out;
static uint32_t used;
static const char *names[SLOTS];

static void pass(WGPUCommandEncoder e, WGPUTextureView v, WGPULoadOp load, WGPUStoreOp store, double red) {
    WGPURenderPassColorAttachment a = {.view = v, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = load, .storeOp = store, .clearValue = {red, 0, 0, 1}};
    WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &a});
    wgpuRenderPassEncoderEnd(p);
    wgpuRenderPassEncoderRelease(p);
}
static void copy_out(WGPUCommandEncoder e, const char *name, WGPUTexture t) {
    names[used] = name;
    wgpuCommandEncoderCopyTextureToBuffer(e, &(WGPUTexelCopyTextureInfo){.texture = t, .aspect = WGPUTextureAspect_All},
        &(WGPUTexelCopyBufferInfo){.buffer = out, .layout = {.offset = used++ * SLOT, .bytesPerRow = 256, .rowsPerImage = N}}, &(WGPUExtent3D){N, N, 1});
}
static WGPUCommandEncoder encoder(void) { return wgpuDeviceCreateCommandEncoder(bt.device, NULL); }
static WGPUCommandBuffer finish(WGPUCommandEncoder e) {
    WGPUCommandBuffer c = wgpuCommandEncoderFinish(e, NULL);
    wgpuCommandEncoderRelease(e);
    return c;
}

int main(void) {
    bt = bt_open();
    out = bt_buffer(&bt, "out", SLOTS * SLOT, WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst, NULL);
    WGPUTexture t = bt_texture(&bt, "t", N, N, 1, 1, 1, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopySrc);
    WGPUTextureView v = wgpuTextureCreateView(t, NULL);
    WGPUBuffer sums = bt_buffer(&bt, "sums", 16, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc, NULL);
    WGPUShaderModule m = bt_shader(&bt, "read", "@group(0) @binding(0) var t: texture_2d<f32>;\n@group(0) @binding(1) var<storage, read_write> o: vec4f;\n@compute @workgroup_size(1) fn main() { o = textureLoad(t, vec2i(3, 3), 0); }\n");
    WGPUComputePipeline read = bt_compute(&bt, "read", m, "main", NULL);
    WGPUBindGroupLayout l = wgpuComputePipelineGetBindGroupLayout(read, 0);
    WGPUBindGroup g = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = l, .entryCount = 2, .entries = (WGPUBindGroupEntry[]){{.binding = 0, .textureView = v}, {.binding = 1, .buffer = sums, .size = 16}}});

    WGPUCommandEncoder e = encoder();
    pass(e, v, WGPULoadOp_Clear, WGPUStoreOp_Store, 1);
    copy_out(e, "stored", t);
    bt_submit(&bt, e);

    /* Recorded while the texture has contents, run after another encoder dropped them. */
    WGPUCommandEncoder reader = encoder(), dropper = encoder();
    copy_out(reader, "copied by an encoder recorded before the drop", t);
    WGPUComputePassEncoder cp = wgpuCommandEncoderBeginComputePass(reader, NULL);
    wgpuComputePassEncoderSetPipeline(cp, read);
    wgpuComputePassEncoderSetBindGroup(cp, 0, g, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(cp, 1, 1, 1);
    wgpuComputePassEncoderEnd(cp);
    wgpuComputePassEncoderRelease(cp);
    pass(dropper, v, WGPULoadOp_Clear, WGPUStoreOp_Discard, 1);
    WGPUCommandBuffer after = finish(reader), first = finish(dropper);
    wgpuQueueSubmit(bt.queue, 2, (WGPUCommandBuffer[]){first, after});

    e = encoder();
    pass(e, v, WGPULoadOp_Clear, WGPUStoreOp_Store, 1);
    bt_submit(&bt, e);
    WGPUCommandEncoder loader = encoder();
    dropper = encoder();
    pass(loader, v, WGPULoadOp_Load, WGPUStoreOp_Store, 0);
    copy_out(loader, "loaded by an encoder recorded before the drop", t);
    pass(dropper, v, WGPULoadOp_Load, WGPUStoreOp_Discard, 0);
    after = finish(loader), first = finish(dropper);
    wgpuQueueSubmit(bt.queue, 1, &first);
    wgpuQueueSubmit(bt.queue, 1, &after);

    /* What the later one stores must stay. */
    e = encoder();
    pass(e, v, WGPULoadOp_Clear, WGPUStoreOp_Store, 1);
    bt_submit(&bt, e);
    WGPUCommandEncoder writer = encoder();
    dropper = encoder();
    pass(writer, v, WGPULoadOp_Clear, WGPUStoreOp_Store, 0.2);
    pass(dropper, v, WGPULoadOp_Load, WGPUStoreOp_Discard, 0);
    after = finish(writer), first = finish(dropper);
    wgpuQueueSubmit(bt.queue, 2, (WGPUCommandBuffer[]){first, after});
    e = encoder();
    copy_out(e, "stored by an encoder recorded before the drop", t);
    bt_submit(&bt, e);

    uint8_t *px = bt_read_buffer(&bt, out, 0, SLOTS * SLOT);
    for (uint32_t i = 0; i < used; i++) printf("%s: %u %u %u %u\n", names[i], px[i * SLOT], px[i * SLOT + 1], px[i * SLOT + 2], px[i * SLOT + 3]);
    float *f = bt_read_buffer(&bt, sums, 0, 16);
    printf("read by a compute pass recorded before the drop: %g %g %g %g\n", f[0], f[1], f[2], f[3]);
    printf("errors: %d\n", bt_errors());
    free(px); free(f);
    return 0;
}
