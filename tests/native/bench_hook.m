/* Loaded into a scene by bench_scenes.sh to measure what the scene itself can't, in the same way for every library:
 * compile times around the API calls, GPU time from Metal's own clock, memory from the kernel.
 * Appends one line to $BENCH_OUT when the program ends: shader ms, pipeline ms, GPU ms, process CPU ms, peak MB,
 * device ms. */
#import <Metal/Metal.h>
#include <libproc.h>
#include <objc/runtime.h>
#include <sys/resource.h>
#include <time.h>
#include <webgpu/webgpu.h>

#define INTERPOSE(name) \
    __attribute__((used, section("__DATA,__interpose"))) static const struct { const void *to, *from; } name##_hook = {(const void *)hook_##name, (const void *)name}

static double now(void) { return (double)clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e6; }

static double shader_ms, pipeline_ms, device_ms;
/* The reference library compiles its own shaders in here, so its pipelines never pay for the start of Metal's compiler. */
static WGPUFuture hook_wgpuAdapterRequestDevice(WGPUAdapter a, const WGPUDeviceDescriptor *desc, WGPURequestDeviceCallbackInfo info) {
    double t = now();
    WGPUFuture f = wgpuAdapterRequestDevice(a, desc, info);
    device_ms += now() - t;
    return f;
}
static WGPUShaderModule hook_wgpuDeviceCreateShaderModule(WGPUDevice d, const WGPUShaderModuleDescriptor *desc) {
    double t = now();
    WGPUShaderModule m = wgpuDeviceCreateShaderModule(d, desc);
    shader_ms += now() - t;
    return m;
}
static WGPUComputePipeline hook_wgpuDeviceCreateComputePipeline(WGPUDevice d, const WGPUComputePipelineDescriptor *desc) {
    double t = now();
    WGPUComputePipeline p = wgpuDeviceCreateComputePipeline(d, desc);
    pipeline_ms += now() - t;
    return p;
}
static WGPURenderPipeline hook_wgpuDeviceCreateRenderPipeline(WGPUDevice d, const WGPURenderPipelineDescriptor *desc) {
    double t = now();
    WGPURenderPipeline p = wgpuDeviceCreateRenderPipeline(d, desc);
    pipeline_ms += now() - t;
    return p;
}
INTERPOSE(wgpuAdapterRequestDevice);
INTERPOSE(wgpuDeviceCreateShaderModule);
INTERPOSE(wgpuDeviceCreateComputePipeline);
INTERPOSE(wgpuDeviceCreateRenderPipeline);

/* Command buffers are only collected here and read at the end, so that measuring costs next to nothing. */
static NSMutableArray<id<MTLCommandBuffer>> *buffers;
static void (*commit)(id, SEL);
static void hook_commit(id<MTLCommandBuffer> b, SEL s) {
    @synchronized(buffers) { [buffers addObject:b]; }
    commit(b, s);
}

/* Time during which at least one command buffer was running. */
static double gpu_ms(void) {
    NSArray *sorted = [buffers sortedArrayUsingComparator:^(id<MTLCommandBuffer> a, id<MTLCommandBuffer> b) {
        return a.GPUStartTime < b.GPUStartTime ? NSOrderedAscending : a.GPUStartTime > b.GPUStartTime ? NSOrderedDescending : NSOrderedSame;
    }];
    double total = 0, end = 0;
    for (id<MTLCommandBuffer> b in sorted) {
        if (b.status != MTLCommandBufferStatusCompleted) { fprintf(stderr, "bench: a command buffer did not complete\n"); continue; }
        if (b.GPUEndTime > end) { total += b.GPUEndTime - fmax(end, b.GPUStartTime); end = b.GPUEndTime; }
    }
    return total * 1e3;
}

static void report(void) {
    struct rusage_info_v4 r;
    struct rusage u;
    if (proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&r) || getrusage(RUSAGE_SELF, &u)) { perror("bench"); return; }
    double cpu = (double)(u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1e3 + (double)(u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e3;
    FILE *f = fopen(getenv("BENCH_OUT"), "a");
    if (!f) { perror("bench"); return; }
    @autoreleasepool { fprintf(f, "%.4f %.4f %.4f %.2f %.1f %.4f\n", shader_ms, pipeline_ms, gpu_ms(), cpu, (double)r.ri_lifetime_max_phys_footprint / 1048576, device_ms); }
    fclose(f);
}

__attribute__((constructor)) static void start(void) {
    if (!getenv("BENCH_OUT")) return;
    @autoreleasepool {
        buffers = [NSMutableArray new];
        Method m = class_getInstanceMethod(object_getClass([[MTLCreateSystemDefaultDevice() newCommandQueue] commandBuffer]), @selector(commit));
        commit = (void (*)(id, SEL))method_getImplementation(m);
        method_setImplementation(m, (IMP)hook_commit);
    }
    atexit(report);
}
