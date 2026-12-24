/* Presentation to a CAMetalLayer that isn't on any screen, and the native Metal handles. */
#include "cf.h"
#include <objc/message.h>
#include <objc/runtime.h>
#include <unistd.h>

static id layer_new(void) {
    id c = (id)objc_getClass("CAMetalLayer");
    if (!c) return NULL;
    id l = ((id(*)(id, SEL))objc_msgSend)(c, sel_registerName("layer"));
    return ((id(*)(id, SEL))objc_msgSend)(l, sel_registerName("retain"));
}
static unsigned long layer_ulong(id l, const char *s) { return ((unsigned long(*)(id, SEL))objc_msgSend)(l, sel_registerName(s)); }
static void layer_release(id l) { ((void(*)(id, SEL))objc_msgSend)(l, sel_registerName("release")); }
static WGPUSurface surface(id layer) {
    WGPUSurfaceSourceMetalLayer s = {.chain = {.sType = WGPUSType_SurfaceSourceMetalLayer}, .layer = layer};
    return wgpuInstanceCreateSurface(g.instance, &(WGPUSurfaceDescriptor){.nextInChain = &s.chain, .label = bt_sv("surface")});
}
static void list(const char *sub, const uint32_t *v, size_t n) {
    char s[300];
    int k = 0;
    s[0] = 0;
    for (size_t i = 0; i < n && k < 280; i++) k += snprintf(s + k, sizeof s - (size_t)k, "%s%u", i ? " " : "", v[i]);
    cf_out(sub, "%s", s);
}
static void capabilities(uint32_t i0) {
    (void)i0;
    id l = layer_new();
    WGPUSurface s = surface(l);
    wgpuSurfaceAddRef(s);
    wgpuSurfaceRelease(s);
    WGPUSurfaceCapabilities c = {0};
    WGPUStatus st = wgpuSurfaceGetCapabilities(s, g.adapter, &c);
    cf_out("status", "%d", (int)st);
    cf_out("usages", "%llx", (unsigned long long)c.usages);
    list("formats", (const uint32_t *)c.formats, c.formatCount);
    list("present-modes", (const uint32_t *)c.presentModes, c.presentModeCount);
    list("alpha-modes", (const uint32_t *)c.alphaModes, c.alphaModeCount);
    wgpuSurfaceCapabilitiesFreeMembers(c);
    wgpuSurfaceRelease(s);
    layer_release(l);
}
static WGPUSurfaceConfiguration config(uint32_t w, uint32_t h) {
    return (WGPUSurfaceConfiguration){.device = g.device, .format = WGPUTextureFormat_BGRA8Unorm, .usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc, .width = w, .height = h, .alphaMode = WGPUCompositeAlphaMode_Auto, .presentMode = WGPUPresentMode_Fifo};
}
/* Clears the next frame to a colour, reads it back, presents it. */
static void frame(WGPUSurface s, const char *sub, double red, bool present, bool say) {
    WGPUSurfaceTexture st = {0};
    wgpuSurfaceGetCurrentTexture(s, &st);
    if (!st.texture) { cf_out(sub, "status %d, no texture, %s", (int)st.status, cf_errors()); return; }
    WGPUTextureView v = wgpuTextureCreateView(st.texture, NULL);
    WGPUCommandEncoder e = wgpuDeviceCreateCommandEncoder(g.device, NULL);
    WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(e, &(WGPURenderPassDescriptor){.colorAttachmentCount = 1, .colorAttachments = &(WGPURenderPassColorAttachment){.view = v, .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED, .loadOp = WGPULoadOp_Clear, .storeOp = WGPUStoreOp_Store, .clearValue = {red, 0.4, 0.2, 1}}});
    wgpuRenderPassEncoderEnd(p);
    wgpuRenderPassEncoderRelease(p);
    bt_submit(&g, e);
    uint32_t w = wgpuTextureGetWidth(st.texture), h = wgpuTextureGetHeight(st.texture);
    uint8_t *px = say && (wgpuTextureGetUsage(st.texture) & WGPUTextureUsage_CopySrc) ? bt_read_texture(&g, st.texture, w, h, 4) : NULL;
    int ps = present ? (int)wgpuSurfacePresent(s) : -1;
    if (px) cf_out(sub, "status %d, %ux%u, format %d, pixel %02x%02x%02x%02x, present %d", (int)st.status, w, h, (int)wgpuTextureGetFormat(st.texture), px[0], px[1], px[2], px[3], ps);
    else if (say) cf_out(sub, "status %d, %ux%u, format %d, present %d", (int)st.status, w, h, (int)wgpuTextureGetFormat(st.texture), ps);
    free(px);
    wgpuTextureViewRelease(v);
    wgpuTextureRelease(st.texture);
}
static void present(uint32_t n) {
    static const struct { const char *name; WGPUTextureFormat f; WGPUPresentMode m; WGPUCompositeAlphaMode a; } C[] = {
        {"fifo", WGPUTextureFormat_BGRA8Unorm, WGPUPresentMode_Fifo, WGPUCompositeAlphaMode_Auto}, {"immediate", WGPUTextureFormat_BGRA8Unorm, WGPUPresentMode_Immediate, WGPUCompositeAlphaMode_Opaque}, {"mode-undefined", WGPUTextureFormat_BGRA8Unorm, WGPUPresentMode_Undefined, WGPUCompositeAlphaMode_Auto},
        {"srgb", WGPUTextureFormat_BGRA8UnormSrgb, WGPUPresentMode_Immediate, WGPUCompositeAlphaMode_Auto}, {"postmultiplied", WGPUTextureFormat_BGRA8Unorm, WGPUPresentMode_Immediate, WGPUCompositeAlphaMode_Unpremultiplied}, {"float16", WGPUTextureFormat_RGBA16Float, WGPUPresentMode_Immediate, WGPUCompositeAlphaMode_Auto}, {"rgb10a2", WGPUTextureFormat_RGB10A2Unorm, WGPUPresentMode_Immediate, WGPUCompositeAlphaMode_Auto}};
    cf_name("present/%s", C[n].name);
    id l = layer_new();
    WGPUSurface s = surface(l);
    WGPUSurfaceConfiguration c = config(16, 8);
    c.format = C[n].f; c.presentMode = C[n].m; c.alphaMode = C[n].a;
    if (C[n].f == WGPUTextureFormat_RGBA16Float) c.usage = WGPUTextureUsage_RenderAttachment;
    wgpuSurfaceConfigure(s, &c);
    cf_out("configure", "%s, layer format %lu, frame-only %lu, opaque %lu", cf_errors(), layer_ulong(l, "pixelFormat"), layer_ulong(l, "framebufferOnly") & 1, layer_ulong(l, "isOpaque") & 1);
    for (int i = 0; i < 6; i++) frame(s, "frame", i / 5.0, true, i == 0 || i == 5);
    wgpuSurfaceUnconfigure(s);
    cf_out("unconfigure", "%s", cf_errors());
    wgpuSurfaceRelease(s);
    layer_release(l);
}
static void resize(uint32_t i0) {
    (void)i0;
    id l = layer_new();
    WGPUSurface s = surface(l);
    WGPUSurfaceConfiguration c = config(16, 8);
    c.presentMode = WGPUPresentMode_Immediate;
    wgpuSurfaceConfigure(s, &c);
    frame(s, "first", 0.2, true, true);
    c.width = 40; c.height = 20;
    wgpuSurfaceConfigure(s, &c);
    frame(s, "second", 0.4, true, true);
    WGPUTextureFormat vf = WGPUTextureFormat_BGRA8UnormSrgb;
    c.viewFormatCount = 1; c.viewFormats = &vf;
    wgpuSurfaceConfigure(s, &c);
    frame(s, "view-format", 0.6, true, true);
    wgpuSurfaceRelease(s);
    layer_release(l);
}
/* What goes wrong when it is used out of turn. */
static void misuse(uint32_t n) {
    static const char *const NAME[] = {"acquire-unconfigured", "present-unconfigured", "present-without-acquire", "acquire-twice", "drop-without-present", "zero-width", "bad-format", "bad-usage", "bad-present-mode", "too-large", "configure-while-acquired", "release-configured", "bad-alpha-mode", "bad-view-format", "no-source", "texture-binding-usage"};
    cf_name("misuse/%s", NAME[n]);
    id l = layer_new();
    if (n == 14) { WGPUSurface z = wgpuInstanceCreateSurface(g.instance, &(WGPUSurfaceDescriptor){0}); cf_out(NULL, "%s, %s", z ? "a surface" : "null", cf_errors()); return; }
    WGPUSurface s = surface(l);
    WGPUSurfaceConfiguration c = config(16, 8);
    WGPUSurfaceTexture t = {0}, t2 = {0};
    WGPUTextureFormat vf = WGPUTextureFormat_R32Float;
    if (n == 5) c.width = 0;
    if (n == 6) c.format = WGPUTextureFormat_R8Unorm;
    if (n == 7) c.usage = WGPUTextureUsage_StorageBinding | (WGPUTextureUsage)0x1000;
    if (n == 15) c.usage |= WGPUTextureUsage_TextureBinding;   /* works on Metal, but no capability says so */
    if (n == 8) c.presentMode = WGPUPresentMode_Mailbox;
    if (n == 9) c.width = 100000;
    if (n == 12) c.alphaMode = WGPUCompositeAlphaMode_Inherit;
    if (n == 13) { c.viewFormatCount = 1; c.viewFormats = &vf; }
    if (n > 1) { wgpuSurfaceConfigure(s, &c); cf_out("configure", "%s", cf_errors()); }
    if ((n >= 5 && n <= 9) || n == 15) return;
    if (n == 0) { wgpuSurfaceGetCurrentTexture(s, &t); cf_out(NULL, "status %d, %s, %s", (int)t.status, t.texture ? "a texture" : "null", cf_errors()); }
    if (n == 1 || n == 2) { WGPUStatus st = wgpuSurfacePresent(s); cf_out(NULL, "%d, %s", (int)st, cf_errors()); }
    if (n == 3) { wgpuSurfaceGetCurrentTexture(s, &t); wgpuSurfaceGetCurrentTexture(s, &t2); cf_out(NULL, "status %d then %d, %s", (int)t.status, (int)t2.status, cf_errors()); }
    if (n == 4) { for (int i = 0; i < 2; i++) { wgpuSurfaceGetCurrentTexture(s, &t); cf_out(NULL, "status %d, %s", (int)t.status, cf_errors()); if (t.texture) wgpuTextureRelease(t.texture); } }
    if (n == 10) { wgpuSurfaceGetCurrentTexture(s, &t); wgpuSurfaceConfigure(s, &c); cf_out(NULL, "status %d, %s", (int)t.status, cf_errors()); }
    if (n == 12 || n == 13) return;
    wgpuSurfaceRelease(s);
    layer_release(l);
    cf_out("release", "%s", cf_errors());
}
/* An adapter asked for a surface, and one layer with two devices in turn. */
static void got(WGPURequestAdapterStatus s, WGPUAdapter a, WGPUStringView m, void *u1, void *u2) { (void)m; (void)u1; (void)u2; cf_out(NULL, "status %d, %s", (int)s, a ? "an adapter" : "none"); if (a) wgpuAdapterRelease(a); }
static void compatible(uint32_t i0) {
    (void)i0;
    id l = layer_new();
    WGPUSurface s = surface(l);
    wgpuInstanceRequestAdapter(g.instance, &(WGPURequestAdapterOptions){.compatibleSurface = s}, (WGPURequestAdapterCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous, .callback = got});
    wgpuInstanceProcessEvents(g.instance);
    wgpuSurfaceRelease(s);
    layer_release(l);
}
static const CfCheck CHECKS[] = {{"capabilities", capabilities, 0}, {"present", present, 7}, {"resize", resize, 0}, {"misuse", misuse, 16}, {"compatible", compatible, 0}};
CF_GROUP(cf_surface, CHECKS, false);
