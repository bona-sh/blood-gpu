/* Presents to a real window: fifo and immediate modes, resizing, a covered window, reconfiguring, and an image that is
 * acquired and thrown away. Runs unchanged on the official library.
 *   window [--frames N]
 * One line per phase; the exit code is the number of failures. The window is small and never takes the focus. */
#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#include "common/bt.h"
#include <mach/mach.h>
#include <unistd.h>

static Bt g;
static NSWindow *window;
static WGPUSurface surface;
static WGPURenderPipeline pipe_;
static uint32_t width = 320, height = 200;
static int failures;

static double footprint_mb(void) {
    task_vm_info_data_t i;
    mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
    return task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&i, &n) == KERN_SUCCESS ? i.phys_footprint / 1048576.0 : 0;
}
static void configure(WGPUPresentMode mode) {
    wgpuSurfaceConfigure(surface, &(WGPUSurfaceConfiguration){.device = g.device, .format = WGPUTextureFormat_BGRA8Unorm, .usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc,
        .width = width, .height = height, .alphaMode = WGPUCompositeAlphaMode_Auto, .presentMode = mode});
}
static void pump(void) {
    for (NSEvent *e; (e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:nil inMode:NSDefaultRunLoopMode dequeue:YES]);) [NSApp sendEvent:e];
    [CATransaction flush];
}
/* Gives the window server the time to notice a change. */
static void settle(double seconds) {
    for (double end = bt_now_ms() + seconds * 1000; bt_now_ms() < end; usleep(5000)) pump();
}
static bool visible(void) { return window.occlusionState & NSWindowOcclusionStateVisible; }

typedef struct { int shown, skipped, wrong; double *at; } Run;
/* One frame; with `check` its pixels are read back. */
static void frame(Run *r, bool check, bool present) {
    WGPUSurfaceTexture st = {0};
    wgpuSurfaceGetCurrentTexture(surface, &st);
    if (st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal && st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal) {
        if (st.texture) wgpuTextureRelease(st.texture);
        r->skipped++;
        usleep(4000);
        return;
    }
    if (wgpuTextureGetWidth(st.texture) != width || wgpuTextureGetHeight(st.texture) != height) r->wrong++;
    WGPUTextureView v = wgpuTextureCreateView(st.texture, NULL);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    double blue = (r->shown % 60) / 60.0;
    WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1,
        .colorAttachments = &(WGPURenderPassColorAttachment){.view = v, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {0, 0, blue, 1}}});
    wgpuRenderPassEncoderSetPipeline(p, pipe_);
    wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(p);
    wgpuRenderPassEncoderRelease(p);
    bt_submit(&g, e);
    if (check) {
        uint8_t *px = bt_read_texture(&g, st.texture, width, height, 4), *c = px + (height / 2 * width + width / 2) * 4, *corner = px;
        if (c[0] != 0 || c[1] != 255 || c[2] != 51 || corner[0] != (uint8_t)(blue * 255 + 0.5) || corner[1]) r->wrong++;
        free(px);
    }
    wgpuTextureViewRelease(v);
    if (present) wgpuSurfacePresent(surface);
    wgpuTextureRelease(st.texture);
    if (r->at) r->at[r->shown] = bt_now_ms();
    r->shown++;
    wgpuInstanceProcessEvents(g.instance);
}
static int by_size(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
static void result(const char *name, bool ok, const char *text) {
    if (!ok) failures++;
    printf("%s %s: %s\n", ok ? "ok  " : "FAIL", name, text);
    fflush(stdout);
}
static void paced(const char *name, WGPUPresentMode mode, int frames, bool resize) {
    configure(mode);
    Run r = {.at = calloc((size_t)frames + 1, sizeof(double))};
    double before = footprint_mb(), t0 = bt_now_ms();
    for (int i = 0; i < frames; i++) @autoreleasepool {
        if (resize && i % 10 == 0) {
            width = 200 + (uint32_t)(i * 7 % 300);
            height = 120 + (uint32_t)(i * 5 % 200);
            [window setContentSize:NSMakeSize(width, height)];
            configure(mode);
        }
        pump();
        frame(&r, i % 50 == 25, true);
    }
    double ms = bt_now_ms() - t0, *d = calloc((size_t)frames, sizeof *d), hz = window.screen.maximumFramesPerSecond;
    int n = 0;
    for (int i = 20; i < r.shown; i++) d[n++] = r.at[i] - r.at[i - 1];
    qsort(d, (size_t)n, sizeof *d, by_size);
    double median = n ? d[n / 2] : 0, p95 = n ? d[n * 95 / 100] : 0;
    bool ok = r.shown >= frames * 9 / 10 && !r.wrong;
    /* In fifo mode frames can't be faster than the display; nothing may take longer than a few of its periods. */
    if (hz > 0) ok &= mode == WGPUPresentMode_Fifo ? ms / r.shown > 850 / hz : resize || median < 1000 / hz;
    result(name, ok && p95 < 100, [NSString stringWithFormat:@"%d shown, %d skipped, %d wrong, %.2f ms per frame, median %.2f, 95%% %.2f (display %.0f Hz), %+.1f MB",
        r.shown, r.skipped, r.wrong, ms / frames, median, p95, hz, footprint_mb() - before].UTF8String);
    free(r.at);
    free(d);
}

int main(int argc, char **argv) {
    int frames = argc == 3 && !strcmp(argv[1], "--frames") ? atoi(argv[2]) : 300;
    alarm(110);
    @autoreleasepool {
        [NSApplication sharedApplication];
        NSApp.activationPolicy = NSApplicationActivationPolicyAccessory;
        [NSApp finishLaunching];
        window = [[NSWindow alloc] initWithContentRect:NSMakeRect(40, 40, width, height) styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO];
        window.level = NSFloatingWindowLevel;
        CAMetalLayer *layer = [CAMetalLayer layer];
        window.contentView.wantsLayer = YES;
        window.contentView.layer = layer;
        [window orderFrontRegardless];

        g = bt_open();
        WGPUSurfaceSourceMetalLayer source = {.chain = {.sType = WGPUSType_SurfaceSourceMetalLayer}, .layer = (__bridge void *)layer};
        surface = wgpuInstanceCreateSurface(g.instance, &(WGPUSurfaceDescriptor){.nextInChain = &source.chain});
        WGPUShaderModule m = bt_shader(&g, "window", "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f { return vec4f(vec2f(f32(i) - 1.0, f32(i & 1u) - 0.5), 0.0, 1.0); }\n"
                                                    "@fragment fn fs() -> @location(0) vec4f { return vec4f(0.2, 1.0, 0.0, 1.0); }");
        WGPUColorTargetState ct = {.format = WGPUTextureFormat_BGRA8Unorm, .writeMask = WGPUColorWriteMask_All};
        pipe_ = wgpuDeviceCreateRenderPipeline(g.device, &(WGPURenderPipelineDescriptor){.vertex = {.module = m, .entryPoint = bt_sv("vs")}, .primitive = {.topology = WGPUPrimitiveTopology_TriangleList},
            .multisample = {.count = 1, .mask = ~0u}, .fragment = &(WGPUFragmentState){.module = m, .entryPoint = bt_sv("fs"), .targetCount = 1, .targets = &ct}});
        wgpuShaderModuleRelease(m);
        settle(1);
        if (!visible()) printf("note: the window is not visible (locked screen or no display), so nothing can be paced\n");

        paced("fifo", WGPUPresentMode_Fifo, frames, false);
        paced("immediate", WGPUPresentMode_Immediate, frames * 2, false);
        paced("fifo while resizing", WGPUPresentMode_Fifo, frames, true);
        paced("immediate while resizing", WGPUPresentMode_Immediate, frames, true);

        configure(WGPUPresentMode_Fifo);
        [window orderOut:nil];
        settle(0.5);
        Run r = {0};
        double t0 = bt_now_ms();
        for (int i = 0; i < 60; i++) @autoreleasepool { pump(); frame(&r, false, true); }
        double ms = bt_now_ms() - t0;
        result("hidden window", ms < 3000, [NSString stringWithFormat:@"%d shown, %d skipped in %.0f ms", r.shown, r.skipped, ms].UTF8String);
        [window orderFrontRegardless];
        settle(1);
        paced("shown again", WGPUPresentMode_Fifo, 60, false);

        r = (Run){0};
        t0 = bt_now_ms();
        for (int i = 0; i < 30; i++) @autoreleasepool { pump(); frame(&r, false, false); }
        ms = bt_now_ms() - t0;
        result("acquired, not presented", ms < 3000, [NSString stringWithFormat:@"%d frames in %.0f ms", r.shown, ms].UTF8String);
        paced("presenting after that", WGPUPresentMode_Fifo, 60, false);

        wgpuSurfaceUnconfigure(surface);
        wgpuSurfaceRelease(surface);
        wgpuRenderPipelineRelease(pipe_);
        bt_wait(&g);
        [window close];
    }
    failures += bt_finish(&g, "window", &(BtArgs){0}, 0, 0, 0, 0);
    return failures;
}
