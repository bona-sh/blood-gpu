/* Stencil state for a format without stencil, a write-only shader on a read-write binding, and how built-in inputs and
 * point lists count as inter-stage variables. */
#include "../common/bt.h"

static Bt bt;
static int before;
static void said(const char *what) {
    printf("%s: %s\n", what, bt_errors() > before ? "refused" : "accepted");
    before = bt_errors();
}

static WGPURenderPipeline pipeline(WGPUShaderModule m, WGPUPrimitiveTopology topology, WGPUTextureFormat depth, WGPUCompareFunction compare, uint32_t mask) {
    WGPUStencilFaceState f = {compare, WGPUStencilOperation_Keep, WGPUStencilOperation_Keep, WGPUStencilOperation_Keep};
    WGPUDepthStencilState ds = {.format = depth, .depthWriteEnabled = WGPUOptionalBool_False, .depthCompare = WGPUCompareFunction_Always, .stencilFront = f, .stencilBack = f, .stencilReadMask = mask, .stencilWriteMask = mask};
    WGPUColorTargetState target = {.format = WGPUTextureFormat_RGBA8Unorm, .writeMask = WGPUColorWriteMask_All};
    WGPUFragmentState fs = {.module = m, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &target};
    return wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){.vertex = {.module = m, .entryPoint = bt_sv("vs")}, .primitive = {.topology = topology}, .depthStencil = depth ? &ds : NULL, .multisample = {.count = 1, .mask = ~0u}, .fragment = &fs});
}

int main(void) {
    bt = bt_open();
    before = bt_errors();
    char text[60], src[4096];
    WGPUShaderModule plain = bt_shader(&bt, "plain", "@vertex fn vs() -> @builtin(position) vec4f { return vec4f(); }\n@fragment fn fs() -> @location(0) vec4f { return vec4f(); }\n");
    static const struct { const char *name; WGPUTextureFormat f; } F[] = {{"depth32float", WGPUTextureFormat_Depth32Float}, {"depth24plus-stencil8", WGPUTextureFormat_Depth24PlusStencil8}};
    for (int f = 0; f < 2; f++)
        for (int less = 0; less < 2; less++)
            for (int mask = 0; mask < 2; mask++) {
                WGPURenderPipeline p = pipeline(plain, WGPUPrimitiveTopology_TriangleList, F[f].f, less ? WGPUCompareFunction_Less : WGPUCompareFunction_Always, mask ? 0xff : 0);
                snprintf(text, sizeof text, "%s, stencil %s, mask %x", F[f].name, less ? "less" : "always", mask ? 0xff : 0);
                said(text);
                wgpuRenderPipelineRelease(p);
            }

    static const char *const INPUT[] = {"", "@builtin(front_facing) a: bool, ", "@builtin(front_facing) a: bool, @builtin(sample_index) b: u32, @builtin(position) c: vec4f, "};
    WGPULimits limits = {0};
    wgpuDeviceGetLimits(bt.device, &limits);
    for (int in = 0; in < 3; in++)
        for (int points = 0; points < 2; points++)
            for (int less = 0; less < 3; less++) {
                char vary[2048];
                int n = (int)limits.maxInterStageShaderVariables - less, k = 0;
                for (int i = 0; i < n; i++) k += snprintf(vary + k, sizeof vary - (size_t)k, "@location(%d) v%d: f32, ", i, i);
                snprintf(src, sizeof src, "struct V { %s@builtin(position) p: vec4f }\n@vertex fn vs() -> V { return V(); }\n@fragment fn fs(%s%.*s) -> @location(0) vec4f { return vec4f(v0); }\n", vary, INPUT[in], k - 2, vary);
                WGPUShaderModule m = bt_shader(&bt, "inputs", src);
                WGPURenderPipeline p = pipeline(m, points ? WGPUPrimitiveTopology_PointList : WGPUPrimitiveTopology_TriangleList, 0, 0, 0);
                snprintf(text, sizeof text, "maximum - %d variables, %d built-in, %s", less, in, points ? "points" : "triangles");
                said(text);
                wgpuRenderPipelineRelease(p);
                wgpuShaderModuleRelease(m);
            }

    static const char *const ACCESS[] = {"write", "read", "read_write"};
    static const WGPUStorageTextureAccess A[] = {WGPUStorageTextureAccess_WriteOnly, WGPUStorageTextureAccess_ReadOnly, WGPUStorageTextureAccess_ReadWrite};
    for (int s = 0; s < 3; s++)
        for (int l = 0; l < 3; l++) {
            snprintf(src, sizeof src, "@group(0) @binding(0) var t: texture_storage_2d<r32float, %s>;\n@compute @workgroup_size(1) fn cs() { _ = textureDimensions(t); }\n", ACCESS[s]);
            WGPUBindGroupLayoutEntry e = {.visibility = WGPUShaderStage_Compute, .storageTexture = {.access = A[l], .format = WGPUTextureFormat_R32Float, .viewDimension = WGPUTextureViewDimension_2D}};
            WGPUBindGroupLayout g = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 1, .entries = &e});
            WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = 1, .bindGroupLayouts = &g});
            WGPUShaderModule m = bt_shader(&bt, "access", src);
            WGPUComputePipeline p = bt_compute(&bt, "access", m, "cs", pl);
            snprintf(text, sizeof text, "shader %s, layout %s", ACCESS[s], ACCESS[l]);
            said(text);
            wgpuComputePipelineRelease(p); wgpuShaderModuleRelease(m); wgpuPipelineLayoutRelease(pl); wgpuBindGroupLayoutRelease(g);
        }
    return 0;
}
