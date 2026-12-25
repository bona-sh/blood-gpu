# blood-gpu Benchmarks & Methodology

This document records the exact hardware, compiler toolchains, benchmark methodology, **Round 1 → Final** optimization progression, head-to-head results against **Rust `wgpu 31.0.1` + `naga 31.0.1`**, and what does and does not translate to real-world game frame times.

> [!NOTE]
> These figures come from an earlier version of the code. Later fixes changed what some of it does: the shader writers and readers now handle more or refuse, and the C library checks handles and buffers and copies its recorded commands. Some figures got faster and some slower: the HLSL and GLSL writers have been rewritten to give right results, no longer reuse buffers, and take about six times as long as the versions in sections 3 and 4. Current ones are in the [README](../README.md#benchmarks).

---

## 1. Test Environment & Methodology

| Parameter | Value |
|---|---|
| **Machine / SoC** | Apple M4 Max (`aarch64-apple-darwin`) |
| **CPU** | 16 cores |
| **GPU** | 40-core Apple M4 Max GPU (`MTLGPUFamilyApple9`, Metal 4) |
| **Memory** | 128 GB Unified LPDDR5X (546 GB/s theoretical peak bandwidth) |
| **Blood Compiler** | `blood 0.0.19 (#54f5e63e)`, `-O3` release mode |
| **C Compiler** | Apple Clang (`cc -O3 -std=c11`) |
| **Rust Baseline** | `wgpu = "=31.0.1"`, `wgpu-core = "=31.0.1"`, `wgpu-types = "=31.0.1"`, `naga = "=31.0.1"` (`opt-level = 3`, `lto = "thin"`, `codegen-units = 1`) |

### Measurement Methodology
- **Blood microbenchmarks (`blood bench`)**: Run in `-O3` release mode with warmup batches and median / p95 nanoseconds-per-iteration + peak RSS reporting.
- **Differential & Head-to-Head (`oracle/`)**: Compares Rust `wgpu 31.0.1` directly against `blood-gpu`'s compiled release binary (`wgpu_api.main`) and live C11 consumer (`cabi_consumer.c` compiled with `cc -O3` against a fresh `libblood_gpu.dylib`). Every run asserts `0` differential mismatches (`118/118` texture formats, `46/46` vertex formats, `29/29` default limits, `2,250/2,250` fixed and fuzzed validation vectors).
- **Live Metal GPU (`pkg/wgpu_hal_metal` & `oracle/src/metal_gpu.rs`)**: Measures both **GPU-only timestamped execution** (`MTLCommandBuffer.GPUEndTime - GPUStartTime`) for hardware-limit benchmarks (SAXPY bandwidth, FMA TFLOP/s, batched 1080p render) and **wall-clock end-to-end submit+wait** latency so synchronous driver overhead is never hidden.

Run the current benchmarks on your machine with:

```sh
./scripts/bench-all.sh
```

---

## 2. Head-to-Head vs. Rust `wgpu 31.0.1` (Apple M4 Max)

### CPU API, Validation & Command Encoding

| Benchmark | Rust `wgpu 31.0.1` | `blood-gpu` (Blood native) | `blood-gpu` (C11 `libblood_gpu.dylib`) | Speedup vs. Rust |
|---|---:|---:|---:|---:|
| **Format lookup (49 core, 5M ops)** | 2.57–3.38 ns/op (`389.5M/s`) | **0.470 ns/op** (`2,127M/s`) | **0.235 ns/op** (`4,263M/s`) | **7.19×** (Blood) / **10.9×–14.4×** (C11) |
| **Format lookup (all 118, 5M ops)** | 2.82–3.25 ns/op (`354.8M/s`) | **0.634 ns/op** (`1,578M/s`) | — | **5.12×** |
| **Draw encode — per-call (200k draws)** | 24.61–26.52 ns (`37.7M–40.6M/s`) | **1.64 ns** (`610.0M/s`) | **3.42 ns** (`292.8M/s`) | **15.01×** (Blood) / **7.76×** (C11) |
| **Draw encode — multi-draw (200k structs)** | 24.61–26.52 ns (`37.7M–40.6M/s`) | — | **0.875 ns** (`1,142.9M/s`) | **30.3×** (C11 `DrawMulti`) |
| **Draw encode — batch (200k draws)** | 24.61–26.52 ns (`37.7M–40.6M/s`) | **0.46 ns** (`2,183.8M/s`) | **0.285 ns** (`3,508.8M/s`) | **53.75×** (Blood) / **93.0×** (C11) |

*Note on C11 per-call draw encoding:* Each of the 200,000 calls in `cabi_consumer.c` crosses the real C dynamic-library ABI boundary into `wgpuRenderPassEncoderDraw`, performs generation + open-pass + pipeline-bound validation via a single 64-byte cache-line load (`draw_ready_handle`), writes a 16-byte command packet via a bump pointer, and commits exact draw accounting into Blood on `wgpuRenderPassEncoderEnd`.

---

## 3. Round 1 → Final Optimization Progression

Earlier measurements (local files that aren't in this repo) compared against the final `-O3` measurements on the same Apple M4 Max:

| Subsystem / Benchmark | Round 1 Baseline | Final Optimized | Speedup | Key Technique |
|---|---:|---:|---:|---|
| `wgpu_types.texture_format_info_lookup` | 6.99 ns | **1.59 ns** (enum) / **0.90 ns** (packed) | **4.4× / 7.8×** | Bit-packed 64-bit LUT replacing branchy `match` |
| `wgpu_types.texture_format_block_and_srgb` | 5.31 ns | **0.92 ns** (packed) | **5.8×** | Single LUT load + shift/mask |
| `wgpu_types.webgpu_c_abi_roundtrip` | 2.86 ns | **2.48 ns** (`1.24 ns` ID-only) | **1.2×–2.3×** | Compact `@repr(C)` layout |
| `naga_hlsl_glsl.glsl_parse_suite` | 21.80 µs | **7.27 µs** (`260.3 MB/s`) | **3.0×** | Reusable parser workspace + zero-copy byte scans |
| `naga_hlsl_glsl.hlsl_emit_suite` | 12.78 µs | **3.27 µs** (`971.4 MB/s`) | **3.9×** | Direct `Bytes` emission buffer, pre-sized arenas |
| `naga_hlsl_glsl.glsl_emit_suite` | 12.71 µs | **3.66 µs** (`1,097.7 MB/s`) | **3.5×** | Eliminated intermediate string allocations |
| `naga_hlsl_glsl.wgsl_emit_suite` | 10.26 µs | **2.53 µs** (`1,088.7 MB/s`) | **4.1×** | Fused writer passes |
| `wgpu_hal.dx12_cpu_pool_alloc_free` | 248.1 ns | **161.5 ns** (`63.95 ns` batch) | **1.5× / 3.9×** | Bitset free-list + batched pool ops |
| `wgpu_hal.dx12_general_heap_alloc_free` | 856.0 ns | **273.3 ns** (`191.4 ns` batch) | **3.1× / 4.5×** | Segregated size-class free lists |
| `wgpu_hal.noop_tape_encode` | 103.3 ns | **29.83 ns** | **3.5×** | Flat packed command words |

---

## 4. Full Subsystem Microbenchmarks (`blood bench -O3`)

| Package | Benchmark | Median | p95 | Throughput / Notes | Peak RSS |
|---|---|---:|---:|---|---:|
| `wgpu_core` | `bench_hub_lookup` | **1.03 ns** | 1.03 ns | O(1) generational slot validation | 1.8 MiB |
| `wgpu_core` | `bench_tracker_buffer_transition` | **2.10 ns** | 2.95 ns | Barrier synthesis per transition | 1.7 MiB |
| `wgpu_core` | `bench_tracker_texture_complex_transition` | **2.98 ns** | 3.01 ns | Subresource mip/layer tracking | 1.8 MiB |
| `wgpu_core` | `bench_draw_indexed_encoding` | **2.71 ns** | 2.71 ns | Validated indexed draw | 1.9 MiB |
| `wgpu_core` | `bench_draw_call_encoding` | **4.79 ns** | 4.83 ns | Validated non-indexed draw | 1.9 MiB |
| `wgpu_core` | `bench_compute_dispatch_encoding` | **17.19 ns** | 17.32 ns | Validated compute dispatch | 2.1 MiB |
| `naga_ir` | `bench_layouter_100_types` | **156.6 ns** | 164.8 ns | 100-type layout pass | 1.8 MiB |
| `naga_ir` | `bench_compactor_pure_in_place` | **102.6 ns** | 152.5 ns | In-place IR compaction | 1.9 MiB |
| `naga_ir` | `bench_typifier_500_exprs` | **1.04 µs** | 1.06 µs | 500-expression type resolution | 1.9 MiB |
| `naga_wgsl` | `bench_wgsl_frontend_small_full` | **2.94 µs** | 2.96 µs | Lex + parse + lower (reused) | 2.0 MiB |
| `naga_wgsl` | `bench_wgsl_frontend_medium_compute_full` | **14.91 µs** | 15.11 µs | Medium compute shader | 2.2 MiB |
| `naga_wgsl` | `bench_wgsl_large_pbr_full` | **55.92 µs** | 58.27 µs | Full multi-function PBR shader | 2.6 MiB |
| `naga_valid` | `bench_validate_into_vertex_fragment` | **94.86 ns** | 95.34 ns | Zero-alloc reusable validator | 1.8 MiB |
| `naga_valid` | `bench_validate_into_compute_complex` | **177.0 ns** | 182.1 ns | Complex compute shader | 1.8 MiB |
| `naga_valid` | `bench_validate_into_large_16fn_module` | **515.1 ns** | 524.9 ns | 16-function module | 1.8 MiB |
| `naga_msl` | `bench_emit_vertex_msl_reused` | **1.62 µs** | 1.63 µs | Vertex shader → MSL | 2.1 MiB |
| `naga_msl` | `bench_emit_fragment_msl_reused` | **1.59 µs** | 1.59 µs | Fragment shader → MSL | 2.1 MiB |
| `naga_msl` | `bench_emit_compute_msl_reused` | **1.78 µs** | 1.79 µs | Compute shader → MSL | 2.0 MiB |
| `naga_msl` | `bench_emit_30_shader_suite_reused` | **30.52 µs** | 30.57 µs | **1.02 µs/shader** across 30 shaders | 2.4 MiB |
| `naga_spv` | `bench_spv_encode_reused` / `large_encode` | **0.66 µs** / **3.26 µs** | — | **3.14 GB/s** / **4.54 GB/s** | 2.2 MiB |
| `naga_spv` | `bench_spv_verify_reused` / `large_verify` | **0.53 µs** / **1.77 µs** | — | **3.91 GB/s** / **8.34 GB/s** | 2.2 MiB |
| `naga_spv` | `bench_spv_decode_reused` / `large_decode` | **1.24 µs** / **3.82 µs** | — | **1.67 GB/s** / **3.87 GB/s** | 2.4 MiB |
| `wgpu_hal_vulkan` | `bench_fast_cmd_stream_256cmds` | **74.55 ns** | 75.97 ns | **0.29 ns/cmd** packet stream | 1.6 MiB |
| `wgpu_hal_vulkan` | `bench_sync2_barrier_batch64` | **28.72 ns** | 28.81 ns | `14.33 ns` uniform 64-barrier batch | 1.7 MiB |
| `wgpu_hal_vulkan` | `bench_tlsf_alloc_free_batch64` | **281.4 ns** | 283.2 ns | **4.4 ns/op** GPU sub-allocator | 1.6 MiB |

*For reference*, Rust `naga 31.0.1` on the oracle's 24-shader corpus (100 iterations) measured `30.09 µs/shader` (`16.99 MB/s`) for WGSL parse+validate and `70.91 µs/shader` (`7.21 MB/s`) for the full 4-backend (MSL+SPIR-V+HLSL+GLSL) pipeline.

---

## 5. Live Apple M4 Max Metal GPU Results

### `pkg/wgpu_hal_metal` (`live_gpu_benchmarks_report`)

| Benchmark | Measured Result | Details |
|---|---|---|
| Compute dispatch (sync unretained submit+wait) | **186.38 µs/dispatch** | Includes full macOS kernel submit + completion wake |
| Compute dispatch (pipelined 256 separate CBs) | **23.44 µs/dispatch** | Amortizes completion wait across 256 in-flight CBs |
| Compute dispatch (concurrent batched, 1,024×) | **0.75 µs/dispatch** wall (`0.33 µs` GPU) | Single `MTLDispatchTypeConcurrent` encoder |
| 1M `float4` SAXPY (12 MiB traffic, untracked private) | **543.26 GB/s** (`90.54 GFLOP/s`, `23.16 µs` GPU) | Later runs exceed the 546 GB/s DRAM peak because the data fits in on-chip cache |
| 1M `float4` FMA-4096 (1.07 GFLOP/dispatch) | **10.73 TFLOP/s** (`100.05 µs` GPU) | Sustained FP32 ALU throughput |
| Live Metal draw encode — Direct lock-free FFI (10k) | **17.32M draws/s** | Individual `drawPrimitives:` calls |
| Live Metal draw encode — Cached-IMP stream (10k) | **24.33M draws/s** | Flat Blood stream flushed in 1 FFI call |
| Live Metal draw encode — `MTLParallelRenderCommandEncoder` (100k) | **20.32M draws/s** | 12 worker encoders into 1 pass |
| Live Metal draw encode — Lock-free MT CommandBuffers (240k) | **29.76M draws/s** | 12 P-cores encoding independent CBs |
| Live Metal draw encode — GPU-driven ICB lowering (65,536 draws) | **658.65M draws/s** | CPU writes draw args + GPU compute populates ICB + 1 execute |
| Live Metal draw encode — Pre-encoded ICB replay | **31,903M draws/s** | `executeCommandsInBuffer:` replay |
| 1920×1080 offscreen render (sync unretained, 256 tris) | **238.63 µs** (**4,191 FPS**) | RGBA8 + TBDR memoryless Depth32F |
| 1920×1080 offscreen render (zero-copy 16-pass batch) | **16.72 µs** wall (**59,791 FPS**; `16.42 µs` GPU) | Eliminates per-pass submit latency |

### Rust `wgpu 31.0.1` Oracle Live Metal Reference (`oracle/src/metal_gpu.rs`)

| Workload (Single-Dispatch End-to-End Sync + Readback) | Rust `wgpu 31.0.1` | Correctness |
|---|---:|---|
| 1M SAXPY (`N=1,048,576`, includes sync + readback) | 0.265 ms (`47.42 GB/s` effective) | `err = 0.0e0` |
| 4M SAXPY (`N=4,194,304`, includes sync + readback) | 0.528 ms (`95.27 GB/s` effective) | `err = 0.0e0` |
| Workgroup reduction (`262,144 u32s`) | 0.205 ms | `sum = 12,976,064` (exact) |
| 256×256 triangle render + readback | 0.160 ms (`6,239 FPS`) | `FNV-1a = 0x26c852ec2ad5d53d` |
| 512×512 depth + 100-quad instanced render + readback | 0.163 ms (`6,140 FPS`) | `FNV-1a = 0x7879f28c0118e838` |

*Methodology note:* The Rust oracle's SAXPY numbers time a **single** dispatch including host-side command buffer submission and GPU→CPU completion wait (~180–200 µs fixed floor), whereas `wgpu_hal_metal`'s SAXPY benchmark times GPU-side execution over a 64-dispatch concurrent batch on private untracked buffers. That is partly on-chip cache speed, not a DRAM figure.

---

## 6. Real-World Game Impact vs. Fixed GPU Silicon Limits

It is critical to separate **CPU-side API overhead** from **GPU hardware execution** when interpreting these numbers.

### Where `blood-gpu` Translates Directly to Real Game Gains
1. **CPU-bound, draw-call-heavy scenes (frame-time headroom):**
   - Encoding 50,000 draw calls on the CPU takes ~1.3 ms in Rust `wgpu-core 31.0.1` vs. about **0.17 ms** via `libblood_gpu.dylib` per-call C11 FFI. The two do different work: Rust's time includes validating and replaying the pass, and Blood's library doesn't send its draws to a GPU yet. We haven't measured frame times in a game. The scenes that could gain are dense ones (foliage, cityscapes, complex 2D/UI batches, editor viewports).
2. **Reduced micro-stutter & allocation jitter (p99 / p99.9 frame times):**
   - LIFO-recycled 64-byte pass slabs, generational flat-array hubs, and zero-allocation reusable shader compiler workspaces eliminate per-frame allocator churn. Peak RSS stays at **1.6–2.6 MiB** per subsystem.
3. **Faster shader translation on load and hot-reload:**
   - Validating IR in `~0.1–0.5 µs` and emitting MSL or SPIR-V in `~1–4 µs` per shader makes the Naga front/middle/backend stage a small part of the cost of asset hot-reload and level streaming.

### What Remains Bounded by Fixed Silicon & OS Drivers
1. **GPU memory bandwidth (546 GB/s on M4 Max):**
   - Once a frame is bandwidth-bound (G-buffer writes, volumetric fog, full-screen post-processing, large compute sweeps), GPU execution time is identical across Blood, Rust, C++, and Swift. The SAXPY benchmark is small enough to run partly from cache, so it says little about this limit.
2. **Shader ALU, rasterization & ray-tracing throughput:**
   - Fragment shader cost, vertex transform rate, overdraw, and ray-tracing traversal execute on the same 40 GPU cores via the same Metal/Vulkan/DX12 hardware pipelines.
3. **OS shader compiler & pipeline state object (PSO) creation:**
   - Although `naga_msl` emits MSL in ~1.6 µs, Apple's `MTLLibrary` / Metal compiler (`air-lld`) and Vulkan/DX12 driver PSO compilers still take milliseconds for cold pipelines unless cached via `MTLBinaryArchive` / Vulkan `VkPipelineCache`.
4. **Display compositor & synchronous wait floors:**
   - VSync cadence (`16.67 ms` @ 60 Hz, `8.33 ms` @ 120 Hz), `CAMetalLayer` drawable pacing, and synchronous submit+wait latency (`~186 µs`) are properties of the OS graphics stack, not the WebGPU library.
