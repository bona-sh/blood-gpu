/* The library's own compute work. It checks indirect arguments on the GPU, as wgpu does by default: a call whose arguments are out of range does nothing.
 * A dispatch is checked right before it runs. The arguments of draws must be checked before their render pass starts,
 * so that work goes into the command buffer in front of the one with the pass; bgn_rec_split makes sure that all
 * earlier writes to indirect buffers are in there or before it. */
#include "bgn_internal.h"

typedef struct { uint32_t out[5], kind; uint64_t src, first, instances; } Args; /* `out` is what the call reads */
enum { ANY_BASE = 8 }; /* added to the number of words in `kind`: first_instance may be set */

static NSString *const source =
    @"#include <metal_stdlib>\nusing namespace metal;\n"
     "struct Args { uint out[5]; uint kind; ulong src, first, instances; };\n"
     "kernel void check(device const uint *src [[buffer(29)]], device Args *args [[buffer(30)]], uint i [[thread_position_in_grid]]) {\n"
     "    Args x = args[i];\n"
     "    uint n = x.kind & 7;\n"
     "    for (uint k = 0; k < n; k++) x.out[k] = src[x.src + k];\n"
     "    bool ok;\n"
     "    if (n == 3) ok = all(uint3(x.out[0], x.out[1], x.out[2]) <= uint3(uint(x.first)));\n"
     "    else {\n"
     "        uint base = x.out[n - 1];\n"
     "        ok = ulong(x.out[2]) + x.out[0] <= x.first && ulong(base) + x.out[1] <= x.instances && (base == 0 || (x.kind & 8));\n"
     "    }\n"
     "    for (uint k = 0; k < n; k++) args[i].out[k] = ok ? x.out[k] : 0;\n"
     "}\n"
     "kernel void unwritten(device ulong *v [[buffer(0)]], uint i [[thread_position_in_grid]]) { if (v[i] == ~0ul) v[i] = 0; }\n";

static id<MTLComputePipelineState> kernel(WGPUDevice d, __strong id<MTLComputePipelineState> *p, NSString *name) {
    os_unfair_lock_lock(&d->cache_lock);
    if (!*p) @autoreleasepool {
        NSError *why = nil;
        id<MTLLibrary> lib = [d->mtl newLibraryWithSource:source options:nil error:&why];
        if (lib) *p = [d->mtl newComputePipelineStateWithFunction:[lib newFunctionWithName:name] error:&why];
        if (!*p) bgn_panic("Metal could not create the library's own pipeline '%s': %s", name.UTF8String, why.localizedDescription.UTF8String);
    }
    id<MTLComputePipelineState> made = *p;
    os_unfair_lock_unlock(&d->cache_lock);
    return made;
}

/* Metal resolves a timestamp that no pass has written to an error value, and WebGPU to 0. Which ones those are is only
 * known when the commands run: passes may be submitted in another order than they were recorded in. */
void bgn_zero_unwritten(BgnRec *r, id<MTLBuffer> b, uint64_t offset, uint32_t n) {
    bgn_rec_close(r);
    @autoreleasepool {
        id<MTLComputeCommandEncoder> e = [r->cb computeCommandEncoder];
        [e setComputePipelineState:kernel(r->device, &r->device->unwritten, @"unwritten")];
        [e setBuffer:b offset:offset atIndex:0];
        [e dispatchThreads:MTLSizeMake(n, 1, 1) threadsPerThreadgroup:MTLSizeMake(MIN2(n, 64), 1, 1)];
        [e endEncoding];
    }
}

static void check(WGPUDevice d, id<MTLComputeCommandEncoder> e, id<MTLBuffer> src, id<MTLBuffer> args, uint32_t first, uint32_t n) {
    [e setComputePipelineState:kernel(d, &d->check, @"check")];
    [e setBuffer:src offset:0 atIndex:29];
    [e setBuffer:args offset:first * sizeof(Args) atIndex:30];
    [e dispatchThreads:MTLSizeMake(n, 1, 1) threadsPerThreadgroup:MTLSizeMake(MIN2(n, 64), 1, 1)];
}

static uint32_t add(BgnRec *r, uint32_t kind, uint64_t offset, uint64_t first, uint64_t instances) {
    if (r->nargs == r->cargs) {
        bgn_args_flush(r);
        if (r->args) bgn_retire_id(r->device, r->args);
        r->cargs = r->cargs ? r->cargs * 2 : 256;
        r->nargs = 0;
        r->args = [r->device->mtl newBufferWithLength:r->cargs * sizeof(Args) options:MTLResourceStorageModeShared];
        if (!r->args) bgn_panic("out of memory for indirect arguments");
    }
    ((Args *)r->args.contents)[r->nargs] = (Args){.kind = kind, .src = offset / 4, .first = first, .instances = instances};
    return r->nargs++;
}

uint64_t bgn_args_dispatch(BgnRec *r, id<MTLComputeCommandEncoder> e, WGPUBuffer b, uint64_t offset) {
    bgn_args_flush(r); /* a run of draw arguments must stay contiguous */
    uint32_t i = add(r, 3, offset, r->device->limits.maxComputeWorkgroupsPerDimension, 0);
    check(r->device, e, b->mtl, r->args, i, 1);
    return i * sizeof(Args);
}

uint64_t bgn_args_draw(BgnRec *r, WGPUBuffer b, uint64_t offset, bool indexed, uint64_t first, uint64_t instances) {
    if (r->run_src != b->mtl) bgn_args_flush(r);
    uint32_t base = bgn_feature(r->device, WGPUFeatureName_IndirectFirstInstance) ? ANY_BASE : 0;
    uint32_t i = add(r, (indexed ? 5 : 4) | base, offset, first, instances);
    if (!r->run) { r->run_src = b->mtl; r->run_first = i; }
    r->run++;
    return i * sizeof(Args);
}

void bgn_args_flush(BgnRec *r) {
    if (!r->run) return;
    if (!r->check) @autoreleasepool {
        if (!r->before) r->before = [NSMutableArray new];
        if (!r->before.count) [r->before addObject:[r->device->mq commandBufferWithUnretainedReferences]];
        r->check = [r->before.lastObject computeCommandEncoderWithDispatchType:MTLDispatchTypeConcurrent];
    }
    check(r->device, r->check, r->run_src, r->args, r->run_first, r->run);
    r->run = 0;
    r->run_src = nil;
}

void bgn_args_end(BgnRec *r) {
    bgn_args_flush(r);
    if (r->check) { [r->check endEncoding]; r->check = nil; }
}

void bgn_rec_split(BgnRec *r) {
    bgn_rec_close(r);
    bgn_args_end(r);
    r->wrote_indirect = r->waited = false;
    @autoreleasepool {
        id<MTLCommandBuffer> old = r->cb;
        for (NSUInteger i = 0; i < r->groups.count; i++) [old popDebugGroup];
        if (!r->before) r->before = [NSMutableArray new];
        [r->before addObject:old];
        r->cb = [r->device->mq commandBufferWithUnretainedReferences];
        r->cb.label = old.label;
        for (NSString *name in r->groups) [r->cb pushDebugGroup:name];
    }
}
