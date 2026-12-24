/* wgpuDeviceCreateRenderPipeline accepts sampleCount = 2 without
 * WGPUNativeFeature_TextureAdapterSpecificFormatFeatures enabled (pipeline.m:754 checks
 * Metal support directly, unlike resource.m:226 which restricts textures to 1 or 4). */
#include "../common/bt.h"

static void on_adapter(WGPURequestAdapterStatus s, WGPUAdapter a, WGPUStringView m, void *u1, void *u2) {
    (void)s; (void)m; (void)u2; *(WGPUAdapter *)u1 = a;
}
static void on_device(WGPURequestDeviceStatus s, WGPUDevice d, WGPUStringView m, void *u1, void *u2) {
    (void)s; (void)m; (void)u2; *(WGPUDevice *)u1 = d;
}
static void on_err(WGPUDevice const *d, WGPUErrorType t, WGPUStringView m, void *u1, void *u2) {
    (void)d; (void)u1; (void)u2;
    fprintf(stderr, "err %d: %.*s\n", (int)t, (int)m.length, m.data);
}
static void on_pop(WGPUPopErrorScopeStatus s, WGPUErrorType t, WGPUStringView m, void *u1, void *u2) {
    (void)s; (void)m; (void)u2; *(WGPUErrorType *)u1 = t;
}

static const char *WGSL =
    "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(0, 0, 0, 1); }\n"
    "@fragment fn fs() -> @location(0) vec4f { return vec4f(1, 0, 0, 1); }\n";

int main(void) {
    WGPUInstance inst = wgpuCreateInstance(NULL);
    WGPUAdapter ad = NULL;
    wgpuInstanceRequestAdapter(inst, NULL, (WGPURequestAdapterCallbackInfo){
        .mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_adapter, .userdata1 = &ad});
    while (!ad) wgpuInstanceProcessEvents(inst);

    WGPUDevice dev = NULL;
    wgpuAdapterRequestDevice(ad, &(WGPUDeviceDescriptor){
        .uncapturedErrorCallbackInfo = {.callback = on_err}}, (WGPURequestDeviceCallbackInfo){
        .mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_device, .userdata1 = &dev});
    while (!dev) wgpuInstanceProcessEvents(inst);

    WGPUShaderSourceWGSL src = {.chain = {.sType = WGPUSType_ShaderSourceWGSL}, .code = bt_sv(WGSL)};
    WGPUShaderModule m = wgpuDeviceCreateShaderModule(dev, &(WGPUShaderModuleDescriptor){.nextInChain = &src.chain});
    WGPUColorTargetState ct = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState fs = {.module = m, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &ct};

    wgpuDevicePushErrorScope(dev, WGPUErrorFilter_Validation);
    WGPURenderPipeline p = wgpuDeviceCreateRenderPipeline(dev, &(WGPURenderPipelineDescriptor){
        .vertex = {.module = m, .entryPoint = bt_sv("vs")},
        .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
        .multisample = {.count = 2, .mask = ~0u}, .fragment = &fs});
    WGPUErrorType err = (WGPUErrorType)999;
    wgpuDevicePopErrorScope(dev, (WGPUPopErrorScopeCallbackInfo){
        .mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_pop, .userdata1 = &err});
    while ((int)err == 999) wgpuInstanceProcessEvents(inst);
    printf("msaa_2_pipeline: err=%d\n", (int)err);

    wgpuRenderPipelineRelease(p);
    wgpuShaderModuleRelease(m);
    wgpuDeviceRelease(dev);
    wgpuAdapterRelease(ad);
    wgpuInstanceRelease(inst);
    return 0;
}
