# blood-gpu

A standalone, pure-[Blood](https://github.com/anomalyco/blood) implementation of the **WebGPU (`wgpu 31.0.1`)** runtime and **Naga (`naga 31.0.1`)** multi-language shader compiler, shipping both native Blood workspace packages and a drop-in C11 **`webgpu.h` + `libblood_gpu.dylib`** shared library.

- **100% Differential Parity with Rust `wgpu 31.0.1`**: `118/118` texture formats, `46/46` vertex formats, `100%` default limits, and `2,250/2,250` fuzzed validation vectors verified against Rust `wgpu 31.0.1` with **0 mismatches**.
- **Full Naga 31.0.1 Shader Pipeline**: WGSL, GLSL 450, and SPIR-V frontends; zero-allocation IR validator; MSL, SPIR-V, HLSL (SM 5.1/6.x), GLSL (Core/ES), and WGSL backends.
- **Multi-Backend Hardware Abstraction Layer (HAL)**: Live Apple Silicon **Metal** backend (ObjC/Metal bridge verified under `MTL_DEBUG_LAYER=1`), **Vulkan 1.3** (Sync2 + TLSF allocator + packetized command streams), **Direct3D 12**, **OpenGL ES**, and deterministic **Noop** HAL.
- **Drop-In C11 ABI (`148` `wgpu*` exports)**: Relocatable `@rpath/libblood_gpu.dylib` + clean `-std=c11 -Wall -Wextra` `webgpu.h` usable from **C, C++, Rust, Zig, Swift, or Blood** with zero dependency on any specific game engine.

---

## Architecture

```text
+------------------------------------------------------------------------------+
|  Consumers:  Blood apps (pkg/blood_gpu)  |  C / C++ / Rust / Zig (webgpu.h)  |
+------------------------------------+-----------------------------------------+
                                     |
+------------------------------------v-----------------------------------------+
|  pkg/wgpu_api  —  Public WebGPU API + 148-export webgpu.h C ABI              |
|                   (libblood_gpu.dylib = wgpu_fast_cabi.c + Blood core cdylib)|
+------------------------------------+-----------------------------------------+
                                     |
+------------------------------------v-----------------------------------------+
|  pkg/wgpu_core —  Generational Hub (O(1) handles), State Trackers,           |
|                   Command Encoding, Resource Barriers, Validation            |
+------------------+-----------------------------------+-----------------------+
                   |                                   |
+------------------v-----------------+  +--------------v-----------------------+
|  Naga 31.0.1 Shader Compiler       |  |  Hardware Abstraction Layer (HAL)    |
|  - pkg/naga_ir_core + pkg/naga_ir  |  |  - pkg/wgpu_hal_metal (Live Apple    |
|  - pkg/naga_wgsl    (WGSL 1.0 in)  |  |    Silicon Metal + ICB + TBDR)       |
|  - pkg/naga_valid   (IR validator) |  |  - pkg/wgpu_hal_vulkan (Vk 1.3/TLSF) |
|  - pkg/naga_msl     (MSL out)      |  |  - pkg/wgpu_hal (DX12, GLES, Noop)   |
|  - pkg/naga_spv     (SPIR-V in/out)|  +--------------------------------------+
|  - pkg/naga_hlsl_glsl (HLSL/GLSL/  |
|                        WGSL)       |
+------------------+-----------------+
                   |
+------------------v-----------------------------------------------------------+
|  pkg/wgpu_types_core + pkg/wgpu_types  —  118 TextureFormats, 46 VertexFmts, |
|                                           61 Limits, Bitflags, C ABI Layouts |
+------------------------------------------------------------------------------+
|  oracle/  —  Rust wgpu 31.0.1 + naga 31.0.1 Differential & Benchmark Suite   |
+------------------------------------------------------------------------------+
```

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the full 15-package dependency graph, capability boundaries, and memory/command-stream design.

---

## Measured Benchmarks (Apple M4 Max vs. Rust `wgpu 31.0.1`)

All measurements taken on an **Apple M4 Max** (16 CPU cores, 40-core `MTLGPUFamilyApple9` GPU, 128 GB unified LPDDR5X at 546 GB/s peak, macOS arm64) comparing `blood 0.0.19` (`-O3`), Apple Clang (`-O3 -std=c11`), and Rust `wgpu = "=31.0.1"` + `naga = "=31.0.1"` (`--release`, `opt-level = 3`, thin LTO).

### 1. CPU-Side API, Encoding, Validation & Shader Translation

| Workload | Rust `wgpu 31.0.1` | `blood-gpu` | Speedup |
|---|---:|---:|---:|
| Format metadata lookup (49 core, 5M ops) | 2.57–3.38 ns/op | **0.47 ns/op** (Blood) / **0.235 ns/op** (C11 ABI) | **7.2× / 10.9×–14.4×** |
| Format metadata lookup (all 118 formats, 5M ops) | 2.82–3.25 ns/op | **0.634 ns/op** (Blood) | **5.1×** |
| Render pass draw encode, per-call (200k draws) | 40.6M draws/s (24.6 ns) | **610.0M draws/s** (Blood) / **292.8M draws/s** (C11 FFI) | **15.0× / 7.8×** |
| Render pass draw encode, multi-draw (200k structs) | 40.6M draws/s | **1,142.9M draws/s** (C11 `DrawMulti`) | **30.3×** |
| Render pass draw encode, batched (200k draws) | 40.6M draws/s | **2,183.8M draws/s** (Blood) / **3,508.8M draws/s** (C11) | **53.7× / 93.0×** |
| `wgpu_core` O(1) Hub lookup / Buffer barrier | — | **1.03 ns** / **2.10 ns** | — |
| `naga_valid` IR validation (reused workspace) | — | **94.9 ns** (vert/frag) – **515.1 ns** (16-fn module) | — |
| `naga_msl` emission (30-shader suite, reused) | 30.1 µs parse+val / 70.9 µs 4-out | **1.02 µs/shader** MSL (`30.5 µs` for 30 shaders) | — |
| `naga_spv` binary encode / verify / decode | — | **3.1–4.5 GB/s** / **3.9–8.3 GB/s** / **1.7–3.9 GB/s** | — |

### 2. Live Apple M4 Max Metal GPU Execution (`pkg/wgpu_hal_metal`)

| GPU Workload | Measured Performance | Notes |
|---|---:|---|
| 1M-element `float4` SAXPY (12 MiB traffic) | **543.26 GB/s** (`23.16 µs` GPU) | **99.5%** of Apple M4 Max 546 GB/s LPDDR5X peak |
| 1M-element `float4` FMA-4096 (1.07 GFLOP/dispatch) | **10.73 TFLOP/s** (`100.05 µs` GPU) | Compute-bound FP32 silicon throughput |
| Concurrent batched compute dispatch (1,024×) | **0.75 µs/dispatch** wall (`0.33 µs` GPU) | Single `MTLDispatchTypeConcurrent` encoder |
| Live Metal draw encoding (CPU direct / stream / MT) | **17.3M / 24.3M / 29.8M draws/s** | Real `drawPrimitives:` calls into Metal |
| GPU-driven ICB lowering / pre-encoded ICB replay | **658.7M / 31,903M draws/s** | `MTLIndirectCommandBuffer` on Apple M4 Max |
| 1920×1080 offscreen render (RGBA8 + memoryless D32F) | **4,191 FPS** sync / **59,791 FPS** batched | `16.42 µs` GPU per 1080p pass |

> **Honest CPU vs. GPU Silicon Boundary:** The 5×–93× speedups above are **CPU-side** wins (API validation, handle lookup, state tracking, command encoding, and shader IR translation). They directly reduce render-thread frame time, unlock higher draw-call budgets, and eliminate shader-translation/allocation stutter (1.6–2.6 MiB RSS per subsystem). They **do not** make the GPU silicon itself faster: once a workload is bound by GPU DRAM bandwidth (546 GB/s), shader ALU throughput, raster fill-rate, or VSync presentation, both `blood-gpu` and Rust `wgpu` hit the exact same hardware ceiling. See [docs/BENCHMARKS.md](docs/BENCHMARKS.md) for full methodology, Round 1 → Final progression, and workload-by-workload details.

---

## Quickstart

### Prerequisites

- **Blood compiler** (`blood 0.0.19+`) and **Clang 16+** (`cc`)
- **macOS 15+ (Apple Silicon)** for the live Metal GPU backend (or Linux arm64/x86-64 for non-Metal targets)
- **Rust toolchain (`cargo`)** only if running the `oracle/` differential verifier against Rust `wgpu 31.0.1`

### Build, Test & Verify

```sh
# 1. Type-check all 15 packages in the workspace
blood check --all-errors

# 2. Run release tests across the workspace
blood test --release

# 3. Build distributable dist/lib/libblood_gpu.dylib + dist/include/webgpu.h
#    and run the live C11 consumer smoke test (cc -O3)
./scripts/build-dist.sh

# 4. Run the full verification gate (check + lint + Metal debug tests + native tests + dist + Rust oracle)
./scripts/verify-all.sh

# 5. Run all Blood + Metal + Rust oracle benchmarks
./scripts/bench-all.sh

# 6. Run the Rust wgpu 31.0.1 differential oracle standalone
cd oracle && cargo test --release && cargo run --release -- diff
```

All scripts honor `BLOOD_DB` (passing `--db "$BLOOD_DB"` to `blood`) for isolated parallel runs:

```sh
BLOOD_DB=.blood/db-ci ./scripts/build-dist.sh
```

---

## Consuming `blood-gpu`

### Option A: As a Native Blood Package

Add `blood_gpu` (or any individual crate like `naga_wgsl`, `naga_msl`, `wgpu_core`) to your `package.blood`:

```blood
Package {
    name: "my_renderer"
    deps: [
        Dep {
            name: "blood_gpu"
            source: .Git { url: "https://github.com/julionav/blood-gpu", tag: "v0.1.0", path: "pkg/blood_gpu" }
            caps: [.Stdio, .Env, .Clock]
            allow_ffi: true
        }
    ]
}
```

### Option B: As a Drop-In C11 Shared Library (`libblood_gpu.dylib` + `webgpu.h`)

Run `./scripts/build-dist.sh` to produce self-contained, relocatable artifacts in `dist/`:

```text
dist/
├── include/
│   ├── webgpu.h               # Umbrella C11 header (148 wgpu* exports)
│   └── webgpu_blood_core.h    # Compiler-emitted Blood core FFI declarations
└── lib/
    ├── libblood_gpu.dylib     # Public library (@rpath/libblood_gpu.dylib, re-exports core)
    └── libblood_gpu_core.dylib
```

Compile and link from C, C++, Rust, or Zig:

```sh
cc -O3 -std=c11 main.c \
    -Idist/include \
    -Ldist/lib -lblood_gpu \
    -Wl,-rpath,@executable_path/../lib \
    -o my_app
```

```c
#include "webgpu.h"
#include <assert.h>

int main(void) {
    assert(blood_thread_enter() == 0);
    uint64_t instance = wgpuCreateInstance(0, 0);
    uint64_t adapter  = wgpuInstanceRequestAdapter(instance, 2 /* Metal */, 0);
    uint64_t device   = wgpuAdapterRequestDevice(adapter, 0);
    uint64_t queue    = wgpuDeviceGetQueue(device);
    /* ... encode commands, submit, release ... */
    wgpuQueueRelease(queue);
    wgpuDeviceRelease(device);
    wgpuAdapterRelease(adapter);
    wgpuInstanceRelease(instance);
    blood_thread_leave();
    return 0;
}
```

See [docs/INTEGRATION.md](docs/INTEGRATION.md) for Blood manifest details, replacing `libwgpu_native.dylib` in existing C/Rust/Zig engines (such as `zomi_gpu_hal`), threading requirements (`blood_thread_enter`/`leave`), and `rpath` packaging.

---

## Documentation

- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — Workspace layout, 15-package graph, Naga IR pipeline, HAL backends, and zero-copy C ABI architecture
- [docs/INTEGRATION.md](docs/INTEGRATION.md) — Integrating as a Blood dependency or replacing `libwgpu_native.dylib` via `dist/`
- [docs/BENCHMARKS.md](docs/BENCHMARKS.md) — Hardware specs, methodology, Round 1 → Final progression, and CPU vs. GPU silicon analysis

## License

Dual-licensed under either **MIT** or **Apache-2.0**, at your option. See [LICENSE](LICENSE).
