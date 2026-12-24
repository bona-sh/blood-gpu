/* wgpuDeviceCreateBindGroup falsely rejects binding the same buffer as both ReadOnlyStorage
 * and Storage in one bind group (even with disjoint stage visibility). WebGPU checks usage
 * conflicts per usage scope (pass/dispatch), not at bind group creation. */
#include "../common/bt.h"

static void on_pop(WGPUPopErrorScopeStatus s, WGPUErrorType t, WGPUStringView m, void *u1, void *u2) {
    (void)s; (void)m; (void)u2; *(WGPUErrorType *)u1 = t;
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
    WGPUBindGroupLayoutEntry ents[2] = {
        {.binding = 0, .visibility = WGPUShaderStage_Vertex, .buffer = {.type = WGPUBufferBindingType_ReadOnlyStorage}},
        {.binding = 1, .visibility = WGPUShaderStage_Fragment, .buffer = {.type = WGPUBufferBindingType_Storage}},
    };
    WGPUBindGroupLayout bgl = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){
        .entryCount = 2, .entries = ents});
    WGPUBuffer b = bt_buffer(&bt, "b", 64, WGPUBufferUsage_Storage, NULL);
    WGPUBindGroupEntry gents[2] = {
        {.binding = 0, .buffer = b, .offset = 0, .size = 32},
        {.binding = 1, .buffer = b, .offset = 0, .size = 32},
    };
    wgpuDevicePushErrorScope(bt.device, WGPUErrorFilter_Validation);
    WGPUBindGroup bg = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){
        .layout = bgl, .entryCount = 2, .entries = gents});
    printf("bg_diff_stage_conflict: err=%d\n", (int)end_scope(&bt));

    wgpuBindGroupRelease(bg);
    wgpuBufferRelease(b);
    wgpuBindGroupLayoutRelease(bgl);
    wgpuQueueRelease(bt.queue);
    wgpuDeviceRelease(bt.device);
    wgpuAdapterRelease(bt.adapter);
    wgpuInstanceRelease(bt.instance);
    return 0;
}
