/* Random bind group layouts and pipeline layouts, many of them just at a limit: single bindings and arrays of every kind,
 * with and without dynamic offsets, seen by any set of stages. Prints for each how many errors the group's layout raised, and
 * how many a pipeline layout of up to four accepted ones. SHOW=1 prints the errors too. */
#include "../common/bt.h"

enum { CASES = 700, POOL = 6 };
static int errors;
static void on_error(WGPUDevice const *d, WGPUErrorType t, WGPUStringView m, void *u1, void *u2) {
    (void)d; (void)u1; (void)u2;
    errors += t == WGPUErrorType_Validation ? 1 : 1000;
    if (getenv("SHOW")) fprintf(stderr, "%d: %.*s\n", (int)t, (int)m.length, m.data);
}
static void on_device(WGPURequestDeviceStatus s, WGPUDevice d, WGPUStringView m, void *u1, void *u2) {
    (void)s; (void)u2;
    if (!d) printf("no device: %.*s\n", (int)m.length, m.data);
    *(WGPUDevice *)u1 = d;
}

int main(void) {
    Bt bt = bt_open();
    uint32_t seed = 20250;
    for (int kind = 0; kind < 4; kind++) {
        WGPUFeatureName f[4];
        size_t nf = 0;
        uint32_t want[] = {WGPUNativeFeature_TextureBindingArray, WGPUNativeFeature_StorageResourceBindingArray, WGPUNativeFeature_BufferBindingArray, WGPUNativeFeature_PartiallyBoundBindingArray};
        for (int i = 0; i < 4; i++) if ((kind != 3 || i != 1) && wgpuAdapterHasFeature(bt.adapter, (WGPUFeatureName)want[i])) { f[nf++] = (WGPUFeatureName)want[i]; printf("feature %d\n", i); }
        WGPUNativeLimits native = WGPU_NATIVE_LIMITS_INIT;
        native.maxBindingArrayElementsPerShaderStage = 9;
        if (kind != 1) native.maxBindingArraySamplerElementsPerShaderStage = 5;
        WGPULimits l = WGPU_LIMITS_INIT;
        if (kind != 2) l.nextInChain = &native.chain; /* 2: limits, but none for arrays */
        l.maxSampledTexturesPerShaderStage = 4; l.maxSamplersPerShaderStage = 3; l.maxStorageBuffersPerShaderStage = 3; l.maxStorageTexturesPerShaderStage = 3; l.maxUniformBuffersPerShaderStage = 3;
        l.maxDynamicUniformBuffersPerPipelineLayout = 2; l.maxDynamicStorageBuffersPerPipelineLayout = 2;
        WGPUDevice d = NULL;
        wgpuAdapterRequestDevice(bt.adapter, &(WGPUDeviceDescriptor){.requiredFeatureCount = nf, .requiredFeatures = f, .requiredLimits = &l, .uncapturedErrorCallbackInfo = {.callback = on_error}},
            (WGPURequestDeviceCallbackInfo){.mode = WGPUCallbackMode_AllowProcessEvents, .callback = on_device, .userdata1 = &d});
        while (!d) wgpuInstanceProcessEvents(bt.instance);
        WGPUNativeLimits hn = {.chain = {.sType = (WGPUSType)WGPUSType_NativeLimits}};
        WGPULimits have = {.nextInChain = &hn.chain};
        wgpuDeviceGetLimits(d, &have);
        printf("device %d: elements %u samplers %u\n", kind, hn.maxBindingArrayElementsPerShaderStage, hn.maxBindingArraySamplerElementsPerShaderStage);
        WGPUBindGroupLayout pool[POOL] = {0};
        for (int c = 0; c < CASES; c++) {
            WGPUBindGroupLayoutEntry e[6];
            WGPUBindGroupLayoutEntryExtras x[6];
            size_t n = bt_rand(&seed) % 7;
            bool arrays = bt_rand(&seed) % 2;
            printf("%d ", c);
            for (size_t i = 0; i < n; i++) {
                uint32_t type = bt_rand(&seed) % 8, count = arrays && bt_rand(&seed) % 2 ? bt_rand(&seed) % 6 : 0, vis = bt_rand(&seed) % 8;
                bool dyn = bt_rand(&seed) % 4 == 0;
                x[i] = (WGPUBindGroupLayoutEntryExtras){.chain = {.sType = (WGPUSType)WGPUSType_BindGroupLayoutEntryExtras}, .count = count};
                e[i] = (WGPUBindGroupLayoutEntry){.nextInChain = count || bt_rand(&seed) % 2 ? &x[i].chain : NULL, .binding = (uint32_t)(i * 7 % 6), .visibility = vis};
                switch (type) {
                case 0: case 1: e[i].texture = (WGPUTextureBindingLayout){.sampleType = type ? WGPUTextureSampleType_Uint : WGPUTextureSampleType_Float, .viewDimension = WGPUTextureViewDimension_2DArray}; break;
                case 2: e[i].texture = (WGPUTextureBindingLayout){.sampleType = WGPUTextureSampleType_UnfilterableFloat, .viewDimension = WGPUTextureViewDimension_2D, .multisampled = 1}; break;
                case 3: e[i].sampler.type = dyn ? WGPUSamplerBindingType_Comparison : WGPUSamplerBindingType_NonFiltering; break;
                case 4: e[i].storageTexture = (WGPUStorageTextureBindingLayout){.access = dyn ? WGPUStorageTextureAccess_ReadOnly : WGPUStorageTextureAccess_WriteOnly, .format = WGPUTextureFormat_R32Float, .viewDimension = WGPUTextureViewDimension_2D}; break;
                case 5: e[i].buffer = (WGPUBufferBindingLayout){.type = WGPUBufferBindingType_Uniform, .hasDynamicOffset = dyn}; break;
                case 6: e[i].buffer = (WGPUBufferBindingLayout){.type = WGPUBufferBindingType_Storage, .hasDynamicOffset = dyn}; break;
                case 7: e[i].buffer = (WGPUBufferBindingLayout){.type = WGPUBufferBindingType_ReadOnlyStorage, .hasDynamicOffset = dyn}; break;
                }
                printf("%c%s%u/%u ", "fimswubr"[type], dyn ? "d" : "", count, vis);
            }
            errors = 0;
            WGPUBindGroupLayout g = wgpuDeviceCreateBindGroupLayout(d, &(WGPUBindGroupLayoutDescriptor){.entryCount = n, .entries = e});
            printf(": %d", errors);
            if (errors) wgpuBindGroupLayoutRelease(g);
            else { uint32_t k = bt_rand(&seed) % POOL; if (pool[k]) wgpuBindGroupLayoutRelease(pool[k]); pool[k] = g; }
            WGPUBindGroupLayout use[4];
            size_t m = 0;
            for (size_t i = bt_rand(&seed) % 4 + 1; i; i--) { g = pool[bt_rand(&seed) % POOL]; if (g) use[m++] = g; }
            errors = 0;
            WGPUPipelineLayout p = wgpuDeviceCreatePipelineLayout(d, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = m, .bindGroupLayouts = use});
            printf(" %d\n", errors);
            wgpuPipelineLayoutRelease(p);
        }
        for (int i = 0; i < POOL; i++) if (pool[i]) wgpuBindGroupLayoutRelease(pool[i]);
        wgpuDeviceRelease(d);
    }
    wgpuQueueRelease(bt.queue); wgpuDeviceRelease(bt.device); wgpuAdapterRelease(bt.adapter); wgpuInstanceRelease(bt.instance);
    return 0;
}
