/* A storage texture binding array requires TEXTURE_BINDING_ARRAY in addition to STORAGE_RESOURCE_BINDING_ARRAY. */
#include "../common/bt.h"

static void on_pop(WGPUPopErrorScopeStatus s, WGPUErrorType t, WGPUStringView m, void *u1, void *u2) {
    (void)s; (void)m; (void)u2;
    *(WGPUErrorType *)u1 = t;
}
static WGPUErrorType end_scope(WGPUInstance inst, WGPUDevice dev) {
    WGPUErrorType t = (WGPUErrorType)999;
    wgpuDevicePopErrorScope(dev, (WGPUPopErrorScopeCallbackInfo){
        .mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_pop, .userdata1 = &t});
    while ((int)t == 999) wgpuInstanceProcessEvents(inst);
    return t;
}
static void on_dev(WGPURequestDeviceStatus s, WGPUDevice d, WGPUStringView m, void *u1, void *u2) {
    (void)s; (void)m; (void)u2;
    *(WGPUDevice *)u1 = d;
}

int main(void) {
    Bt bt = bt_open();
    WGPUFeatureName feat = (WGPUFeatureName)WGPUNativeFeature_StorageResourceBindingArray;
    WGPUNativeLimits nlim = {.chain = {.sType = (WGPUSType)WGPUSType_NativeLimits},
        .maxNonSamplerBindings = 1000000, .maxBindingArrayElementsPerShaderStage = 8};
    WGPULimits dlim = WGPU_LIMITS_INIT;
    dlim.nextInChain = &nlim.chain;
    WGPUDevice d2 = NULL;
    wgpuAdapterRequestDevice(bt.adapter, &(WGPUDeviceDescriptor){
        .requiredFeatureCount = 1, .requiredFeatures = &feat, .requiredLimits = &dlim},
        (WGPURequestDeviceCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_dev, .userdata1 = &d2});
    while (!d2) wgpuInstanceProcessEvents(bt.instance);

    wgpuDevicePushErrorScope(d2, WGPUErrorFilter_Validation);
    WGPUBindGroupLayoutEntryExtras ex = {.chain = {.sType = (WGPUSType)WGPUSType_BindGroupLayoutEntryExtras}, .count = 2};
    WGPUBindGroupLayoutEntry e = {.nextInChain = &ex.chain, .binding = 0, .visibility = WGPUShaderStage_Compute,
        .storageTexture = {.access = WGPUStorageTextureAccess_WriteOnly, .format = WGPUTextureFormat_RGBA8Unorm, .viewDimension = WGPUTextureViewDimension_2D}};
    WGPUBindGroupLayout bgl = wgpuDeviceCreateBindGroupLayout(d2, &(WGPUBindGroupLayoutDescriptor){.entryCount = 1, .entries = &e});
    wgpuBindGroupLayoutRelease(bgl);
    printf("storage_ba_without_tex_ba: err=%d\n", (int)end_scope(bt.instance, d2));

    wgpuDeviceRelease(d2);
    wgpuQueueRelease(bt.queue);
    wgpuDeviceRelease(bt.device);
    wgpuAdapterRelease(bt.adapter);
    wgpuInstanceRelease(bt.instance);
    return 0;
}
