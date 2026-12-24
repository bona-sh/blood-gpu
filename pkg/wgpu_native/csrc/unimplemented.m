/* Functions wgpu-native v29.0.1.1 exports but does not implement: calling one ends the program there,
 * and so it does here (its src/unimplemented.rs). */
#include "bgn_internal.h"

#define MISSING(ret, name, ...) ret name(__VA_ARGS__) { bgn_panic("not implemented: " #name); }
#define MISSING_LABEL(T, t) void wgpu##T##SetLabel(WGPU##T t, WGPUStringView label) { (void)t, (void)label; bgn_panic("not implemented: wgpu" #T "SetLabel"); }

#pragma clang diagnostic ignored "-Wunused-parameter"
MISSING_LABEL(BindGroup, o) MISSING_LABEL(BindGroupLayout, o) MISSING_LABEL(Buffer, o) MISSING_LABEL(CommandBuffer, o) MISSING_LABEL(CommandEncoder, o)
MISSING_LABEL(ComputePassEncoder, o) MISSING_LABEL(ComputePipeline, o) MISSING_LABEL(Device, o) MISSING_LABEL(ExternalTexture, o) MISSING_LABEL(PipelineLayout, o)
MISSING_LABEL(QuerySet, o) MISSING_LABEL(Queue, o) MISSING_LABEL(RenderBundle, o) MISSING_LABEL(RenderBundleEncoder, o) MISSING_LABEL(RenderPassEncoder, o)
MISSING_LABEL(RenderPipeline, o) MISSING_LABEL(Sampler, o) MISSING_LABEL(ShaderModule, o) MISSING_LABEL(Surface, o) MISSING_LABEL(Texture, o) MISSING_LABEL(TextureView, o)

MISSING(WGPUProc, wgpuGetProcAddress, WGPUStringView name)
MISSING(void, wgpuGetInstanceFeatures, WGPUSupportedInstanceFeatures *f)
MISSING(WGPUBool, wgpuHasInstanceFeature, WGPUInstanceFeatureName f)
MISSING(void, wgpuSupportedInstanceFeaturesFreeMembers, WGPUSupportedInstanceFeatures f)
MISSING(WGPUWaitStatus, wgpuInstanceWaitAny, WGPUInstance i, size_t n, WGPUFutureWaitInfo *f, uint64_t timeout)
MISSING(void, wgpuInstanceGetWGSLLanguageFeatures, WGPUInstance i, WGPUSupportedWGSLLanguageFeatures *f)
MISSING(WGPUBool, wgpuInstanceHasWGSLLanguageFeature, WGPUInstance i, WGPUWGSLLanguageFeatureName f)
MISSING(void, wgpuSupportedWGSLLanguageFeaturesFreeMembers, WGPUSupportedWGSLLanguageFeatures f)
MISSING(WGPUBufferMapState, wgpuBufferGetMapState, WGPUBuffer b)
MISSING(WGPUStatus, wgpuBufferReadMappedRange, WGPUBuffer b, size_t offset, void *data, size_t size)
MISSING(WGPUStatus, wgpuBufferWriteMappedRange, WGPUBuffer b, size_t offset, void const *data, size_t size)
MISSING(WGPUFuture, wgpuDeviceCreateComputePipelineAsync, WGPUDevice d, WGPUComputePipelineDescriptor const *desc, WGPUCreateComputePipelineAsyncCallbackInfo cb)
MISSING(WGPUFuture, wgpuDeviceCreateRenderPipelineAsync, WGPUDevice d, WGPURenderPipelineDescriptor const *desc, WGPUCreateRenderPipelineAsyncCallbackInfo cb)
MISSING(WGPUStatus, wgpuDeviceGetAdapterInfo, WGPUDevice d, WGPUAdapterInfo *info)
MISSING(WGPUFuture, wgpuDeviceGetLostFuture, WGPUDevice d)
MISSING(WGPUFuture, wgpuShaderModuleGetCompilationInfo, WGPUShaderModule m, WGPUCompilationInfoCallbackInfo cb)
MISSING(void, wgpuExternalTextureAddRef, WGPUExternalTexture t)
MISSING(void, wgpuExternalTextureRelease, WGPUExternalTexture t)
MISSING(WGPUTextureViewDimension, wgpuTextureGetTextureBindingViewDimension, WGPUTexture t)
