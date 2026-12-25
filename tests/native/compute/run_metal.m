/* Runs compute shaders that are already Metal code, and prints for each the line run.c prints:
 *   run_metal INPUT CASE.metal...
 * INPUT is a file with the words of buffer 0. The results go to buffer 1, and buffer 24 holds the sizes of both, which is
 * where the `blood-gpu` command puts them. The entry point is `main_`. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

enum { OUTPUT_WORDS = 1024, SIZES_SLOT = 24 };

static NSString *run(id<MTLDevice> device, id<MTLCommandQueue> queue, id<MTLBuffer> input, NSString *path) {
    NSError *error = nil;
    NSString *source = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:&error];
    MTLCompileOptions *options = [MTLCompileOptions new];
    options.languageVersion = MTLLanguageVersion3_1;
    id<MTLLibrary> library = source ? [device newLibraryWithSource:source options:options error:&error] : nil;
    id<MTLFunction> function = [library newFunctionWithName:@"main_"];
    id<MTLComputePipelineState> pipeline = function ? [device newComputePipelineStateWithFunction:function error:&error] : nil;
    if (!pipeline) {
        NSString *what = error.localizedDescription ?: @"no function main_";
        for (NSString *line in [what componentsSeparatedByString:@"\n"])
            if ([line containsString:@"error:"]) return [@"error: " stringByAppendingString:line];
        return [@"error: " stringByAppendingString:[what stringByReplacingOccurrencesOfString:@"\n" withString:@" | "]];
    }
    id<MTLBuffer> output = [device newBufferWithLength:OUTPUT_WORDS * 4 options:MTLResourceStorageModeShared];
    uint32_t sizes[2] = {(uint32_t)input.length, (uint32_t)output.length};
    id<MTLCommandBuffer> commands = [queue commandBuffer];
    id<MTLComputeCommandEncoder> encoder = [commands computeCommandEncoder];
    [encoder setComputePipelineState:pipeline];
    [encoder setBuffer:input offset:0 atIndex:0];
    [encoder setBuffer:output offset:0 atIndex:1];
    [encoder setBytes:sizes length:sizeof sizes atIndex:SIZES_SLOT];
    /* The command makes each workgroup variable an argument, which reads as zero when it gets no memory. */
    NSUInteger shared = [source componentsSeparatedByString:@", threadgroup "].count - 1;
    for (NSUInteger i = 0; i < shared; i++) [encoder setThreadgroupMemoryLength:1024 atIndex:i];
    [encoder dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    [encoder endEncoding];
    [commands commit];
    [commands waitUntilCompleted];
    if (commands.error) return [@"error: " stringByAppendingString:commands.error.localizedDescription];

    const uint32_t *words = output.contents;
    uint64_t hash = 14695981039346656037ull;
    unsigned nonzero = 0;
    NSMutableString *shown = [NSMutableString new];
    for (unsigned i = 0; i < OUTPUT_WORDS; i++) {
        for (unsigned b = 0; b < 32; b += 8) hash = (hash ^ (words[i] >> b & 255)) * 1099511628211ull;
        if (words[i]) nonzero++, [shown appendFormat:@" %u=%08x", i, words[i]];
    }
    return [NSString stringWithFormat:@"ok hash=%016llx nz=%u%@", hash, nonzero, shown];
}

int main(int argc, const char **argv) {
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        id<MTLCommandQueue> queue = [device newCommandQueue];
        NSData *words = argc > 1 ? [NSData dataWithContentsOfFile:@(argv[1])] : nil;
        if (!queue || !words) return fprintf(stderr, "usage: run_metal INPUT CASE.metal...\n"), 2;
        id<MTLBuffer> input = [device newBufferWithBytes:words.bytes length:words.length options:MTLResourceStorageModeShared];
        for (int i = 2; i < argc; i++) {
            @autoreleasepool {
                NSString *path = @(argv[i]);
                printf("%s %s\n", path.lastPathComponent.stringByDeletingPathExtension.UTF8String, run(device, queue, input, path).UTF8String);
                fflush(stdout);
            }
        }
    }
    return 0;
}
