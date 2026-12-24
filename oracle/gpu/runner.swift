// Runs compiled shaders on the GPU, for `gpu_exec_diff.rs`.
// usage: runner <list>, where each line of <list> is "<file.metal>\t<entry point>".
// Prints one line for each: the 64 output words, then the 16 pixels of the storage texture, or an error.
import Foundation
import Metal

let dev = MTLCreateSystemDefaultDevice()!
let queue = dev.makeCommandQueue()!

func texture(_ format: MTLPixelFormat, _ type: MTLTextureType, mips: Int, layers: Int, _ usage: MTLTextureUsage) -> MTLTexture {
    let d = MTLTextureDescriptor()
    d.pixelFormat = format; d.textureType = type; d.width = 4; d.height = 4
    d.mipmapLevelCount = mips; d.arrayLength = layers; d.usage = usage; d.storageMode = .shared
    return dev.makeTexture(descriptor: d)!
}
func fill(_ t: MTLTexture, _ value: (Int, Int, Int) -> UInt32) {
    for layer in 0..<t.arrayLength {
        for mip in 0..<t.mipmapLevelCount {
            let n = 4 >> mip
            var px = (0..<n * n).map { value($0, mip, layer) }
            t.replace(region: MTLRegionMake2D(0, 0, n, n), mipmapLevel: mip, slice: layer, withBytes: &px, bytesPerRow: n * 4, bytesPerImage: 0)
        }
    }
}
let sampled = texture(.rgba8Unorm, .type2D, mips: 2, layers: 1, .shaderRead)
fill(sampled) { i, mip, _ in UInt32(i * 16 + 5) | UInt32(255 - i * 9) << 8 | UInt32(mip * 200 + 20) << 16 | 0xC000_0000 }
let layered = texture(.rgba8Unorm, .type2DArray, mips: 1, layers: 2, .shaderRead)
fill(layered) { i, _, layer in UInt32(i * 3 + layer * 100) | 0xFF00_0000 }
let depth = texture(.depth32Float, .type2D, mips: 1, layers: 1, .shaderRead)
fill(depth) { i, _, _ in (Float(i) / 16).bitPattern }
func sampler(_ compare: MTLCompareFunction?) -> MTLSamplerState {
    let d = MTLSamplerDescriptor()
    d.supportArgumentBuffers = true
    d.minFilter = .linear; d.magFilter = .linear; d.mipFilter = .linear
    if let c = compare { d.compareFunction = c }
    return dev.makeSamplerState(descriptor: d)!
}
let filtering = sampler(nil), comparison = sampler(.less)
let vertex = try! dev.makeLibrary(source: """
    #include <metal_stdlib>
    vertex metal::float4 full(uint i [[vertex_id]]) { return metal::float4(i == 1 ? 3 : -1, i == 2 ? 3 : -1, 0.25, 1); }
    """, options: nil).makeFunction(name: "full")!

func run(_ path: String, _ entry: String) -> String {
    let opts = MTLCompileOptions(); opts.languageVersion = .version3_1
    do {
        let lib = try dev.makeLibrary(source: String(contentsOfFile: path, encoding: .utf8), options: opts)
        guard let f = lib.makeFunction(name: entry) else { return "ERROR no function \(entry)" }
        let out = dev.makeBuffer(length: 256, options: .storageModeShared)!
        let sizes = dev.makeBuffer(length: 256, options: .storageModeShared)!
        let w = out.contents().bindMemory(to: UInt32.self, capacity: 64)
        let s = sizes.contents().bindMemory(to: UInt32.self, capacity: 64)
        for i in 0..<64 { w[i] = UInt32(i + 1); s[i] = 256 }
        let store = texture(.rgba8Unorm, .type2D, mips: 1, layers: 1, [.shaderRead, .shaderWrite])
        fill(store) { i, _, _ in UInt32(i) }
        let textures = [sampled, store, depth, layered], samplers = [filtering, comparison]
        // The binding arrays of `tex_binding_array`: two textures, then two samplers.
        let textureIds = dev.makeBuffer(length: 16, options: .storageModeShared)!
        let samplerIds = dev.makeBuffer(length: 16, options: .storageModeShared)!
        for i in 0..<2 {
            textureIds.contents().bindMemory(to: MTLResourceID.self, capacity: 2)[i] = [sampled, store][i].gpuResourceID
            samplerIds.contents().bindMemory(to: MTLResourceID.self, capacity: 2)[i] = filtering.gpuResourceID
        }
        let cb = queue.makeCommandBuffer()!
        if f.functionType == .fragment {
            let d = MTLRenderPipelineDescriptor()
            d.vertexFunction = vertex; d.fragmentFunction = f
            d.colorAttachments[0].pixelFormat = .rgba8Unorm; d.colorAttachments[0].writeMask = []
            let p = try dev.makeRenderPipelineState(descriptor: d)
            let pass = MTLRenderPassDescriptor()
            pass.colorAttachments[0].texture = texture(.rgba8Unorm, .type2D, mips: 1, layers: 1, .renderTarget)
            let e = cb.makeRenderCommandEncoder(descriptor: pass)!
            e.setRenderPipelineState(p)
            e.setFragmentBuffer(out, offset: 0, index: 0); e.setFragmentBuffer(sizes, offset: 0, index: 24)
            for (i, t) in textures.enumerated() { e.setFragmentTexture(t, index: i) }
            for (i, s) in samplers.enumerated() { e.setFragmentSamplerState(s, index: i) }
            e.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 3)
            e.endEncoding()
        } else {
            let p = try dev.makeComputePipelineState(function: f)
            let e = cb.makeComputeCommandEncoder()!
            e.setComputePipelineState(p)
            e.setBuffer(out, offset: 0, index: 0); e.setBuffer(sizes, offset: 0, index: 24)
            e.setBuffer(textureIds, offset: 0, index: 1); e.setBuffer(samplerIds, offset: 0, index: 2)
            e.useResources([sampled, store], usage: .read)
            for (i, t) in textures.enumerated() { e.setTexture(t, index: i) }
            for (i, s) in samplers.enumerated() { e.setSamplerState(s, index: i) }
            for i in 0..<4 { e.setThreadgroupMemoryLength(256, index: i) }
            let one = MTLSize(width: 1, height: 1, depth: 1)
            e.dispatchThreadgroups(one, threadsPerThreadgroup: one)
            e.endEncoding()
        }
        cb.commit()
        // A miscompiled loop may never end.
        let deadline = Date().addingTimeInterval(8)
        while cb.status != .completed && cb.status != .error && Date() < deadline { usleep(200) }
        if cb.status != .completed { return "ERROR GPU run failed (status \(cb.status.rawValue))" }
        var px = [UInt32](repeating: 0, count: 16)
        store.getBytes(&px, bytesPerRow: 16, from: MTLRegionMake2D(0, 0, 4, 4), mipmapLevel: 0)
        return ((0..<64).map { w[$0] } + px).map(String.init).joined(separator: " ")
    } catch {
        let lines = String(describing: error).split(separator: "\n")
        return "ERROR " + (lines.first { $0.contains("error:") } ?? lines.first ?? "compile failed")
    }
}

for line in try! String(contentsOfFile: CommandLine.arguments[1], encoding: .utf8).split(separator: "\n") {
    let a = line.split(separator: "\t").map(String.init)
    print(run(a[0], a[1]))
}
