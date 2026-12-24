/* Sampling an unfilterable float texture with a filtering sampler must still be rejected even when another binding
 * in the same shader uses a non-filtering sampler. */
#include "../common/bt.h"

static void on_pop(WGPUPopErrorScopeStatus s, WGPUErrorType t, WGPUStringView m, void *u1, void *u2) {
    (void)s; (void)m; (void)u2;
    *(WGPUErrorType *)u1 = t;
}
static WGPUErrorType end_scope(Bt *bt) {
    WGPUErrorType t = (WGPUErrorType)999;
    wgpuDevicePopErrorScope(bt->device, (WGPUPopErrorScopeCallbackInfo){
        .mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_pop, .userdata1 = &t});
    while ((int)t == 999) wgpuInstanceProcessEvents(bt->instance);
    return t;
}

int main(void) {
    Bt bt = bt_open();
    WGPUShaderModule m = bt_shader(&bt, "mix",
        "@group(0) @binding(0) var s_filt: sampler;\n"
        "@group(0) @binding(1) var s_nonfilt: sampler;\n"
        "@group(0) @binding(2) var t_unfilt: texture_2d<f32>;\n"
        "@group(0) @binding(3) var t_filt: texture_2d<f32>;\n"
        "@group(0) @binding(4) var<storage, read_write> o: vec4f;\n"
        "@compute @workgroup_size(1) fn cs() {\n"
        "  o = textureSampleLevel(t_unfilt, s_filt, vec2f(0.5), 0.0) + textureSampleLevel(t_filt, s_nonfilt, vec2f(0.5), 0.0);\n"
        "}\n");
    WGPUBindGroupLayoutEntry e[5] = {
        {.binding = 0, .visibility = WGPUShaderStage_Compute, .sampler = {.type = WGPUSamplerBindingType_Filtering}},
        {.binding = 1, .visibility = WGPUShaderStage_Compute, .sampler = {.type = WGPUSamplerBindingType_NonFiltering}},
        {.binding = 2, .visibility = WGPUShaderStage_Compute, .texture = {.sampleType = WGPUTextureSampleType_UnfilterableFloat, .viewDimension = WGPUTextureViewDimension_2D}},
        {.binding = 3, .visibility = WGPUShaderStage_Compute, .texture = {.sampleType = WGPUTextureSampleType_Float, .viewDimension = WGPUTextureViewDimension_2D}},
        {.binding = 4, .visibility = WGPUShaderStage_Compute, .buffer = {.type = WGPUBufferBindingType_Storage}},
    };
    WGPUBindGroupLayout bgl = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 5, .entries = e});
    WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = 1, .bindGroupLayouts = &bgl});

    wgpuDevicePushErrorScope(bt.device, WGPUErrorFilter_Validation);
    WGPUComputePipeline p = wgpuDeviceCreateComputePipeline(bt.device, &(WGPUComputePipelineDescriptor){
        .layout = pl, .compute = {.module = m, .entryPoint = bt_sv("cs")}});
    wgpuComputePipelineRelease(p);
    printf("mixed_samplers_unfilt_with_filt: err=%d\n", (int)end_scope(&bt));

    wgpuPipelineLayoutRelease(pl);
    wgpuBindGroupLayoutRelease(bgl);
    wgpuShaderModuleRelease(m);
    wgpuQueueRelease(bt.queue);
    wgpuDeviceRelease(bt.device);
    wgpuAdapterRelease(bt.adapter);
    wgpuInstanceRelease(bt.instance);
    return 0;
}
