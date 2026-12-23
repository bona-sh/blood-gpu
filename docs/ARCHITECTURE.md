# blood-gpu Architecture

`blood-gpu` is a standalone, modular implementation of the **WebGPU (`wgpu 31.0.1`)** runtime and **Naga (`naga 31.0.1`)** shader compiler written in Blood. It is organized as a single 15-package Blood workspace (`workspace.blood`) with strict layered dependencies, explicit capability boundaries, and a drop-in C11 `webgpu.h` ABI.

---

## 1. Workspace & Package Graph (15 Packages)

All packages live under `pkg/` and compile together in `workspace.blood`:

| Layer | Package | LOC (`.blood`) | Tests | Role |
|---|---|---:|---:|---|
| **Core Contracts** | `pkg/wgpu_types_core` | 377 | 1 | Frozen core enums, structs, `Limits`, `Extent3d`, usage bitmasks |
| | `pkg/naga_ir_core` | 263 | 1 | Frozen shared Naga IR `Module`, `Handle`, `ShaderStage`, `Scalar`, `Expression` |
| **Types** | `pkg/wgpu_types` | 10,778 | 133 | All 118 `TextureFormat`s (packed 64-bit LUT), 46 `VertexFormat`s, 61 `Limits`, bitflags, transfer math, C ABI structs |
| **Shader Compiler (Naga 31.0.1)** | `pkg/naga_ir` | 12,340 | 54 | `UniqueArena`, `Layouter` (std140/std430/WGSL alignment), `Typifier`, `ConstEval`, IR `Compactor` |
| | `pkg/naga_wgsl` | 11,933 | 93 | WGSL 1.0 + wgpu extension lexer, parser, name resolver, and IR lowering with reusable scratch `Frontend` |
| | `pkg/naga_valid` | 14,357 | 259 | Zero-allocation reusable IR `Validator` (24B `CompactType`, 64-bit packed keys, single-pass expression/stmt/interface checks) |
| | `pkg/naga_msl` | 11,703 | 64 | Metal Shading Language backend (namer, analysis, bounds checks, MSL 2.x/3.x writer) |
| | `pkg/naga_spv` | 14,692 | 42 | SPIR-V binary reader, structural verifier, and writer |
| | `pkg/naga_hlsl_glsl` | 14,315 | 72 | GLSL 450 frontend; HLSL (SM 5.1/6.x), GLSL (Core/ES), and WGSL writers |
| **HAL** | `pkg/wgpu_hal` | 14,279 | 119 | HAL traits/abstractions + Direct3D 12 (CPU descriptor pool, general heap, root sig, barriers), OpenGL ES (state cache), and Noop tape HAL |
| | `pkg/wgpu_hal_metal` | 9,042 | 37 | Live Apple Silicon Metal HAL + Objective-C/ARC bridge (`metal_bridge.m`): unretained CBs, concurrent compute, cached-IMP render streams, `MTLParallelRenderCommandEncoder`, `MTLIndirectCommandBuffer`, TBDR memoryless depth |
| | `pkg/wgpu_hal_vulkan` | 15,046 | 48 | Vulkan 1.3 HAL: Sync2 (`VK_KHR_synchronization2`) batched barrier lowering, TLSF GPU memory allocator, packetized command streams |
| **Runtime & API** | `pkg/wgpu_core` | 12,690 | 51 | Generational `HubStorage` (`O(1)` alive validation), `BufferTracker` / `TextureTracker` barrier synthesis, binding model, command encoder, full WebGPU validation |
| | `pkg/wgpu_api` | 5,760 | 8 | Public WebGPU API, `148`-export C ABI (`cabi.blood` + `csrc/wgpu_fast_cabi.c` + `include/webgpu.h`), NDJSON differential protocol (`protocol.blood`) |
| **Umbrella** | `pkg/blood_gpu` | 44 | 1 | Unified umbrella package wiring all 14 internal packages for single-`Dep` Blood consumers |

Total: **~147.6k LOC** of Blood + Objective-C/C11 bridges (~151.8k LOC total), **883** Blood unit/integration/fuzz tests, and **109** `blood bench` microbenchmarks.

### Dependency & Capability Isolation

```text
               wgpu_types_core          naga_ir_core
              (caps: [])               (caps: [])
               /   |   \               /  |  |  |  \
              /    |    \             /   |  |  |   \
    wgpu_types  wgpu_core  wgpu_hal*  naga_ir ... naga_hlsl_glsl
    (caps: [])  (caps: [])            (all pure: caps: [])
                     \        |          /
                      \       |         /
                  wgpu_hal_metal   wgpu_api
                 (Metal FFI)      (C ABI + NDJSON)
                           \       /
                           blood_gpu
```

Pure algorithmic packages (`wgpu_types`, `wgpu_core`, `wgpu_hal`, `wgpu_hal_vulkan`, and all 6 `naga_*` crates) declare `caps: []` — zero ambient filesystem, network, clock, or FFI authority. Only `wgpu_hal_metal` (Apple Metal frameworks) and `wgpu_api` (`Stdio`, `Env`, `Clock`, `wgpu*` exports) request host capabilities.

---

## 2. Core Runtime Design (`wgpu_core` & `wgpu_types`)

### Packed Metadata Tables
All **118 `TextureFormat`s** (uncompressed, depth/stencil, multi-planar, BCn, ETC2/EAC, and full ASTC 4×4–12×12) and **46 `VertexFormat`s** are stored in flat bit-packed `u64` lookup tables (`block_copy_size`, `block_width`, `block_height`, `components`, `sRGB`, `color`/`depth`/`stencil`, `compressed`, `BCn`/`ASTC`/`multi-planar`). This eliminates branch-heavy `match` ladders on hot texture validation and copy-footprint paths, dropping lookup cost to **0.90 ns** in Blood and **0.235 ns** across C11.

### Generational Handle Hub (`HubStorage`)
Every GPU object (`Buffer`, `Texture`, `TextureView`, `Sampler`, `BindGroupLayout`, `BindGroup`, `PipelineLayout`, `ShaderModule`, `RenderPipeline`, `ComputePipeline`, `CommandEncoder`, `CommandBuffer`, `RenderBundle`, `QuerySet`, `Surface`) is addressed by a generation-tagged handle (`(index, generation)`). Validation checks a single flat slot entry in **1.03 ns**, rejecting stale, freed, or cross-type handles deterministically without reference-counting contention.

### Resource State Tracking & Barrier Synthesis
- `BufferTracker` and `TextureTracker` track per-resource and per-subresource (mip × array layer) usage transitions across render and compute passes.
- Simple whole-texture transitions hit a fast path (**2.10 ns** buffer, **2.98–3.23 ns** texture) and coalesce redundant transitions before emitting backend barriers (`MTLResourceUsage`, Vulkan `VkBufferMemoryBarrier2`/`VkImageMemoryBarrier2`, or DX12 `D3D12_RESOURCE_BARRIER`).

---

## 3. Shader Compiler Pipeline (`naga_*`)

`blood-gpu` mirrors `naga 31.0.1`'s IR-centric compiler design:

```text
  WGSL 1.0  ──▶ naga_wgsl ──────┐
  GLSL 450  ──▶ naga_hlsl_glsl ─┼─▶ naga_ir_core.Module ─▶ naga_valid ─┬─▶ naga_msl       (MSL)
  SPIR-V    ──▶ naga_spv ───────┘         ▲                            ├─▶ naga_spv       (SPIR-V)
                                          │                            ├─▶ naga_hlsl_glsl (HLSL)
                                    naga_ir                            ├─▶ naga_hlsl_glsl (GLSL)
                             (Layouter, Typifier,                      └─▶ naga_hlsl_glsl (WGSL)
                              ConstEval, Compactor)
```

Key architectural choices for low latency and zero GC/heap churn:
- **Reusable compiler workspaces**: `naga_wgsl.Frontend`, `naga_valid.Validator`, `naga_msl` writer, and `naga_spv` encoder/decoder retain their scratch arenas across compilations, achieving **0 heap allocations** in steady state and keeping peak RSS at **1.8–2.6 MiB**.
- **24-byte `CompactType` & generation-stamped scopes** in `naga_valid`: validates vertex/fragment shaders in **~95 ns** and 16-function modules in **~515 ns**.
- **Zero-RC 24-byte buffers**: Blood's value-owned `Vec<T>` and inline `str` (≤23 bytes inline) avoid atomic reference-count traffic during AST/IR traversal.

---

## 4. Hardware Abstraction Layer (HAL)

### Apple Silicon Metal (`pkg/wgpu_hal_metal`)
Targets live Apple Silicon hardware through a thin Objective-C ARC bridge (`metal_bridge.m`) linking `Metal`, `Foundation`, `QuartzCore`, and `CoreGraphics`:
- **Unretained command buffers** (`commandBufferWithUnretainedReferences`) to eliminate per-draw retain/release overhead.
- **Cached IMP command streams**: Blood records packed 64-bit command words into a flat buffer and flushes them in a single FFI crossing using cached Objective-C `IMP` function pointers.
- **Concurrent compute encoders** (`MTLDispatchTypeConcurrent`) with untracked `MTLResourceStorageModePrivate` buffers for sub-microsecond amortized compute dispatch (`0.75 µs` wall / `0.33 µs` GPU).
- **Multi-threaded & GPU-driven rendering**: Supports `MTLParallelRenderCommandEncoder`, lock-free multi-threaded command buffer recording across P-cores, and GPU-driven `MTLIndirectCommandBuffer` lowering & replay.
- **TBDR memoryless attachments**: Depth/stencil attachments marked `transient: true` use `MTLStorageModeMemoryless` + `MTLStoreActionDontCare`, avoiding DRAM traffic on Apple Silicon tile memory.

### Vulkan 1.3 (`pkg/wgpu_hal_vulkan`), DX12, GLES & Noop (`pkg/wgpu_hal`)
- **Vulkan 1.3**: Packetized command encoding (`0.29 ns/cmd` for 256-cmd batches), Sync2 batched barrier lowering (`14.3–28.7 ns` per 64-barrier batch), and a Two-Level Segregated Fit (**TLSF**) GPU sub-allocator (`4.4 ns/op`).
- **DX12**: CPU descriptor pool and general heap allocators, root signature compilation, and batched barrier translation.
- **GLES**: Redundant state-change filter cache and render-pass execution.
- **Noop**: Deterministic command-tape backend for headless CI, fuzzing, and host-side validation tests without a physical GPU.

---

## 5. Two-Layer C11 `webgpu.h` ABI (`dist/lib/libblood_gpu.dylib`)

`scripts/build-dist.sh` packages two cooperating shared libraries behind a single consumer-facing library (`libblood_gpu.dylib`) and header (`webgpu.h`):

1. **`libblood_gpu_core.dylib`** (compiled directly from `pkg/wgpu_api` via `blood build --release --emit cdylib --emit-header dist/include/webgpu_blood_core.h`):
   - Exports the complete WebGPU object lifecycle (`wgpuCreateInstance`, `wgpuAdapter*`, `wgpuDevice*`, `wgpuQueue*`, `wgpuBuffer*`, `wgpuTexture*`, `wgpuSampler*`, `wgpuShaderModule*`, `wgpu*Pipeline*`, `wgpuCommandEncoder*`, `wgpuRenderBundle*`, `wgpuQuerySet*`, `wgpuSurface*`) plus Blood commit hooks (`wgpuBloodCommitRenderPass`, `wgpuBloodCommitComputePass`, `wgpuBloodValidateEncoderOpen`, `wgpuBloodBundleGetDrawCount`).
2. **`libblood_gpu.dylib`** (compiled from `pkg/wgpu_api/csrc/wgpu_fast_cabi.c` with `-Wl,-reexport_library,libblood_gpu_core.dylib`):
   - Re-exports every symbol from `libblood_gpu_core.dylib` so consumers link only `-lblood_gpu`.
   - Provides a **lock-free, generation-checked, 64-byte cache-line-aligned** (`_Static_assert(sizeof(WgpuFastPass) == 64)`) bump-pointer command recorder for hot per-draw/per-dispatch calls (`wgpuRenderPassEncoderDraw`, `DrawIndexed`, `DrawMulti`, `DrawBatch`, `ComputePassEncoderDispatchWorkgroups`) and `O(1)` packed format metadata queries.
   - Uses LIFO slab recycling (zero `malloc`/page-fault churn across frames) and commits the exact command stream and draw/dispatch counts into Blood on `wgpuRenderPassEncoderEnd` / `wgpuComputePassEncoderEnd`.

---

## 6. Differential Oracle (`oracle/`)

The `oracle/` crate pins exact upstream crates (`wgpu = "=31.0.1"`, `wgpu-core = "=31.0.1"`, `wgpu-types = "=31.0.1"`, `naga = "=31.0.1"`) and verifies `blood-gpu` over an NDJSON protocol (`pkg/wgpu_api/protocol.blood`) and live C11 consumer binary (`pkg/wgpu_api/tests/cabi_consumer.c`):
- Checks `118/118` texture format descriptors, `46/46` vertex format sizes, and all `Limits` fields for exact equality.
- Runs `2,250` fuzzed positive & negative validation vectors across 11 subsystems (buffers, textures, samplers, bind group layouts, bind groups, pipeline layouts, render pipelines, copies, clears, compute/render passes, error scopes) and asserts identical accept/reject decisions (`0` mismatches).
- Executes head-to-head microbenchmarks and live Apple Metal GPU compute/render verification with FNV-1a framebuffer hashing.
