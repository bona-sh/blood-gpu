/* Standard webgpu.h umbrella header combining Blood's generated webgpu_blood_core.h
   with the lock-free fast-path command-encoding and packed format C ABI exports. */
#ifndef WEBGPU_BLOOD_UMBRELLA_H
#define WEBGPU_BLOOD_UMBRELLA_H

#include "webgpu_blood_core.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Fast-path lock-free RenderPass & ComputePass C ABI */
extern uint64_t wgpuCommandEncoderBeginRenderPass(uint64_t encoder, uint64_t color_view);
extern uint64_t wgpuCommandEncoderBeginComputePass(uint64_t encoder);

extern uint32_t wgpuRenderPassEncoderReserveDraws(uint64_t pass, uint64_t expected_draws);
extern uint32_t wgpuRenderPassEncoderSetPipeline(uint64_t pass, uint64_t pipeline);
extern uint32_t wgpuRenderPassEncoderSetBindGroup(uint64_t pass, uint32_t index, uint64_t group);
extern uint32_t wgpuRenderPassEncoderSetVertexBuffer(uint64_t pass, uint32_t slot, uint64_t buffer, uint64_t offset);
extern uint32_t wgpuRenderPassEncoderSetIndexBuffer(uint64_t pass, uint64_t buffer, uint32_t is_u32, uint64_t offset);
extern uint32_t wgpuRenderPassEncoderSetViewport(uint64_t pass, float x, float y, float width, float height, float min_depth, float max_depth);
extern uint32_t wgpuRenderPassEncoderSetScissorRect(uint64_t pass, uint32_t x, uint32_t y, uint32_t width, uint32_t height);
extern uint32_t wgpuRenderPassEncoderSetBlendConstant(uint64_t pass, double r, double g, double b, double a);
extern uint32_t wgpuRenderPassEncoderSetStencilReference(uint64_t pass, uint32_t reference);
extern uint32_t wgpuRenderPassEncoderDraw(uint64_t pass, uint32_t vertex_count, uint32_t instance_count, uint32_t first_vertex, uint32_t first_instance);
extern uint32_t wgpuRenderPassEncoderDrawIndexed(uint64_t pass, uint32_t index_count, uint32_t instance_count, uint32_t first_index, int32_t base_vertex, uint32_t first_instance);
extern uint32_t wgpuRenderPassEncoderDrawBatch(uint64_t pass, uint64_t draw_count, uint32_t vertex_count, uint32_t instance_count);
extern uint32_t wgpuRenderPassEncoderDrawMulti(uint64_t pass, const uint32_t *draw_args, size_t draw_args_len);
extern uint32_t wgpuRenderPassEncoderDrawIndirect(uint64_t pass, uint64_t indirect_buffer, uint64_t offset);
extern uint32_t wgpuRenderPassEncoderDrawIndexedIndirect(uint64_t pass, uint64_t indirect_buffer, uint64_t offset);
extern uint32_t wgpuRenderPassEncoderExecuteBundle(uint64_t pass, uint64_t bundle);
extern uint32_t wgpuRenderPassEncoderEnd(uint64_t pass, uint64_t encoder);
extern uint32_t wgpuRenderPassEncoderRelease(uint64_t pass);

extern uint32_t wgpuComputePassEncoderSetPipeline(uint64_t pass, uint64_t pipeline);
extern uint32_t wgpuComputePassEncoderSetBindGroup(uint64_t pass, uint32_t index, uint64_t group);
extern uint32_t wgpuComputePassEncoderDispatchWorkgroups(uint64_t pass, uint32_t x, uint32_t y, uint32_t z);
extern uint32_t wgpuComputePassEncoderDispatchWorkgroupsIndirect(uint64_t pass, uint64_t indirect_buffer, uint64_t offset);
extern uint32_t wgpuComputePassEncoderEnd(uint64_t pass, uint64_t encoder);
extern uint32_t wgpuComputePassEncoderRelease(uint64_t pass);

/* Fast-path O(1) packed format C ABI (118 TextureFormats + 46 VertexFormats) */
extern uint32_t wgpuFormatGetCount(void);
extern uint32_t wgpuVertexFormatGetCount(void);
extern uint64_t wgpuFormatGetPackedMeta(uint32_t format_id);
extern uint32_t wgpuFormatGetBlockCopySize(uint32_t format_id);
extern uint32_t wgpuFormatGetBlockWidth(uint32_t format_id);
extern uint32_t wgpuFormatGetBlockHeight(uint32_t format_id);
extern uint32_t wgpuFormatGetComponents(uint32_t format_id);
extern uint32_t wgpuFormatIsSrgb(uint32_t format_id);
extern uint32_t wgpuFormatIsCompressed(uint32_t format_id);
extern uint64_t wgpuVertexFormatGetSize(uint32_t vfmt_id);
extern uint64_t wgpuFormatBatchLookup(uint64_t iterations);

#ifdef __cplusplus
}
#endif

#endif /* WEBGPU_BLOOD_UMBRELLA_H */
