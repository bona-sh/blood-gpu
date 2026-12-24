/* Real C11 consumer test & benchmark harness compiled with clang -O3 against
   Blood's emitted webgpu_blood.h and linked to libwgpu_blood.dylib. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "webgpu.h"

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

int main(void) {
    assert(blood_thread_enter() == 0);

    /* 1. Version & full 118 texture format + 46 vertex format C ABI checks */
    assert(wgpuVersion() == 31);
    assert(wgpuFormatGetCount() == 118);
    assert(wgpuVertexFormatGetCount() == 46);
    assert(wgpuFormatGetBlockCopySize(21) == 4);   /* Rgba8Unorm */
    assert(wgpuFormatIsSrgb(22) == 1);             /* Rgba8UnormSrgb */
    assert(wgpuFormatIsCompressed(52) == 1);       /* Bc1RgbaUnorm */
    assert(wgpuFormatGetBlockWidth(52) == 4);
    assert(wgpuFormatGetBlockHeight(52) == 4);
    assert(wgpuFormatGetBlockWidth(115) == 12);    /* Astc12x12Unorm */
    assert(wgpuFormatGetBlockHeight(115) == 12);
    assert(wgpuVertexFormatGetSize(30) == 16);     /* Float32x4 */
    assert(wgpuVertexFormatGetSize(42) == 32);     /* Float64x4 */

    /* 2. Instance -> Adapter -> Device -> Queue lifecycle */
    uint64_t inst = wgpuCreateInstance(0, 0);
    assert(inst != 0);
    assert(wgpuInstanceHasWgslLanguageFeature(inst, 0) == 1);
    assert(wgpuInstanceProcessEvents(inst) == 1);
    assert(wgpuInstanceWaitAny(inst, 0) == 1);

    uint64_t adapter = wgpuInstanceRequestAdapter(inst, 2, 0);
    assert(adapter != 0);
    wgpu_api_WgpuAdapterInfoC ainfo = wgpuAdapterGetInfo(adapter);
    assert(ainfo.backend_type == 2); /* Metal */
    wgpu_api_WgpuLimitsSummaryC alim = wgpuAdapterGetLimits(adapter);
    assert(alim.max_bind_groups == 4);
    assert(alim.max_buffer_size == 268435456ULL);

    uint64_t dev = wgpuAdapterRequestDevice(adapter, 0);
    assert(dev != 0);
    wgpu_api_WgpuLimitsSummaryC dlim = wgpuDeviceGetLimits(dev);
    assert(dlim.max_texture_dimension_2d == 8192);
    assert(wgpuDevicePoll(dev, 1) == 1);

    uint64_t queue = wgpuDeviceGetQueue(dev);
    assert(queue != 0);

    /* 3. ErrorScope capture on invalid buffer creation */
    assert(wgpuDevicePushErrorScope(dev, 0) == 0);
    wgpu_api_WgpuBufferDescriptorC bad_bd = { .size = 64, .usage = 0, .mapped_at_creation = 0 };
    assert(wgpuDeviceCreateBuffer(dev, &bad_bd) == 0);
    assert(wgpuDevicePopErrorScope(dev) == 1); /* ERR_VALIDATION */

    /* 4. Buffer write -> copy -> map -> readback -> unmap */
    wgpu_api_WgpuBufferDescriptorC src_bd = { .size = 64, .usage = 4 | 8, .mapped_at_creation = 0 };
    wgpu_api_WgpuBufferDescriptorC dst_bd = { .size = 64, .usage = 8 | 1, .mapped_at_creation = 0 };
    uint64_t src = wgpuDeviceCreateBuffer(dev, &src_bd);
    uint64_t dst = wgpuDeviceCreateBuffer(dev, &dst_bd);
    assert(src != 0 && dst != 0);
    assert(wgpuBufferGetSize(src) == 64);

    uint8_t payload[64];
    for (int i = 0; i < 64; i++) payload[i] = (uint8_t)(i * 3 + 7);
    assert(wgpuQueueWriteBuffer(queue, src, 0, payload, 64) == 0);

    /* 5. Texture, TextureView, Sampler, QuerySet, Shader, Pipelines, RenderBundle */
    wgpu_api_WgpuTextureDescriptorC td = {
        .width = 256, .height = 256, .depth_or_array_layers = 1,
        .mip_level_count = 4, .sample_count = 1, .dimension = 2, .format = 21, .usage = 16 | 4 | 2
    };
    uint64_t tex = wgpuDeviceCreateTexture(dev, &td);
    assert(tex != 0);
    assert(wgpuTextureGetWidth(tex) == 256);
    assert(wgpuTextureGetHeight(tex) == 256);
    assert(wgpuTextureGetMipLevelCount(tex) == 4);
    assert(wgpuTextureGetFormat(tex) == 21);
    uint64_t view = wgpuTextureCreateView(tex);
    assert(view != 0);

    wgpu_api_WgpuSamplerDescriptorC sd = {
        .address_mode_u = 0, .address_mode_v = 0, .address_mode_w = 0,
        .mag_filter = 1, .min_filter = 1, .mipmap_filter = 1,
        .lod_min_clamp = 0.0f, .lod_max_clamp = 32.0f, .compare = 0, .max_anisotropy = 4, ._pad = 0
    };
    uint64_t sampler = wgpuDeviceCreateSamplerEx(dev, &sd);
    assert(sampler != 0);

    uint64_t qs = wgpuDeviceCreateQuerySet(dev, 1, 8);
    assert(qs != 0 && wgpuQuerySetGetCount(qs) == 8);

    const char *wgsl = "@compute @workgroup_size(64) fn main() {}";
    uint64_t sm = wgpuDeviceCreateShaderModule(dev, (const uint8_t *)wgsl, strlen(wgsl));
    assert(sm != 0);
    uint64_t bgl = wgpuDeviceCreateBindGroupLayout(dev, 0, 4, 1, 0);
    assert(bgl != 0);
    uint64_t pl = wgpuDeviceCreatePipelineLayout(dev, bgl);
    assert(pl != 0);
    uint64_t cp = wgpuDeviceCreateComputePipeline(dev, pl, sm, (const uint8_t *)"main", 4);
    assert(cp != 0);
    const char *draw_wgsl =
        "@vertex fn vs_main(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {\n"
        "    return vec4<f32>(f32(i), 0.0, 0.0, 1.0);\n"
        "}\n"
        "@fragment fn fs_main() -> @location(0) vec4<f32> { return vec4<f32>(1.0); }\n";
    uint64_t draw_sm = wgpuDeviceCreateShaderModule(dev, (const uint8_t *)draw_wgsl, strlen(draw_wgsl));
    assert(draw_sm != 0);
    uint64_t rp_pipe = wgpuDeviceCreateRenderPipeline(dev, pl, draw_sm, draw_sm, 21);
    assert(rp_pipe != 0);

    /* Bad input is refused when the object is created. */
    const char *bad_wgsl = "this is not a shader";
    assert(wgpuDeviceCreateShaderModule(dev, (const uint8_t *)bad_wgsl, strlen(bad_wgsl)) == 0);
    assert(wgpuDeviceCreateRenderPipeline(dev, pl, sm, sm, 21) == 0);          /* compute-only module */
    assert(wgpuDeviceCreateRenderPipeline(dev, pl, draw_sm, draw_sm, 999) == 0); /* no such format */
    assert(wgpuDeviceCreateComputePipeline(dev, pl, draw_sm, (const uint8_t *)"vs_main", 7) == 0);
    assert(wgpuDeviceCreateComputePipeline(dev, pl, 0xdeadbeef, (const uint8_t *)"main", 4) == 0);
    assert(wgpuDeviceCreateComputePipeline(dev, 0xdeadbeef, sm, (const uint8_t *)"main", 4) == 0);
    assert(wgpuDeviceCreatePipelineLayout(dev, 0xdeadbeef) == 0);

    /* Every creatable format keeps its id. Formats 49 to 117 can be queried, not created. */
    /* The 16-bit normalized formats and Depth32FloatStencil8 need features this device lacks. */
    for (uint32_t f = 0; f < 49; f++) {
        int needs_feature = f == 6 || f == 7 || f == 18 || f == 19 || f == 37 || f == 38 || f == 48;
        wgpu_api_WgpuTextureDescriptorC ftd = td;
        ftd.mip_level_count = 1;
        ftd.format = f;
        ftd.usage = 4;
        uint64_t ft = wgpuDeviceCreateTexture(dev, &ftd);
        assert(needs_feature ? ft == 0 : ft != 0 && wgpuTextureGetFormat(ft) == f);
    }
    wgpu_api_WgpuTextureDescriptorC bad_td = td;
    bad_td.format = 52;
    assert(wgpuDeviceCreateTexture(dev, &bad_td) == 0);

    /* Bind groups: the buffer must exist, fit the range and have the usage. */
    wgpu_api_WgpuBufferDescriptorC storage_bd = { .size = 512, .usage = 128, .mapped_at_creation = 0 };
    uint64_t storage = wgpuDeviceCreateBuffer(dev, &storage_bd);
    assert(storage != 0);
    uint64_t bg = wgpuDeviceCreateBindGroup(dev, bgl, 0, storage, 256, 256);
    assert(bg != 0);
    assert(wgpuDeviceCreateBindGroup(dev, bgl, 0, storage, 256, 512) == 0);     /* past the end */
    assert(wgpuDeviceCreateBindGroup(dev, bgl, 0, storage, 4, 64) == 0);        /* misaligned */
    assert(wgpuDeviceCreateBindGroup(dev, bgl, 0, src, 0, 64) == 0);            /* no STORAGE usage */
    assert(wgpuDeviceCreateBindGroup(dev, bgl, 0, 0xdeadbeef, 0, 64) == 0);

    uint64_t rbe = wgpuDeviceCreateRenderBundleEncoder(dev, 21, 1);
    assert(rbe != 0);
    assert(wgpuRenderBundleEncoderSetPipeline(rbe, rp_pipe) == 0);
    assert(wgpuRenderBundleEncoderDraw(rbe, 3, 1, 0, 0) == 0);
    uint64_t rb = wgpuRenderBundleEncoderFinish(rbe);
    assert(rb != 0);

    /* 6. CommandEncoder: copy + compute + render + bundle + timestamp + submit + readback */
    uint64_t enc = wgpuDeviceCreateCommandEncoder(dev);
    assert(enc != 0);
    assert(wgpuCommandEncoderCopyBufferToBuffer(enc, src, 0, dst, 0, 64) == 0);
    assert(wgpuCommandEncoderWriteTimestamp(enc, qs, 0) == 0);
    assert(wgpuCommandEncoderPushDebugGroup(enc) == 0);
    assert(wgpuCommandEncoderInsertDebugMarker(enc) == 0);
    assert(wgpuCommandEncoderPopDebugGroup(enc) == 0);

    uint64_t cpass = wgpuCommandEncoderBeginComputePass(enc);
    assert(cpass != 0);
    assert(wgpuComputePassEncoderSetPipeline(cpass, 0xdeadbeef) == 7);
    assert(wgpuComputePassEncoderSetPipeline(cpass, rp_pipe) == 7);
    assert(wgpuComputePassEncoderSetPipeline(cpass, cp) == 0);
    assert(wgpuComputePassEncoderSetBindGroup(cpass, 0, bg) == 0);
    assert(wgpuComputePassEncoderSetBindGroup(cpass, 0, 0xdeadbeef) == 7);
    assert(wgpuComputePassEncoderDispatchWorkgroups(cpass, 64, 1, 1) == 0);
    assert(wgpuComputePassEncoderEnd(cpass, enc) == 0);

    assert(wgpuCommandEncoderBeginRenderPass(enc, 0xdeadbeef) == 0);
    uint64_t rpass = wgpuCommandEncoderBeginRenderPass(enc, view);
    assert(rpass != 0);
    assert(wgpuRenderPassEncoderSetPipeline(rpass, rp_pipe) == 0);
    assert(wgpuRenderPassEncoderSetViewport(rpass, 0.0f, 0.0f, 256.0f, 256.0f, 0.0f, 1.0f) == 0);
    assert(wgpuRenderPassEncoderSetScissorRect(rpass, 0, 0, 256, 256) == 0);
    assert(wgpuRenderPassEncoderSetStencilReference(rpass, 1) == 0);
    assert(wgpuRenderPassEncoderDraw(rpass, 3, 1, 0, 0) == 0);
    assert(wgpuRenderPassEncoderExecuteBundle(rpass, rb) == 0);
    assert(wgpuRenderPassEncoderExecuteBundle(rpass, 0xdeadbeef) == 7);
    assert(wgpuRenderPassEncoderSetPipeline(rpass, 0xdeadbeef) == 7);
    assert(wgpuRenderPassEncoderSetVertexBuffer(rpass, 0, src, 0) == 1);        /* no VERTEX usage */
    assert(wgpuRenderPassEncoderSetBlendConstant(rpass, 0.1, 0.2, 0.3, 0.4) == 0);
    /* A draw packet holds counts below 2^24. */
    assert(wgpuRenderPassEncoderDraw(rpass, 1u << 24, 1, 0, 0) == 1);
    assert(wgpuRenderPassEncoderDrawBatch(rpass, 2, 1u << 24, 1) == 1);
    const uint32_t big_multi[8] = { 3, 1, 0, 0, 1u << 24, 1, 0, 0 };
    assert(wgpuRenderPassEncoderDrawMulti(rpass, big_multi, 8) == 1);
    assert(wgpuRenderPassEncoderEnd(rpass, enc) == 0);

    uint64_t cb = wgpuCommandEncoderFinish(enc);
    assert(cb != 0);
    assert(wgpuCommandBufferGetDrawCount(cb) == 2);
    assert(wgpuCommandBufferGetDispatchCount(cb) == 1);
    assert(wgpuQueueSubmit(queue, cb) == 1);
    assert(wgpuQueueOnSubmittedWorkDone(queue) == 1);

    assert(wgpuBufferMapAsync(dst, 1) == 0);
    uint8_t out_bytes[64] = {0};
    assert(wgpuBufferReadMappedRange(dst, 0, out_bytes, 64) == 0);
    for (int i = 0; i < 64; i++) assert(out_bytes[i] == payload[i]);
    assert(wgpuBufferUnmap(dst) == 0);

    /* 7. Surface configure & present */
    uint64_t surf = wgpuInstanceCreateSurface(inst);
    assert(surf != 0);
    wgpu_api_WgpuSurfaceConfigC sc = { .width = 1280, .height = 720, .format = 27, .usage = 16, .present_mode = 1 };
    assert(wgpuSurfaceConfigure(surf, dev, &sc) == 0);
    assert(wgpuSurfacePresent(surf) == 0);
    assert(wgpuSurfaceUnconfigure(surf) == 0);

    /* Negative safety checks on fast-path handle validation */
    assert(wgpuRenderPassEncoderDraw(0, 3, 1, 0, 0) == 7); /* ERR_INVALID_HANDLE */
    assert(wgpuRenderPassEncoderDraw(rpass, 3, 1, 0, 0) == 1); /* already ended -> ERR_VALIDATION */

    /* ========================================================================
       8. Real C-to-Blood FFI Benchmarks (compiled clang -O3 calling libwgpu_webgpu.dylib)
       ======================================================================== */
    const uint64_t draw_count = 200000ULL;

    /* Warm up dyld lazy stubs + L1/L2 slab pages (steady-state frame pool) */
    assert(wgpuFormatBatchLookup(49000ULL) > 0);
    {
        uint64_t we = wgpuDeviceCreateCommandEncoder(dev);
        uint64_t wp = wgpuCommandEncoderBeginRenderPass(we, view);
        wgpuRenderPassEncoderReserveDraws(wp, draw_count);
        wgpuRenderPassEncoderSetPipeline(wp, rp_pipe);
        for (uint64_t i = 0; i < draw_count; i++) wgpuRenderPassEncoderDraw(wp, 3, 1, 0, (uint32_t)(i & 65535));
        wgpuRenderPassEncoderEnd(wp, we);
        uint64_t wcb = wgpuCommandEncoderFinish(we);
        assert(wgpuCommandBufferGetDrawCount(wcb) == draw_count);
        assert(wgpuCommandBufferRelease(wcb) == 1);
        assert(wgpuRenderPassEncoderRelease(wp) == 1);
        assert(wgpuCommandEncoderRelease(we) == 1);
    }

    const uint64_t fmt_iters = 5000000ULL;
    uint64_t t0 = now_ns();
    uint64_t fmt_checksum = wgpuFormatBatchLookup(fmt_iters);
    uint64_t fmt_batch_ns = now_ns() - t0;
    assert(fmt_checksum == 34183660ULL);

    uint64_t bench_enc = wgpuDeviceCreateCommandEncoder(dev);
    uint64_t bench_rp = wgpuCommandEncoderBeginRenderPass(bench_enc, view);
    wgpuRenderPassEncoderReserveDraws(bench_rp, draw_count);
    wgpuRenderPassEncoderSetPipeline(bench_rp, rp_pipe);
    uint64_t t1 = now_ns();
    assert(wgpuRenderPassEncoderDrawBatch(bench_rp, draw_count, 3, 1) == 0);
    assert(wgpuRenderPassEncoderEnd(bench_rp, bench_enc) == 0);
    uint64_t bench_cb = wgpuCommandEncoderFinish(bench_enc);
    uint64_t draw_batch_ns = now_ns() - t1;
    assert(wgpuCommandBufferGetDrawCount(bench_cb) == draw_count);
    assert(wgpuCommandBufferRelease(bench_cb) == 1);
    assert(wgpuRenderPassEncoderRelease(bench_rp) == 1);
    assert(wgpuCommandEncoderRelease(bench_enc) == 1);

    /* Multi-draw C->Blood FFI (200k distinct draw structs passed across C ABI) */
    uint32_t *multi_args = (uint32_t *)malloc(draw_count * 4 * sizeof(uint32_t));
    assert(multi_args != NULL);
    for (uint64_t i = 0; i < draw_count; i++) {
        multi_args[i * 4 + 0] = 3;
        multi_args[i * 4 + 1] = 1;
        multi_args[i * 4 + 2] = 0;
        multi_args[i * 4 + 3] = (uint32_t)(i & 65535);
    }
    uint64_t bench_enc_m = wgpuDeviceCreateCommandEncoder(dev);
    uint64_t bench_rp_m = wgpuCommandEncoderBeginRenderPass(bench_enc_m, view);
    wgpuRenderPassEncoderReserveDraws(bench_rp_m, draw_count);
    wgpuRenderPassEncoderSetPipeline(bench_rp_m, rp_pipe);
    uint64_t t_m = now_ns();
    assert(wgpuRenderPassEncoderDrawMulti(bench_rp_m, multi_args, draw_count * 4) == 0);
    assert(wgpuRenderPassEncoderEnd(bench_rp_m, bench_enc_m) == 0);
    uint64_t bench_cb_m = wgpuCommandEncoderFinish(bench_enc_m);
    uint64_t draw_multi_ffi_ns = now_ns() - t_m;
    assert(wgpuCommandBufferGetDrawCount(bench_cb_m) == draw_count);
    assert(wgpuCommandBufferRelease(bench_cb_m) == 1);
    assert(wgpuRenderPassEncoderRelease(bench_rp_m) == 1);
    assert(wgpuCommandEncoderRelease(bench_enc_m) == 1);
    free(multi_args);

    /* Per-call C->Blood FFI draw loop (200k individual FFI boundary crossings!) */
    uint64_t bench_enc2 = wgpuDeviceCreateCommandEncoder(dev);
    uint64_t bench_rp2 = wgpuCommandEncoderBeginRenderPass(bench_enc2, view);
    wgpuRenderPassEncoderReserveDraws(bench_rp2, draw_count);
    wgpuRenderPassEncoderSetPipeline(bench_rp2, rp_pipe);
    uint64_t t2 = now_ns();
    for (uint64_t i = 0; i < draw_count; i++) {
        wgpuRenderPassEncoderDraw(bench_rp2, 3, 1, 0, (uint32_t)(i & 65535));
    }
    assert(wgpuRenderPassEncoderEnd(bench_rp2, bench_enc2) == 0);
    uint64_t bench_cb2 = wgpuCommandEncoderFinish(bench_enc2);
    uint64_t draw_ffi_per_call_ns = now_ns() - t2;
    assert(wgpuCommandBufferGetDrawCount(bench_cb2) == draw_count);
    assert(wgpuCommandBufferRelease(bench_cb2) == 1);
    assert(wgpuRenderPassEncoderRelease(bench_rp2) == 1);
    assert(wgpuCommandEncoderRelease(bench_enc2) == 1);

    /* Negative test: recycled slot MUST reject stale generation handle */
    assert(wgpuRenderPassEncoderDraw(bench_rp2, 3, 1, 0, 0) == 7); /* ERR_INVALID_HANDLE */

    /* Clean release of remaining handles */
    assert(wgpuSurfaceRelease(surf) == 1);
    assert(wgpuCommandBufferRelease(cb) == 1);
    assert(wgpuRenderPassEncoderRelease(rpass) == 1);
    assert(wgpuComputePassEncoderRelease(cpass) == 1);
    assert(wgpuCommandEncoderRelease(enc) == 1);
    assert(wgpuRenderBundleRelease(rb) == 1);
    assert(wgpuRenderBundleEncoderRelease(rbe) == 1);
    assert(wgpuRenderPipelineRelease(rp_pipe) == 1);
    assert(wgpuComputePipelineRelease(cp) == 1);
    assert(wgpuPipelineLayoutRelease(pl) == 1);
    assert(wgpuBindGroupLayoutRelease(bgl) == 1);
    assert(wgpuShaderModuleRelease(sm) == 1);
    assert(wgpuQuerySetRelease(qs) == 1);
    assert(wgpuSamplerRelease(sampler) == 1);
    assert(wgpuTextureViewRelease(view) == 1);
    assert(wgpuTextureRelease(tex) == 1);
    assert(wgpuBufferRelease(dst) == 1);
    assert(wgpuBufferRelease(src) == 1);
    assert(wgpuQueueRelease(queue) == 1);
    assert(wgpuDeviceRelease(dev) == 1);
    assert(wgpuAdapterRelease(adapter) == 1);
    assert(wgpuInstanceRelease(inst) == 1);

    blood_thread_leave();

    printf("{\"cabi_tests_passed\":true,\"exports_verified\":true,\"fmt_batch_iters\":%llu,\"fmt_batch_ns\":%llu,\"fmt_checksum\":%llu,\"draw_batch_count\":%llu,\"draw_batch_ns\":%llu,\"draw_multi_ffi_ns\":%llu,\"draw_ffi_per_call_ns\":%llu}\n",
           (unsigned long long)fmt_iters,
           (unsigned long long)fmt_batch_ns,
           (unsigned long long)fmt_checksum,
           (unsigned long long)draw_count,
           (unsigned long long)draw_batch_ns,
           (unsigned long long)draw_multi_ffi_ns,
           (unsigned long long)draw_ffi_per_call_ns);
    return 0;
}
