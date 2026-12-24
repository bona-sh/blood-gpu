/* Encoding ResolveQuerySet before encoding the pass that writes timestamps, then submitting the write pass first,
 * must resolve the written timestamps rather than zeroing them based on encode-time state. */
#include "../common/bt.h"

int main(void) {
    Bt bt = bt_open();
    if (!bt.has_timestamps) {
        printf("no timestamps\n");
        return 0;
    }
    WGPUQuerySet qs = wgpuDeviceCreateQuerySet(bt.device, &(WGPUQuerySetDescriptor){
        .type = WGPUQueryType_Timestamp, .count = 2});
    WGPUBuffer res = bt_buffer(&bt, "res", 256, WGPUBufferUsage_QueryResolve | WGPUBufferUsage_CopySrc, NULL);

    WGPUCommandEncoder e_resolve = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    wgpuCommandEncoderResolveQuerySet(e_resolve, qs, 0, 2, res, 0);
    WGPUCommandBuffer cb_resolve = wgpuCommandEncoderFinish(e_resolve, NULL);
    wgpuCommandEncoderRelease(e_resolve);

    WGPUShaderModule sm = bt_shader(&bt, "nop", "@compute @workgroup_size(1) fn cs() {}");
    WGPUComputePipeline pipe = bt_compute(&bt, "nop", sm, "cs", NULL);
    WGPUCommandEncoder e_write = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
    WGPUPassTimestampWrites tw = {.querySet = qs, .beginningOfPassWriteIndex = 0, .endOfPassWriteIndex = 1};
    WGPUComputePassEncoder cp = wgpuCommandEncoderBeginComputePass(e_write, &(WGPUComputePassDescriptor){.timestampWrites = &tw});
    wgpuComputePassEncoderSetPipeline(cp, pipe);
    wgpuComputePassEncoderDispatchWorkgroups(cp, 1, 1, 1);
    wgpuComputePassEncoderEnd(cp);
    wgpuComputePassEncoderRelease(cp);
    WGPUCommandBuffer cb_write = wgpuCommandEncoderFinish(e_write, NULL);
    wgpuCommandEncoderRelease(e_write);

    WGPUCommandBuffer cbs[2] = {cb_write, cb_resolve};
    wgpuQueueSubmit(bt.queue, 2, cbs);
    bt_wait(&bt);

    uint64_t *ts = bt_read_buffer(&bt, res, 0, 16);
    printf("t0=%s t1=%s\n", ts[0] ? "nonzero" : "zero", ts[1] ? "nonzero" : "zero");
    free(ts);

    wgpuCommandBufferRelease(cb_write);
    wgpuCommandBufferRelease(cb_resolve);
    wgpuComputePipelineRelease(pipe);
    wgpuShaderModuleRelease(sm);
    wgpuBufferRelease(res);
    wgpuQuerySetRelease(qs);
    wgpuQueueRelease(bt.queue);
    wgpuDeviceRelease(bt.device);
    wgpuAdapterRelease(bt.adapter);
    wgpuInstanceRelease(bt.instance);
    return bt_errors();
}
