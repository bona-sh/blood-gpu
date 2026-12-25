# blood-gpu Architecture

`blood-gpu` is a standalone, modular implementation of the **WebGPU (`wgpu 31.0.1`)** runtime and **Naga (`naga 31.0.1`)** shader compiler written in Blood. It is organized as a single 18-package Blood workspace (`workspace.blood`) with strict layered dependencies and explicit capability boundaries. It builds two C libraries: `libwgpu_native.dylib`, a drop-in for `wgpu-native` 29.0.1.1 on Apple silicon ([section 6](#6-the-drop-in-library-pkgwgpu_native)), and the older `libblood_gpu`, which has an API of its own and doesn't draw ([section 5](#5-two-layer-c11-webgpuh-abi-distliblibblood_gpudylib)).

---

## 1. Workspace & Package Graph (18 Packages)

All packages live under `pkg/` and compile together in `workspace.blood`:

| Layer | Package | Role |
|---|---|---|
| **Core Contracts** | `pkg/wgpu_types_core` | Frozen core enums, structs, `Limits`, `Extent3d`, usage bitmasks |
| | `pkg/naga_ir_core` | Frozen shared Naga IR `Module`, `Handle`, `ShaderStage`, `Scalar`, `Expression` |
| **Types** | `pkg/wgpu_types` | All 118 `TextureFormat`s (packed 64-bit LUT), 46 `VertexFormat`s, 61 `Limits`, bitflags, transfer math, C ABI structs |
| **Shader Compiler (Naga 31.0.1)** | `pkg/naga_ir` | `UniqueArena`, `Layouter` (std140/std430/WGSL alignment), `Typifier`, `ConstEval`, IR `Compactor` |
| | `pkg/naga_wgsl` | WGSL 1.0 + wgpu extension lexer, parser, name resolver, and IR lowering with reusable scratch `Frontend` |
| | `pkg/naga_valid` | Zero-allocation reusable IR `Validator` (32B `CompactType`, 64-bit packed keys, single-pass expression/stmt/interface checks) |
| | `pkg/naga_msl` | Metal Shading Language backend (namer, analysis, bounds checks, MSL 2.x/3.x writer) |
| | `pkg/naga_spv` | SPIR-V reader (partial), structural verifier, and writer |
| | `pkg/naga_hlsl_glsl` | GLSL 450 reader (partial); HLSL (SM 5.1/6.x), GLSL (Core/ES), and WGSL writers |
| | `pkg/naga_glsl` | GLSL 450 reader on the full IR, used by the drop-in library |
| | `pkg/naga_text` | Test tool: the MSL of a list of shaders, to compare with `naga` 29 |
| **HAL** | `pkg/wgpu_hal` | HAL traits/abstractions + Direct3D 12 (CPU descriptor pool, general heap, root sig, barriers), OpenGL ES (state cache), and Noop tape HAL |
| | `pkg/wgpu_hal_metal` | Live Apple Silicon Metal HAL + Objective-C/ARC bridge (`metal_bridge.m`): unretained CBs, concurrent compute, cached-IMP render streams, `MTLParallelRenderCommandEncoder`, `MTLIndirectCommandBuffer`, TBDR memoryless depth |
| | `pkg/wgpu_hal_vulkan` | Vulkan 1.3 HAL: Sync2 (`VK_KHR_synchronization2`) batched barrier lowering, TLSF GPU memory allocator, packetized command streams |
| **Runtime & API** | `pkg/wgpu_core` | Generational `HubStorage` (`O(1)` alive validation), `BufferTracker` / `TextureTracker` barrier synthesis, binding model, command encoder, full WebGPU validation |
| | `pkg/wgpu_api` | Public WebGPU API, `150`-export C ABI (`cabi.blood` + `csrc/wgpu_fast_cabi.c` + `include/webgpu.h`), NDJSON differential protocol (`protocol.blood`) |
| | `pkg/wgpu_native` | Drop-in `libwgpu_native.dylib`: shader service in Blood, Metal runtime in Objective-C (`csrc/`), the official headers (`include/`) |
| **Umbrella** | `pkg/blood_gpu` | WGSL-to-Metal pipeline (`ShaderCompiler`), live Metal checks and the `blood-gpu` command-line tool |

Line and test counts are in the [README](../README.md#architecture).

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

Pure algorithmic packages (`wgpu_types`, `wgpu_core`, `wgpu_hal`, `wgpu_hal_vulkan`, and all `naga_*` packages except the test tool `naga_text`) declare `caps: []` — zero ambient filesystem, network, clock, or FFI authority. Only five packages reach the host: `wgpu_hal_metal` (Apple's Metal frameworks), `wgpu_native` (the C functions of its Metal runtime, which `scripts/build-native.sh` links), `wgpu_api` (`Stdio`, `Env`, `Clock`, and the `wgpu*` exports), `blood_gpu` (`Stdio`, `Env`, `Clock`, and Metal through `wgpu_hal_metal`) and `naga_text` (`Stdio`, `Env`, `Fs`). The diagram leaves out `naga_glsl`, `naga_text` and `wgpu_native`.

---

## 2. Core Runtime Design (`wgpu_core` & `wgpu_types`)

### Packed Metadata Tables
All **118 `TextureFormat`s** (uncompressed, depth/stencil, multi-planar, BCn, ETC2/EAC, and full ASTC 4×4–12×12) and **46 `VertexFormat`s** are stored in flat bit-packed `u64` lookup tables (`block_copy_size`, `block_width`, `block_height`, `components`, `sRGB`, `color`/`depth`/`stencil`, `compressed`, `BCn`/`ASTC`/`multi-planar`). This eliminates branch-heavy `match` ladders on hot texture validation and copy-footprint paths, dropping lookup cost to about a nanosecond or less.

### Generational Handle Hub (`HubStorage`)
Every GPU object in `wgpu_core` (`Buffer`, `Texture`, `TextureView`, `Sampler`, `BindGroupLayout`, `BindGroup`, `PipelineLayout`, `ShaderModule`, `RenderPipeline`, `ComputePipeline`, `CommandEncoder`, `CommandBuffer`, `RenderBundle`, `QuerySet`) is addressed by a generation-tagged handle (`(index, generation)`). Validation checks a single flat slot entry in **1.03 ns**, rejecting stale, freed, or cross-type handles deterministically without reference-counting contention.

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
- **Reusable compiler workspaces**: `naga_wgsl.Frontend`, `naga_valid.Validator`, `naga_msl` writer, and `naga_spv` encoder/decoder retain their scratch arenas across compilations, achieving **0 heap allocations** in steady state and keeping peak RSS at **1.8–2.6 MiB**. The HLSL and GLSL writers of `naga_hlsl_glsl` build new text for each shader.
- **32-byte `CompactType` & generation-stamped scopes** in `naga_valid`: validates vertex/fragment shaders in **~95 ns** and 16-function modules in **~515 ns**.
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
   - Uses LIFO slab recycling (zero `malloc`/page-fault churn across frames) and copies the recorded packets and the draw/dispatch counts into Blood on `wgpuRenderPassEncoderEnd` / `wgpuComputePassEncoderEnd`.

---

## 6. The Drop-in Library (`pkg/wgpu_native`)

`scripts/build-native.sh` builds `libwgpu_native.dylib` with the 228 functions of `wgpu-native` 29.0.1.1. Two parts are linked into the one file and meet at the C interface in [`csrc/bgn_shader.h`](../pkg/wgpu_native/csrc/bgn_shader.h):

- **Shader service (Blood).** It reads WGSL, SPIR-V or GLSL into the full IR, validates it, reports the bindings and entry points, and writes MSL for a given pipeline layout and vertex format. The IR and the text follow `naga` 29, except where `naga` is wrong by the specification.
- **Metal runtime (Objective-C).** Objects, validation, error scopes, command recording, bindings, lazy clearing, mapping, queries, surfaces and submission. It doesn't use `wgpu_core` or `wgpu_hal_metal`.

`scripts/verify-native.sh` compares it with the official library; [`tests/native`](../tests/native) holds the programs.

---

## 7. Differential Oracle (`oracle/`)

The `oracle/` crate pins exact upstream crates (`wgpu = "=31.0.1"`, `wgpu-core = "=31.0.1"`, `wgpu-types = "=31.0.1"`, `naga = "=31.0.1"`) and verifies `blood-gpu` over an NDJSON protocol (`pkg/wgpu_api/protocol.blood`) and live C11 consumer binary (`pkg/wgpu_api/tests/cabi_consumer.c`):
- Checks `118/118` texture format descriptors, `46/46` vertex format sizes, and the 29 default limits for exact equality.
- Runs `2,250` fixed and fuzzed positive & negative validation vectors across 11 subsystems (buffers, textures, samplers, bind group layouts, bind groups, pipeline layouts, render pipelines, copies, clears, compute/render passes, error scopes) and asserts identical accept/reject decisions (`0` mismatches).
- Executes head-to-head microbenchmarks and live Apple Metal GPU compute/render verification with FNV-1a framebuffer hashing.
- Runs the shaders in `oracle/gpu/cases.txt` on the GPU as compiled by Rust `naga` and by Blood, and compares what they write (`cargo run --release -- e2e`).
