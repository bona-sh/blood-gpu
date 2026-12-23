<p align="center"><img src="assets/blood-gpu-hero.png" alt="blood-gpu" width="100%"></p>

<h3 align="center">wgpu and naga, rewritten in Blood and checked against the originals.</h3>

<p align="center">
  <a href="LICENSE"><img alt="License: MIT or Apache-2.0" src="https://img.shields.io/badge/license-MIT%20%2F%20Apache--2.0-blue"></a>
  <img alt="Target: wgpu and naga 31.0.1" src="https://img.shields.io/badge/target-wgpu%20%2F%20naga%2031.0.1-8a2be2">
  <img alt="Blood 0.0.19" src="https://img.shields.io/badge/Blood-0.0.19-c1121f">
  <img alt="Metal: live" src="https://img.shields.io/badge/Metal-live%20on%20hardware-2ea44f">
  <a href="#verification"><img alt="0 differential mismatches" src="https://img.shields.io/badge/differential%20mismatches-0-2ea44f"></a>
</p>

<p align="center">
  <a href="#verification">Verification</a> ·
  <a href="#benchmarks">Benchmarks</a> ·
  <a href="#status">Status</a> ·
  <a href="#quickstart">Quickstart</a> ·
  <a href="#use-it">Use it</a> ·
  <a href="#architecture">Architecture</a>
</p>

`blood-gpu` is a from-scratch implementation of the `wgpu 31.0.1` runtime and the `naga 31.0.1` shader compiler in [Blood](https://github.com/anomalyco/blood). It has 15 packages, about 151,000 lines of Blood, and no dependency on the Rust code it reimplements.

- **WGSL to pixels on Apple Silicon.** Blood parses, validates and translates the shader, then runs it on Metal. A test triangle matches Rust `wgpu` **bit for bit** across all 262,144 framebuffer bytes.
- **A shader compiler 5–6× faster than Rust `naga`.** WGSL goes in; MSL, SPIR-V, HLSL and GLSL come out.
- **An oracle, not a promise.** The repo pins the real Rust crates and compares answers with them. One command reruns everything.

> [!IMPORTANT]
> This is a young project. The shader compiler and the Metal backend are real and usable today. The C library is **not yet connected to the GPU**, and Vulkan, DX12 and GLES don't talk to a real driver yet. See [Status](#status) before you build on it.

## Verification

```sh
./scripts/verify-all.sh
```

That script is the whole gate: type check, lint, tests, C library build and Rust comparison. It passes from a clean clone of commit `0693cff` on an Apple M4 Max.

### Against Rust `wgpu` and `naga` 31.0.1

The [`oracle/`](oracle/) crate depends on the exact upstream versions, asks both implementations the same questions, and fails on any difference.

| Compared | Result |
|---|---:|
| Default limits | **29 / 29** |
| Texture formats: block size, components, sRGB, compression, aspects | **118 / 118** |
| Vertex formats | **46 / 46** |
| Validation decisions, fixed and fuzzed | **2,250 / 2,250** |
| WGSL shaders accepted or rejected identically | **48 / 48** |
| Blood-emitted MSL accepted by Apple's compiler | **28 / 28** |

The last row runs `xcrun -sdk macosx metal -std=metal3.1 -Wall -Werror -c` on every valid shader in the corpus.

### On the GPU

The same WGSL runs through `naga_wgsl → naga_valid → naga_msl → wgpu_hal_metal` in Blood and through Rust `wgpu`, on the same M4 Max.

| Workload | Rust `wgpu` | `blood-gpu` |
|---|---|---|
| SAXPY, 1,048,576 elements | max error `0.0` | max error `0.0` |
| 256×256 RGB triangle, FNV-1a hash | `0x26c852ec2ad5d53d` | `0x26c852ec2ad5d53d` |
| Center / corner pixel | `[127,63,65,255]` / `[0,0,0,255]` | identical |

### Inside Blood

| Gate | What passes |
|---|---|
| `blood check --all-errors` | All 15 packages |
| `blood lint` | All 15 packages, with style advisories remaining |
| `blood test --release` | **996 tests** |
| Apple's Metal API validation (`MTL_DEBUG_LAYER=1`) | 51 tests with **no errors or warnings**: compute, render, MSAA, MRT, queries, argument buffers, ray tracing, mesh shaders, BC1/ASTC, indirect command buffers |
| Zero-allocation proofs, `@budget(max_heap_allocs: 0)` | Hot paths in `wgpu_types`, `wgpu_core`, `naga_valid`, `naga_msl` and the Vulkan allocator |
| Malformed SPIR-V | 5,000 mutations; the fast and full verifiers must agree on each |
| WGSL fuzzing | 3,000+ inputs |
| GPU memory allocator | 10,000 operations checked by a brute-force O(N²) overlap oracle |
| `wgpu_core` state machines | 448 seeded cases with `blood test --release --seeds 64 pkg/wgpu_core` (the gate runs 8 seeds per test) |
| C library | 148 `wgpu*` exports, header clean under `-std=c11 -Wall -Wextra`, live C11 consumer |

### What this doesn't prove

- The 2,250 validation vectors test the rules in [`pkg/wgpu_api`](pkg/wgpu_api/). `pkg/wgpu_core` has its own tests but isn't compared with Rust yet.
- The W3C WebGPU conformance suite hasn't been run.
- GPU parity covers the two workloads above, not every feature.

## Benchmarks

Apple M4 Max, release builds, commit `0693cff`. Each headline comes from one oracle run. The last column is the spread of three more runs from a clean clone, so you can see what holds up.

### Shader compiler

| Per shader | Rust `naga` | `blood-gpu` | Speedup | Three reruns |
|---|---:|---:|---:|---:|
| WGSL parse + validate | 29.14 µs | **4.79 µs** | **6.1×** | 6.0–6.5× |
| WGSL → MSL | 38.32 µs | **7.13 µs** | **5.4×** | 5.4–5.9× |
| WGSL → MSL + SPIR-V + HLSL + GLSL | 63.73 µs | **11.82 µs** | **5.4×** | 5.4–5.7× |

The oracle times 24 shaders for Rust and 8 for Blood, with similar average sizes. We also ran Rust on Blood's 8 shaders and the lead held at roughly 5.9×, 5.5× and 5.5×; that check isn't in the repo yet. Blood reuses its buffers between shaders, while Rust uses `naga`'s standard one-shot calls.

### Command recording and format tables

These ratios are large partly because **the two sides do different work**. Read them as the speed of Blood's hot loops, not as a whole-engine speedup.

| Workload | Rust `wgpu` | `blood-gpu` | Ratio | Three reruns |
|---|---:|---:|---:|---:|
| Draw, one Blood call each | 41.8 M/s | **740.9 M/s** | 17.7× | 18.6–19.1× |
| Draw, one C call each | 41.8 M/s | **569.8 M/s** (1.75 ns) | 13.6× | 13.3–13.7× |
| Draw, Blood batch | 41.8 M/s | **2,326.7 M/s** | 55.7× | 51.8–56.2× |
| Draw, C `DrawMulti` | 41.8 M/s | **2,298.9 M/s** | 55.0× | 52.9–56.0× |
| Draw, C `DrawBatch` | 41.8 M/s | **7,407.4 M/s** | 177.3× | 154–162× |
| Format table sweep, 49 formats, Blood | 2.496 ns | **0.136 ns** | 18.4× | 16.7–18.3× |
| Format table sweep, 118 formats, Blood | 2.734 ns | **0.217 ns** | 12.6× | 12.8–13.1× |
| Format table sweep, 49 formats, C | 2.496 ns | **0.118 ns** | 21.1× | 19.7–20.4× |

- **Draws:** Rust's time includes `finish()`, where `wgpu-core` validates and replays the pass on its no-op device. Blood's C and `wgpu_api` recorders check the handle and pipeline, write a 16-byte packet, and add up the counts. For a heavier path, `wgpu_core`'s validated draw takes 4.67 ns, excluding `finish`.
- **Batches:** the batch rows make one call for 200,000 draws. Rust makes 200,000 calls.
- **Formats:** Blood and C sweep a packed table in an unrolled loop, and the C row is a single library call. Rust makes one ordinary `wgpu-types` query at a time.

### Subsystems

Medians from one `./scripts/bench-all.sh` run:

| Subsystem | Result |
|---|---:|
| SPIR-V verify / encode / decode, large module | 8.30 / 5.15 / 4.04 GB/s |
| GLSL emit | 1.09 GB/s |
| MSL emit, 30-shader suite | 1.04 µs per shader |
| IR validation, vertex + fragment module | 99.5 ns |
| `wgpu_core` validated indexed draw | 2.80 ns |
| Vulkan TLSF allocator, fragmented churn | 2.58 ns per operation |
| Vulkan Sync2 translation, uniform batch | 0.23 ns per barrier |

### Live Metal

The range across three runs of the `wgpu_hal_metal` benchmark:

| Workload | Result |
|---|---:|
| Concurrent compute, 1,024 dispatches | 0.47–0.56 µs per dispatch |
| 1M-element SAXPY, 12 MiB of traffic | 563–617 GB/s |
| FP32 multiply-add | 11.7–12.2 TFLOP/s |
| Direct draw encoding into Metal | 13–16 M draws/s |
| GPU-driven indirect command buffers | 660–767 M draws/s |
| 1080p offscreen pass, 256 triangles, GPU time | 16.1–20.4 µs |

SAXPY exceeds the chip's 546 GB/s memory bandwidth because its small working set can be served from on-chip cache. It isn't a DRAM figure.

### What this means in a real game

**Where it can help**

- **Shader loading and hot reload.** Translating to MSL saves about 32 µs per shader, or roughly 32 ms per 1,000 shaders. Apple's own compile step still follows and usually costs much more.
- **CPU-bound scenes with many draws.** At 24 ns each, recording 50,000 draws costs Rust `wgpu` about 1.2 ms per frame. That is the budget a faster recorder can win back.
- **Steadier frame times.** Allocation-free hot paths remove one source of stutter. We haven't measured 1% or 0.1% lows in a game yet.
- **Apple hardware features.** The Metal backend exposes memoryless tile attachments, indirect command buffers, mesh shaders and ray tracing directly.

**Where it can't**

- **Metal's own encoding cost.** Direct draws run at 13–16 M/s, or 60–75 ns each. That outweighs the recording cost in either library, so batching and indirect command buffers matter more.
- **GPU-bound frames.** A heavy 4K fragment shader runs on the same silicon at the same speed. In the end-to-end tests above, neither library was consistently faster.

More detail is in [docs/BENCHMARKS.md](docs/BENCHMARKS.md), which records an earlier round, so its figures differ from these.

## Status

| Component | State | What that means |
|---|---|---|
| Naga: WGSL, GLSL and SPIR-V in; MSL, SPIR-V, HLSL, GLSL and WGSL out | ✅ **Working** | WGSL → MSL is compared with Rust and Apple's compiler; other paths have their own tests |
| Metal | ✅ **Live on hardware** | Compute, render, ray tracing and mesh shaders run under Apple's API validation |
| Noop | ✅ **Working** | Deterministic CPU reference for headless tests |
| `wgpu_core` | 🟡 **Tested, not wired in** | Validation, state tracking and barriers work; its commands don't drive Metal yet |
| C library, `libblood_gpu` | 🟡 **CPU side only** | Handles, validation, recording and buffer copies work; `wgpuQueueSubmit` doesn't run GPU work |
| Vulkan 1.3 | 🟠 **No driver yet** | Translation, allocator and barriers are tested without a Vulkan driver |
| Direct3D 12, OpenGL ES / WebGL2 | 🟠 **No driver yet** | Translation, allocators and state cache are tested against recording mocks |

**Next:** connect the C library and `wgpu_core` to Metal, add real driver bindings for Vulkan, DX12 and GLES, and run the W3C conformance suite.

## Quickstart

You need an Apple Silicon Mac, [Blood 0.0.19](https://github.com/anomalyco/blood), Xcode with its Metal toolchain, and Rust for the oracle.

```sh
git clone https://github.com/julionav/blood-gpu
cd blood-gpu

./scripts/build-dist.sh               # build the C library and CLI into dist/
dist/bin/blood-gpu --live-metal-diff  # run WGSL on your GPU, print hashes and timings
dist/bin/blood-gpu --bench-naga       # time the shader compiler
```

| Command | What it does |
|---|---|
| `./scripts/verify-all.sh` | Runs the full verification gate |
| `./scripts/bench-all.sh` | Runs every benchmark, including the Rust comparison |
| `cd oracle && cargo run --release -- diff` | Compares formats, limits and validation with Rust |
| `cd oracle && cargo run --release -- e2e` | Compares shaders and live GPU output with Rust |

## Use it

### From Blood

The shader packages are pure Blood and need no capabilities. Add the ones you want to `package.blood`:

```blood
Package {
    name: "shader_tool"
    entry: "shader_tool.main"
    caps: [.Stdio]
    deps: [
        Dep {
            name: "naga_wgsl"
            source: .Git {
                url: "https://github.com/julionav/blood-gpu"
                rev: "0693cff9cb4faf71f2db4da27b23c574ce7c00d4"
                path: "pkg/naga_wgsl"
            }
        }
        Dep {
            name: "naga_msl"
            source: .Git {
                url: "https://github.com/julionav/blood-gpu"
                rev: "0693cff9cb4faf71f2db4da27b23c574ce7c00d4"
                path: "pkg/naga_msl"
            }
        }
    ]
}
```

Then translate WGSL to Metal in `main.blood`:

```blood
namespace shader_tool

pub fn main() -> u8 needs { std.sys.Stdio } {
    let wgsl = "@compute @workgroup_size(64) fn main() {}"
    let module = naga_wgsl.parse_str(wgsl) catch { _ => return 1 }
    let out = naga_msl.write_string(
        module,
        naga_msl.default_options(),
        naga_msl.default_pipeline_options(),
    ) catch { _ => return 2 }
    let _ = try { std.sys.Stdio.write_out(std.bytes.of_str(out.source))? } catch { _ => return 3 }
    0
}
```

```sh
blood pkg lock && blood run
```

This example skips IR validation; add `naga_valid` for untrusted shaders. To see WGSL running on Metal, read [`pkg/blood_gpu/metal_e2e.blood`](pkg/blood_gpu/metal_e2e.blood).

### From C, C++, Rust or Zig

`./scripts/build-dist.sh` produces `libblood_gpu.dylib`, `libblood_gpu_core.dylib` and `webgpu.h`. Ship both libraries side by side.

```c
#include "webgpu.h"
#include <assert.h>

int main(void) {
    assert(blood_thread_enter() == 0);              /* once per calling thread */

    uint64_t instance = wgpuCreateInstance(0, 0);
    uint64_t adapter  = wgpuInstanceRequestAdapter(instance, 2 /* Metal */, 0);
    uint64_t device   = wgpuAdapterRequestDevice(adapter, 0);

    /* usage = 0 is invalid: you get a null handle, and the scope records why */
    wgpuDevicePushErrorScope(device, 0);
    wgpu_api_WgpuBufferDescriptorC bad = { .size = 64, .usage = 0 };
    assert(wgpuDeviceCreateBuffer(device, &bad) == 0);
    assert(wgpuDevicePopErrorScope(device) == 1);   /* validation error */

    wgpuDeviceRelease(device);
    wgpuAdapterRelease(adapter);
    wgpuInstanceRelease(instance);
    blood_thread_leave();
    return 0;
}
```

```sh
cc -O3 -std=c11 main.c -Idist/include -Ldist/lib -lblood_gpu \
   -Wl,-rpath,"$PWD/dist/lib" -o my_app
```

Before you link it:

- **It isn't a drop-in for `wgpu-native` yet.** Function names follow `webgpu.h`, but handles are `uint64_t` and many signatures differ, so existing code needs changes.
- **It doesn't render yet.** Use it to try the API, validation and recording, not to ship frames.
- **Record passes from one thread.** The C pass recorder has no locking.

Rust, Zig and CMake build snippets are in [docs/INTEGRATION.md](docs/INTEGRATION.md).

## Architecture

```mermaid
flowchart LR
    WGSL([WGSL]) --> F[naga_wgsl<br/>parse] --> V[naga_valid<br/>validate]
    V --> M[naga_msl] --> H[wgpu_hal_metal] --> GPU([Apple GPU])
    V --> S[naga_spv<br/>SPIR-V]
    V --> G[naga_hlsl_glsl<br/>HLSL · GLSL · WGSL]
    C[wgpu_core<br/>validation · tracking] -.next.-> H
    A[wgpu_api<br/>C library] -.next.-> C
```

Solid lines work today; dotted lines are the next connections to make.

| Package | Lines | Tests | Role |
|---|---:|---:|---|
| [`wgpu_types_core`](pkg/wgpu_types_core/) | 377 | 1 | Shared enums, limits and usage flags |
| [`wgpu_types`](pkg/wgpu_types/) | 10,778 | 133 | Packed format tables, limits, copy math, C layouts |
| [`naga_ir_core`](pkg/naga_ir_core/) | 263 | 1 | Shared shader IR |
| [`naga_ir`](pkg/naga_ir/) | 12,340 | 54 | Layout, type inference, constant evaluation, compaction |
| [`naga_wgsl`](pkg/naga_wgsl/) | 11,935 | 93 | WGSL parser and lowering |
| [`naga_valid`](pkg/naga_valid/) | 14,407 | 259 | IR validator |
| [`naga_msl`](pkg/naga_msl/) | 11,703 | 64 | Metal output |
| [`naga_spv`](pkg/naga_spv/) | 14,692 | 42 | SPIR-V reader, verifier and writer |
| [`naga_hlsl_glsl`](pkg/naga_hlsl_glsl/) | 14,315 | 72 | GLSL parser; HLSL, GLSL and WGSL output |
| [`wgpu_core`](pkg/wgpu_core/) | 12,690 | 51 | Handles, state tracking, barriers, validation |
| [`wgpu_hal`](pkg/wgpu_hal/) | 14,279 | 119 | Direct3D 12, OpenGL ES and Noop backends |
| [`wgpu_hal_metal`](pkg/wgpu_hal_metal/) | 9,042 | 37 | Metal backend, over a small Objective-C bridge |
| [`wgpu_hal_vulkan`](pkg/wgpu_hal_vulkan/) | 15,046 | 48 | Vulkan 1.3 backend and memory allocator |
| [`wgpu_api`](pkg/wgpu_api/) | 5,760 | 8 | Public API and C library, with a C fast path for recording |
| [`blood_gpu`](pkg/blood_gpu/) | 3,543 | 14 | WGSL-to-Metal pipeline and command-line tool |

Three ideas run through the code:

- **Handles are generation-tagged integers.** Stale handles are rejected with one slot check instead of reference counting.
- **Compiler stages keep their memory.** Reusing the same buffers for each shader keeps hot paths allocation-free.
- **Authority is explicit.** Twelve packages declare no capabilities at all. Only `wgpu_hal_metal`, `wgpu_api` and `blood_gpu` can reach the host.

[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) covers the internals.

## License

Licensed under either MIT or Apache-2.0, at your option. See [LICENSE](LICENSE).
