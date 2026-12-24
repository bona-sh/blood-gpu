/* Prints everything the adapter and a default device report. Diff the output of two libraries. */
#include "../common/bt.h"
static void limits(const char *who, const WGPULimits *l, const WGPUNativeLimits *n) {
#define P(f) printf("%s." #f "=%llu\n", who, (unsigned long long)l->f)
    P(maxTextureDimension1D); P(maxTextureDimension2D); P(maxTextureDimension3D); P(maxTextureArrayLayers);
    P(maxBindGroups); P(maxBindGroupsPlusVertexBuffers); P(maxBindingsPerBindGroup);
    P(maxDynamicUniformBuffersPerPipelineLayout); P(maxDynamicStorageBuffersPerPipelineLayout);
    P(maxSampledTexturesPerShaderStage); P(maxSamplersPerShaderStage); P(maxStorageBuffersPerShaderStage);
    P(maxStorageTexturesPerShaderStage); P(maxUniformBuffersPerShaderStage); P(maxUniformBufferBindingSize);
    P(maxStorageBufferBindingSize); P(minUniformBufferOffsetAlignment); P(minStorageBufferOffsetAlignment);
    P(maxVertexBuffers); P(maxBufferSize); P(maxVertexAttributes); P(maxVertexBufferArrayStride);
    P(maxInterStageShaderVariables); P(maxColorAttachments); P(maxColorAttachmentBytesPerSample);
    P(maxComputeWorkgroupStorageSize); P(maxComputeInvocationsPerWorkgroup); P(maxComputeWorkgroupSizeX);
    P(maxComputeWorkgroupSizeY); P(maxComputeWorkgroupSizeZ); P(maxComputeWorkgroupsPerDimension); P(maxImmediateSize);
#undef P
    printf("%s.native=%u %u %u %u\n", who, n->maxNonSamplerBindings, n->maxBindingArrayElementsPerShaderStage,
           n->maxBindingArraySamplerElementsPerShaderStage, n->maxMultiviewViewCount);
}
static void features(const char *who, WGPUSupportedFeatures f) {
    printf("%s.features=%zu:", who, f.featureCount);
    for (size_t i = 0; i < f.featureCount; i++) printf(" %x", f.features[i]);
    printf("\n");
}
static void on_adapter(WGPURequestAdapterStatus s, WGPUAdapter a, WGPUStringView m, void *u1, void *u2) { (void)s; (void)m; (void)u2; *(WGPUAdapter *)u1 = a; }
static void on_device(WGPURequestDeviceStatus s, WGPUDevice d, WGPUStringView m, void *u1, void *u2) { (void)s; (void)m; (void)u2; *(WGPUDevice *)u1 = d; }
int main(void) {
    WGPUInstance in = wgpuCreateInstance(NULL);
    WGPUInstanceLimits il = {0};
    printf("instance limits %d %zu\n", wgpuGetInstanceLimits(&il), il.timedWaitAnyMaxCount);
    printf("version %08x\n", wgpuGetVersion());
    printf("adapters %zu\n", wgpuInstanceEnumerateAdapters(in, NULL, NULL));
    WGPUAdapter ad = NULL;
    wgpuInstanceRequestAdapter(in, NULL, (WGPURequestAdapterCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_adapter, .userdata1 = &ad});
    wgpuInstanceProcessEvents(in);
    WGPUAdapterInfo info = {0};
    wgpuAdapterGetInfo(ad, &info);
    printf("info vendor=%.*s arch=%.*s device=%.*s desc=%.*s backend=%d type=%d vid=%u did=%u sg=%u..%u\n", (int)info.vendor.length, info.vendor.data ? info.vendor.data : "",
           (int)info.architecture.length, info.architecture.data ? info.architecture.data : "", (int)info.device.length, info.device.data, (int)info.description.length,
           info.description.data ? info.description.data : "", info.backendType, info.adapterType, info.vendorID, info.deviceID, info.subgroupMinSize, info.subgroupMaxSize);
    wgpuAdapterInfoFreeMembers(info);
    WGPUNativeLimits nl = {.chain = {.sType = (WGPUSType)WGPUSType_NativeLimits}};
    WGPULimits l = {.nextInChain = (void *)&nl};
    printf("get limits %d\n", wgpuAdapterGetLimits(ad, &l));
    limits("adapter", &l, &nl);
    WGPUSupportedFeatures f = {0};
    wgpuAdapterGetFeatures(ad, &f);
    features("adapter", f);
    wgpuSupportedFeaturesFreeMembers(f);
    WGPUDevice d = NULL;
    wgpuAdapterRequestDevice(ad, NULL, (WGPURequestDeviceCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_device, .userdata1 = &d});
    wgpuInstanceProcessEvents(in);
    memset(&l, 0, sizeof l);
    l.nextInChain = (void *)&nl;
    printf("get limits %d\n", wgpuDeviceGetLimits(d, &l));
    limits("device", &l, &nl);
    wgpuDeviceGetFeatures(d, &f);
    features("device", f);
    WGPUQueue q = wgpuDeviceGetQueue(d);
    printf("timestamp period %f\n", (double)wgpuQueueGetTimestampPeriod(q));
    wgpuQueueRelease(q);
    wgpuDeviceRelease(d);
    wgpuAdapterRelease(ad);
    wgpuInstanceRelease(in);
    return 0;
}
