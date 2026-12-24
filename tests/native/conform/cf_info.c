/* What the library says about itself: adapter, limits, features. */
#include "cf.h"

static void adapter_info(const char *at, WGPUAdapter a) {
    WGPUAdapterInfo i = {0};
    WGPUStatus s = wgpuAdapterGetInfo(a, &i);
    char sub[60];
#define SAY(NAME, ...) do { snprintf(sub, sizeof sub, "%s%s", at, NAME); cf_out(sub, __VA_ARGS__); } while (0)
    SAY("status", "%d", (int)s);
    SAY("vendor", "'%.*s' %u", (int)i.vendor.length, i.vendor.data ? i.vendor.data : "", i.vendorID);
    SAY("architecture", "'%.*s'", (int)i.architecture.length, i.architecture.data ? i.architecture.data : "");
    SAY("device", "'%.*s' %u", (int)i.device.length, i.device.data ? i.device.data : "", i.deviceID);
    SAY("description", "'%.*s'", (int)i.description.length, i.description.data ? i.description.data : "");
    SAY("backend", "%d", (int)i.backendType);
    SAY("type", "%d", (int)i.adapterType);
    SAY("subgroups", "%u to %u", i.subgroupMinSize, i.subgroupMaxSize);
    wgpuAdapterInfoFreeMembers(i);
}
static void info(uint32_t n) { (void)n; adapter_info("", g.adapter); }

#define LIMITS(X) X(maxTextureDimension1D) X(maxTextureDimension2D) X(maxTextureDimension3D) X(maxTextureArrayLayers) X(maxBindGroups) X(maxBindGroupsPlusVertexBuffers) X(maxBindingsPerBindGroup) \
    X(maxDynamicUniformBuffersPerPipelineLayout) X(maxDynamicStorageBuffersPerPipelineLayout) X(maxSampledTexturesPerShaderStage) X(maxSamplersPerShaderStage) X(maxStorageBuffersPerShaderStage) \
    X(maxStorageTexturesPerShaderStage) X(maxUniformBuffersPerShaderStage) X(maxUniformBufferBindingSize) X(maxStorageBufferBindingSize) X(minUniformBufferOffsetAlignment) X(minStorageBufferOffsetAlignment) \
    X(maxVertexBuffers) X(maxBufferSize) X(maxVertexAttributes) X(maxVertexBufferArrayStride) X(maxInterStageShaderVariables) X(maxColorAttachments) X(maxColorAttachmentBytesPerSample) \
    X(maxComputeWorkgroupStorageSize) X(maxComputeInvocationsPerWorkgroup) X(maxComputeWorkgroupSizeX) X(maxComputeWorkgroupSizeY) X(maxComputeWorkgroupSizeZ) X(maxComputeWorkgroupsPerDimension) X(maxImmediateSize)
#define NATIVE(X) X(maxNonSamplerBindings) X(maxBindingArrayElementsPerShaderStage) X(maxBindingArraySamplerElementsPerShaderStage) X(maxMultiviewViewCount)
static void limits(uint32_t n) {
    static const char *const NAME[] = {"adapter", "device-all", "device-default"};
    cf_name("limits/%s", NAME[n]);
    WGPUNativeLimits nl = WGPU_NATIVE_LIMITS_INIT;
    WGPULimits l = {.nextInChain = &nl.chain};
    WGPUDevice d = n == 2 ? cf_open_device(false) : NULL;
    WGPUStatus s = n == 0 ? wgpuAdapterGetLimits(g.adapter, &l) : wgpuDeviceGetLimits(d ? d : g.device, &l);
    cf_out("status", "%d", (int)s);
#define SHOW(F) cf_out(#F, "%llu", (unsigned long long)l.F);
    LIMITS(SHOW)
#undef SHOW
#define SHOW(F) cf_out(#F, "%llu", (unsigned long long)nl.F);
    NATIVE(SHOW)
    if (d) wgpuDeviceRelease(d);
}
/* Asking for a limit gives that limit, or at least the default. */
static void limits_asked(uint32_t n) {
    static const char *const NAME[] = {"one-raised", "one-below-default", "all-undefined"};
    cf_name("limits-asked/%s", NAME[n]);
    WGPULimits l = WGPU_LIMITS_INIT, got = {0};
    if (n == 0) l.maxBindGroups = 5;
    if (n == 1) l.maxTextureDimension2D = 1000;
    WGPUDevice d = NULL;
    extern void cf_request(const WGPUDeviceDescriptor *, WGPUDevice *);
    cf_request(&(WGPUDeviceDescriptor){.requiredLimits = &l}, &d);
    if (!d) return;
    wgpuDeviceGetLimits(d, &got);
    cf_out(NULL, "groups %u, 2d %u, buffer %llu", got.maxBindGroups, got.maxTextureDimension2D, (unsigned long long)got.maxBufferSize);
    wgpuDeviceRelease(d);
}
static int by_value(const void *a, const void *b) { return *(const uint32_t *)a < *(const uint32_t *)b ? -1 : 1; }
static void features(uint32_t n) {
    static const char *const NAME[] = {"adapter", "device-all", "device-default"};
    cf_name("features/%s", NAME[n]);
    WGPUDevice d = n == 2 ? cf_open_device(false) : n == 1 ? g.device : NULL;
    WGPUSupportedFeatures f = {0};
    if (d) wgpuDeviceGetFeatures(d, &f); else wgpuAdapterGetFeatures(g.adapter, &f);
    uint32_t v[200], c = 0;
    bool agrees = true;
    for (size_t i = 0; i < f.featureCount && c < 200; i++) { v[c++] = (uint32_t)f.features[i]; agrees &= !!(d ? wgpuDeviceHasFeature(d, f.features[i]) : wgpuAdapterHasFeature(g.adapter, f.features[i])); }
    qsort(v, c, sizeof v[0], by_value);
    for (uint32_t i = 0; i < c; i++) { char sub[20]; snprintf(sub, sizeof sub, "%08x", v[i]); cf_out(sub, i && v[i] == v[i - 1] ? "listed twice" : "yes"); }
    cf_out("has-agrees", agrees ? "ok" : "WRONG");
    /* Asking about something that isn't a feature. */
    cf_out("unknown", "%d", d ? (int)wgpuDeviceHasFeature(d, (WGPUFeatureName)0x7000) : (int)wgpuAdapterHasFeature(g.adapter, (WGPUFeatureName)0x7000));
    wgpuSupportedFeaturesFreeMembers(f);
    if (n == 2) wgpuDeviceRelease(d);
}
static void enumerate(uint32_t n) {
    static const char *const NAME[] = {"no-options", "all", "metal", "primary", "vulkan", "gl"};
    static const WGPUInstanceBackend B[] = {0, 0, 1 << 2, (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5), 1 << 0, 1 << 1};
    cf_name("enumerate/%s", NAME[n]);
    WGPUInstanceEnumerateAdapterOptions o = {.backends = B[n]};
    size_t c = wgpuInstanceEnumerateAdapters(g.instance, n ? &o : NULL, NULL);
    WGPUAdapter a[8] = {0};
    if (c <= 8) c = wgpuInstanceEnumerateAdapters(g.instance, n ? &o : NULL, a);
    cf_out(NULL, "%zu adapters", c);
    if (n == 1 && c) adapter_info("first-", a[0]);
    for (size_t i = 0; i < c && i < 8; i++) if (a[i]) wgpuAdapterRelease(a[i]);
}
static void got(WGPURequestAdapterStatus s, WGPUAdapter a, WGPUStringView m, void *u1, void *u2) {
    (void)m; (void)u2;
    cf_out(u1, "status %d, %s", (int)s, a ? "an adapter" : "none");
    if (a) wgpuAdapterRelease(a);
}
static void request(uint32_t n) {
    static const struct { const char *name; WGPURequestAdapterOptions o; } C[] = {
        {"low-power", {.powerPreference = WGPUPowerPreference_LowPower}}, {"fallback", {.forceFallbackAdapter = true}}, {"metal", {.backendType = WGPUBackendType_Metal}}, {"vulkan", {.backendType = WGPUBackendType_Vulkan}},
        {"compatibility", {.featureLevel = WGPUFeatureLevel_Compatibility}}, {"core", {.featureLevel = WGPUFeatureLevel_Core}}, {"null-backend", {.backendType = WGPUBackendType_Null}}};
    cf_name("request/%s", n ? C[n - 1].name : "no-options");
    wgpuInstanceRequestAdapter(g.instance, n ? &C[n - 1].o : NULL, (WGPURequestAdapterCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous, .callback = got, .userdata1 = NULL});
    wgpuInstanceProcessEvents(g.instance);
}
static void instance_options(uint32_t n) {
    static const char *const NAME[] = {"metal", "vulkan", "flags"};
    cf_name("instance/%s", NAME[n]);
    WGPUInstanceExtras x = {.chain = {.sType = (WGPUSType)WGPUSType_InstanceExtras}, .backends = n == 1 ? WGPUInstanceBackend_Vulkan : WGPUInstanceBackend_Metal, .flags = n == 2 ? WGPUInstanceFlag_Validation | WGPUInstanceFlag_Debug : WGPUInstanceFlag_Default};
    WGPUInstance i = wgpuCreateInstance(&(WGPUInstanceDescriptor){.nextInChain = &x.chain});
    cf_out(NULL, "%s, %zu adapters", i ? "created" : "none", i ? wgpuInstanceEnumerateAdapters(i, NULL, NULL) : 0);
    if (i) wgpuInstanceRelease(i);
}
static void instance_limits(uint32_t n) {
    (void)n;
    WGPUInstanceLimits l = {.timedWaitAnyMaxCount = 77};
    WGPUStatus s = wgpuGetInstanceLimits(&l);
    cf_out(NULL, "status %d, waits %zu", (int)s, l.timedWaitAnyMaxCount);
}
static void version(uint32_t n) { (void)n; cf_out(NULL, "%08x", wgpuGetVersion()); }
static const CfCheck CHECKS[] = {{"adapter", info, 0}, {"limits", limits, 3}, {"limits-asked", limits_asked, 3}, {"features", features, 3}, {"enumerate", enumerate, 6}, {"request", request, 8}, {"instance", instance_options, 3}, {"instance-limits", instance_limits, 0}, {"version", version, 0}};
CF_GROUP(cf_info, CHECKS, false);
