/* Frame time when every frame is waited for, and with two and three frames in flight. More frames in flight must never
 * be slower: the processor and the GPU then work at the same time.
 *   pacing [--frames N]     one JSON line per kind of frame
 * Kinds: "pixels" is a few draws and heavy fragment work, "vertices" many triangles, "compute" two dispatches that
 * depend on each other, "mixed" all of them with a buffer written every frame, as a game does. */
#include "../common/bt.h"

enum { W = 1920, H = 1080, GRID = 512, SLOTS = 3 };
static const char *WGSL =
    "struct U { time: f32, steps: u32, pad: vec2f }\n"
    "@group(0) @binding(0) var<uniform> u: U;\n"
    "@group(0) @binding(1) var<storage, read> field: array<vec4f>;\n"
    "struct V { @builtin(position) p: vec4f, @location(0) c: vec3f }\n"
    "@vertex fn grid(@location(0) at: vec2f, @builtin(instance_index) i: u32) -> V {\n"
    "  let k = u32(at.x * 255.0) + u32(at.y * 255.0) * 256u;\n"
    "  let f = field[k];\n"
    "  return V(vec4f(at * 1.8 - 0.9 + f.xy * 0.02 + f32(i) * 0.01, 0.5 + f.z * 0.1, 1.0), f.xyz + 0.5);\n}\n"
    "@fragment fn flat(v: V) -> @location(0) vec4f { return vec4f(v.c, 1.0); }\n"
    "@vertex fn full(@builtin(vertex_index) i: u32) -> V { return V(vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, 0.9, 1.0), vec3f()); }\n"
    "@fragment fn heavy(v: V) -> @location(0) vec4f {\n"
    "  var z = v.p.xy * 0.001 + u.time * 0.01;\n"
    "  for (var i = 0u; i < u.steps; i++) { z = vec2f(sin(z.x * 1.3 + z.y), cos(z.y * 1.7 - z.x)); }\n"
    "  return vec4f(z, 0.5, 1.0);\n}\n";
static const char *CS =
    "struct U { time: f32, steps: u32, pad: vec2f }\n"
    "@group(0) @binding(0) var<uniform> u: U;\n"
    "@group(0) @binding(1) var<storage, read_write> field: array<vec4f>;\n"
    "@compute @workgroup_size(64) fn sim(@builtin(global_invocation_id) id: vec3u) {\n"
    "  var v = field[id.x];\n"
    "  for (var i = 0u; i < u.steps * 4u; i++) { v = fract(v * 1.01 + vec4f(0.1, 0.2, 0.3, 0.4) + u.time * 0.001); }\n"
    "  field[id.x] = v;\n}\n";

static int by_value(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }

int main(int argc, char **argv) {
    BtArgs a = bt_args(argc, argv, W, H, 90, 1);
    Bt bt = bt_open();
    WGPUTexture color = bt_texture(&bt, "color", W, H, 1, 1, 1, WGPUTextureFormat_RGBA16Float, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding);
    WGPUTexture depth = bt_texture(&bt, "depth", W, H, 1, 1, 1, WGPUTextureFormat_Depth32Float, WGPUTextureUsage_RenderAttachment);
    WGPUTextureView cv = wgpuTextureCreateView(color, NULL), dv = wgpuTextureCreateView(depth, NULL);
    float *verts = malloc(GRID * GRID * 8);
    uint32_t *index = malloc((GRID - 1) * (GRID - 1) * 24), n = 0;
    for (uint32_t y = 0; y < GRID; y++) for (uint32_t x = 0; x < GRID; x++) { verts[(y * GRID + x) * 2] = (float)x / (GRID - 1); verts[(y * GRID + x) * 2 + 1] = (float)y / (GRID - 1); }
    for (uint32_t y = 0; y + 1 < GRID; y++) for (uint32_t x = 0; x + 1 < GRID; x++) {
        uint32_t i = y * GRID + x, q[6] = {i, i + 1, i + GRID, i + GRID, i + 1, i + GRID + 1};
        memcpy(index + n, q, 24);
        n += 6;
    }
    WGPUBuffer vb = bt_buffer(&bt, "vertices", GRID * GRID * 8, WGPUBufferUsage_Vertex, verts), ib = bt_buffer(&bt, "indices", n * 4, WGPUBufferUsage_Index, index);
    WGPUBuffer field = bt_buffer(&bt, "field", 65536 * 16, WGPUBufferUsage_Storage, NULL), ub = bt_buffer(&bt, "uniforms", 16, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst, NULL);
    free(verts);
    free(index);

    WGPUShaderModule m = bt_shader(&bt, "draw", WGSL), cs = bt_shader(&bt, "sim", CS);
    WGPUBindGroupLayoutEntry e[2] = {{.binding = 0, .visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment, .buffer.type = WGPUBufferBindingType_Uniform}, {.binding = 1, .visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment, .buffer.type = WGPUBufferBindingType_ReadOnlyStorage}};
    WGPUBindGroupLayout layout = wgpuDeviceCreateBindGroupLayout(bt.device, &(WGPUBindGroupLayoutDescriptor){.entryCount = 2, .entries = e});
    WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(bt.device, &(WGPUPipelineLayoutDescriptor){.bindGroupLayoutCount = 1, .bindGroupLayouts = &layout});
    WGPUBindGroupEntry be[2] = {{.binding = 0, .buffer = ub, .size = 16}, {.binding = 1, .buffer = field, .size = 65536 * 16}};
    WGPUBindGroup draw_g = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = layout, .entryCount = 2, .entries = be});
    WGPUComputePipeline sim = bt_compute(&bt, "sim", cs, "sim", NULL);
    WGPUBindGroup sim_g = wgpuDeviceCreateBindGroup(bt.device, &(WGPUBindGroupDescriptor){.layout = wgpuComputePipelineGetBindGroupLayout(sim, 0), .entryCount = 2, .entries = be});
    WGPURenderPipeline pipes[2];
    for (int k = 0; k < 2; k++) {
        WGPUColorTargetState target = {.format = WGPUTextureFormat_RGBA16Float, .writeMask = WGPUColorWriteMask_All};
        WGPUFragmentState fs = {.module = m, .entryPoint = bt_sv(k ? "heavy" : "flat"), .targetCount = 1, .targets = &target};
        WGPUVertexAttribute at = {.format = WGPUVertexFormat_Float32x2};
        WGPUVertexBufferLayout vl = {.arrayStride = 8, .stepMode = WGPUVertexStepMode_Vertex, .attributeCount = 1, .attributes = &at};
        WGPUDepthStencilState ds = {.format = WGPUTextureFormat_Depth32Float, .depthWriteEnabled = WGPUOptionalBool_True, .depthCompare = WGPUCompareFunction_Less};
        pipes[k] = wgpuDeviceCreateRenderPipeline(bt.device, &(WGPURenderPipelineDescriptor){.layout = pl, .vertex = {.module = m, .entryPoint = bt_sv(k ? "full" : "grid"), .bufferCount = k ? 0 : 1, .buffers = &vl},
            .primitive.topology = WGPUPrimitiveTopology_TriangleList, .multisample = {.count = 1, .mask = ~0u}, .depthStencil = &ds, .fragment = &fs});
    }

    static const struct { const char *name; uint32_t steps, grids, sims; bool full; } kinds[] = {{"pixels", 150, 0, 0, true}, {"vertices", 1, 12, 0, false}, {"compute", 60, 0, 2, false}, {"mixed", 60, 6, 1, true}};
    int slower = 0;
    for (size_t k = 0; k < sizeof kinds / sizeof *kinds; k++) {
        double result[SLOTS];
        for (int slots = 1; slots <= SLOTS; slots++) {
            WGPUSubmissionIndex at[SLOTS] = {0};
            double *ms = malloc(a.frames * sizeof *ms), last = 0;
            for (uint32_t f = 0; f < a.frames + 10; f++) {
                struct { float time; uint32_t steps; float pad[2]; } u = {(float)f, kinds[k].steps, {0}};
                wgpuQueueWriteBuffer(bt.queue, ub, 0, &u, sizeof u);
                WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(bt.device, NULL);
                if (kinds[k].sims) {
                    WGPUComputePassEncoder cp = wgpuCommandEncoderBeginComputePass(enc, NULL);
                    wgpuComputePassEncoderSetPipeline(cp, sim);
                    wgpuComputePassEncoderSetBindGroup(cp, 0, sim_g, 0, NULL);
                    for (uint32_t i = 0; i < kinds[k].sims; i++) wgpuComputePassEncoderDispatchWorkgroups(cp, 1024, 1, 1);
                    wgpuComputePassEncoderEnd(cp);
                    wgpuComputePassEncoderRelease(cp);
                }
                WGPURenderPassColorAttachment ca = {.view = cv, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store};
                WGPURenderPassDepthStencilAttachment da = {.view = dv, .depthLoadOp = WGPULoadOp_Clear, .depthStoreOp = WGPUStoreOp_Discard, .depthClearValue = 1};
                WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &ca, .depthStencilAttachment = &da});
                wgpuRenderPassEncoderSetBindGroup(rp, 0, draw_g, 0, NULL);
                if (kinds[k].grids) {
                    wgpuRenderPassEncoderSetPipeline(rp, pipes[0]);
                    wgpuRenderPassEncoderSetVertexBuffer(rp, 0, vb, 0, WGPU_WHOLE_SIZE);
                    wgpuRenderPassEncoderSetIndexBuffer(rp, ib, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
                    wgpuRenderPassEncoderDrawIndexed(rp, n, kinds[k].grids, 0, 0, 0);
                }
                if (kinds[k].full) { wgpuRenderPassEncoderSetPipeline(rp, pipes[1]); wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0); }
                wgpuRenderPassEncoderEnd(rp);
                wgpuRenderPassEncoderRelease(rp);
                WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, NULL);
                at[f % (uint32_t)slots] = wgpuQueueSubmitForIndex(bt.queue, 1, &cb);
                wgpuCommandBufferRelease(cb);
                wgpuCommandEncoderRelease(enc);
                /* Wait for the oldest frame in flight; with one slot, for this one. */
                if (f + 1 >= (uint32_t)slots) wgpuDevicePoll(bt.device, true, &at[(f + 1) % (uint32_t)slots]);
                double now = bt_now_ms();
                if (f >= 10) ms[f - 10] = now - last;
                last = now;
            }
            wgpuDevicePoll(bt.device, true, NULL);
            qsort(ms, a.frames, sizeof *ms, by_value);
            result[slots - 1] = ms[a.frames / 2];
            free(ms);
        }
        printf("{\"kind\":\"%s\",\"ms_waiting\":%.3f,\"ms_two_in_flight\":%.3f,\"ms_three_in_flight\":%.3f}\n", kinds[k].name, result[0], result[1], result[2]);
        if (result[1] > result[0] * 1.15 || result[2] > result[0] * 1.15) slower++;
        fflush(stdout);
    }
    if (slower) printf("%d kinds are slower with more frames in flight\n", slower);
    return bt_errors() || slower ? 1 : 0;
}
