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

`blood-gpu` is a from-scratch implementation of the `wgpu 31.0.1` runtime and the `naga 31.0.1` shader compiler in [Blood](https://github.com/anomalyco/blood). It has 15 packages, about 153,000 lines of Blood, and no dependency on the Rust code it reimplements.

- **WGSL to pixels on Apple Silicon.** Blood parses, validates and translates the shader, then runs it on Metal. A test triangle matches Rust `wgpu` **bit for bit** across all 262,144 framebuffer bytes.
- **A shader compiler 4–5× faster than Rust `naga`.** WGSL goes in; MSL, SPIR-V, HLSL and GLSL come out. MSL is the most complete; [the others have gaps](#what-the-shader-compiler-refuses).
- **An oracle, not a promise.** The repo pins the real Rust crates and compares answers with them. One command reruns the checks and another the benchmarks.

> [!IMPORTANT]
> This is a young project. WGSL to Metal works today, on its own or through the Metal backend. The C library is **not yet connected to the GPU**, and Vulkan, DX12 and GLES don't talk to a real driver yet. See [Status](#status) before you build on it.

## Verification

```sh
./scripts/verify-all.sh
```

That script runs the type check, lint, tests, C library build and Rust comparison, including the GPU comparisons below. It passes from a clean clone on an Apple M4 Max.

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

The last row runs `xcrun -sdk macosx metal -std=metal3.1 -Wall -Werror -c` on every valid shader in the corpus. That shows the output compiles, not that it's right. The next section checks that.

### On the GPU

The same WGSL runs through `naga_wgsl → naga_valid → naga_msl → wgpu_hal_metal` in Blood and through Rust `wgpu`, on the same M4 Max.

| Workload | Rust `wgpu` | `blood-gpu` |
|---|---|---|
| SAXPY, 1,048,576 elements | max error `0.0` | max error `0.0` |
| 256×256 RGB triangle, FNV-1a hash | `0x26c852ec2ad5d53d` | `0x26c852ec2ad5d53d` |
| Center / corner pixel | `[127,63,65,255]` / `[0,0,0,255]` | identical |

The oracle also runs the 101 small shaders in [`oracle/gpu/cases.txt`](oracle/gpu/cases.txt) on the GPU, each compiled by Rust `naga` and by Blood, and compares the words they write. They cover arithmetic, control flow, WGSL built-ins, atomics, textures, workgroup memory and fragment shaders. No route gives a different result: Blood either matches Rust or refuses the shader.

| Route to the GPU | Same result | Refused |
|---|---:|---:|
| WGSL → Blood → MSL | **99** | 2 |
| WGSL → Blood → WGSL → Rust → MSL | **99** | 2 |
| WGSL → Blood → SPIR-V → Rust → MSL | **48** | 53 |
| WGSL → Blood → SPIR-V → Blood → MSL | **47** | 54 |
| WGSL → Rust → SPIR-V → Blood → MSL | **48** | 51 |

The last row leaves out the 2 shaders that Blood's WGSL reader refuses. For GLSL, 45 of the shaders Blood writes match when Rust reads them back and 48 when Blood does. Blood reads 47 of the ones Rust writes; it refuses the rest, mostly for calling built-in functions such as `dot`.

### Inside Blood

| Gate | What passes |
|---|---|
| `blood check --all-errors` | All 15 packages |
| `blood lint` | All 15 packages, with style advisories remaining |
| `blood test --release` | **1,012 tests** |
| Apple's Metal API validation (`MTL_DEBUG_LAYER=1`) | 58 tests with **no errors or warnings**: compute, render, MSAA, MRT, queries, argument buffers, ray tracing, mesh shaders, BC1/ASTC, indirect command buffers |
| Zero-allocation proofs, `@budget(max_heap_allocs: 0)` | Hot paths in `wgpu_types`, `wgpu_core`, `naga_valid`, `naga_msl` and the Vulkan allocator |
| Malformed SPIR-V | 5,000 mutations; the fast and full verifiers must agree on each |
| WGSL fuzzing | 3,000+ inputs |
| GPU memory allocator | 10,000 operations checked by a brute-force O(N²) overlap oracle |
| `wgpu_core` state machines | 448 seeded cases with `blood test --release --seeds 64 pkg/wgpu_core` (the gate runs 8 seeds per test) |
| C library | 150 `wgpu*` exports, header clean under `-std=c11 -Wall -Wextra`, live C11 consumer |

### What this doesn't prove

- The 2,250 validation vectors test the rules in [`pkg/wgpu_api`](pkg/wgpu_api/). `pkg/wgpu_core` has its own tests but isn't compared with Rust yet.
- The W3C WebGPU conformance suite hasn't been run.
- GPU parity covers the workloads above, not every feature. Interpolation modes are checked in the generated code, not in rendered pixels.
- HLSL output is only checked by tests on its text. No HLSL compiler has read it.
- Of the 192 WGSL files in `naga`'s own test suite, Blood accepts 120 and Apple's compiler accepts the MSL for 116 of them. The other 4 use more than 31 vertex attributes. `naga`'s suite isn't in this repo.
- The gate has only been run on macOS.

## Benchmarks

Apple M4 Max, release builds. The figures are the middle one of three runs, and the last column is the spread of all three. Other programs were running, so expect some variation.

### Shader compiler

| Per shader | Rust `naga` | `blood-gpu` | Speedup | Range |
|---|---:|---:|---:|---:|
| WGSL parse + validate | 29.03 µs | **5.51 µs** | **5.3×** | 5.2–5.5× |
| WGSL → MSL | 39.67 µs | **9.08 µs** | **4.4×** | 4.2–4.5× |
| WGSL → MSL + SPIR-V + HLSL + GLSL | 62.77 µs | **12.53 µs** | **5.0×** | 4.9–5.4× |

Both sides compile the same shaders: 28 for the first two rows, and for the last row the 12 that every Blood backend accepts. Blood reuses its buffers between shaders, while Rust uses `naga`'s standard one-shot calls.

### Command recording and format tables

These ratios are large partly because **the two sides do different work**. Read them as the speed of Blood's hot loops, not as a whole-engine speedup.

| Workload | Rust `wgpu` | `blood-gpu` | Ratio | Range |
|---|---:|---:|---:|---:|
| Draw, one Blood call each | 41.2 M/s | **785.0 M/s** | 19.1× | 18.4–20.1× |
| Draw, one C call each | 42.0 M/s | **500.0 M/s** (2.00 ns) | 11.9× | 11.5–11.9× |
| Draw, Blood batch | 41.2 M/s | **2,230.5 M/s** | 54.2× | 52.2–54.9× |
| Draw, C `DrawMulti` | 42.0 M/s | **639.0 M/s** | 15.2× | 14.1–18.6× |
| Draw, C `DrawBatch` | 42.0 M/s | **2,531.6 M/s** | 60.3× | 52.3–66.7× |
| Format table sweep, 49 formats, Blood | 2.520 ns | **0.143 ns** | 17.6× | 16.7–18.5× |
| Format table sweep, 118 formats, Blood | 2.709 ns | **0.215 ns** | 12.6× | 10.9–13.7× |
| Format table sweep, 49 formats, C | 2.569 ns | **0.126 ns** | 20.4× | 20.0–20.6× |

- **Draws:** the C rows include copying the recorded commands into the library when the pass ends. Rust's time includes `finish()`, where `wgpu-core` validates and replays the pass on its no-op device. Blood's C and `wgpu_api` recorders check the handle and pipeline, write a 16-byte packet, and add up the counts. For a heavier path, `wgpu_core`'s validated draw takes about 4.7 ns, excluding `finish`.
- **Batches:** the batch rows make one call for 200,000 draws. Rust makes 200,000 calls.
- **Formats:** Blood and C sweep a packed table in an unrolled loop, and the C row is a single library call. Rust makes one ordinary `wgpu-types` query at a time.

### Subsystems

Medians from one benchmark run per package. The `wgpu_core` and Vulkan rows are from an earlier run, and that code hasn't changed since:

| Subsystem | Result |
|---|---:|
| SPIR-V verify / encode / decode, large module | 8.89 / 5.12 / 2.65 GB/s |
| GLSL emit | 0.97 GB/s |
| MSL emit, 30-shader suite | 1.02 µs per shader |
| IR validation, vertex + fragment module | 97.9 ns |
| `wgpu_core` validated indexed draw | 2.80 ns |
| Vulkan TLSF allocator, fragmented churn | 2.58 ns per operation |
| Vulkan Sync2 translation, uniform batch | 0.23 ns per barrier |

### Live Metal

The range across three runs of the `wgpu_hal_metal` benchmark:

| Workload | Result |
|---|---:|
| Concurrent compute, 1,024 dispatches | 0.30–0.32 µs per dispatch |
| 1M-element SAXPY, 12 MiB of traffic | 993–1,028 GB/s |
| FP32 multiply-add | 14.0 TFLOP/s |
| Direct draw encoding into Metal | 16–19 M draws/s |
| GPU-driven indirect command buffers | 640–734 M draws/s |
| 1080p offscreen pass, 256 triangles, GPU time | 15.8–17.4 µs |

SAXPY exceeds the chip's 546 GB/s memory bandwidth because its small working set can be served from on-chip cache. It isn't a DRAM figure.

### What this means in a real game

**Where it can help**

- **Shader loading and hot reload.** Translating to MSL saves about 31 µs per shader, or roughly 31 ms per 1,000 shaders. Apple's own compile step still follows and usually costs much more.
- **CPU-bound scenes with many draws.** At 24 ns each, recording 50,000 draws costs Rust `wgpu` about 1.2 ms per frame. That is the budget a faster recorder can win back.
- **Steadier frame times.** Allocation-free hot paths remove one source of stutter. We haven't measured 1% or 0.1% lows in a game yet.
- **Apple hardware features.** The Metal backend exposes memoryless tile attachments, indirect command buffers, mesh shaders and ray tracing directly.

**Where it can't**

- **Metal's own encoding cost.** Direct draws run at 16–19 M/s, or 54–61 ns each. That outweighs the recording cost in either library, so batching and indirect command buffers matter more.
- **GPU-bound frames.** A heavy 4K fragment shader runs on the same silicon at the same speed. In the end-to-end tests above, neither library was consistently faster.

More detail is in [docs/BENCHMARKS.md](docs/BENCHMARKS.md), which records an earlier round, so its figures differ from these.

## Status

| Component | State | What that means |
|---|---|---|
| WGSL → MSL, WGSL → WGSL | ✅ **Working** | GPU results compared with Rust; gaps are listed below |
| WGSL → SPIR-V and GLSL | 🟡 **Partial** | Correct where it was compared; refuses shaders that call WGSL built-in functions |
| WGSL → HLSL | 🟡 **Partial, not compiled** | Same limits, and no HLSL compiler has checked the output |
| SPIR-V and GLSL in | 🟡 **Partial** | Arithmetic, control flow, buffers and functions; refuses most built-in functions, atomics and texture sampling |
| Metal | ✅ **Live on hardware** | Compute, render, ray tracing and mesh shaders run under Apple's API validation |
| Noop | ✅ **Working** | Deterministic CPU reference for headless tests |
| `wgpu_core` | 🟡 **Tested, not wired in** | Validation, state tracking and barriers work; its commands don't drive Metal yet |
| C library, `libblood_gpu` | 🟡 **CPU side only** | Handles, validation, recording and buffer copies work; `wgpuQueueSubmit` doesn't run GPU work |
| Vulkan 1.3 | 🟠 **No driver yet** | Translation, allocator and barriers are tested without a Vulkan driver |
| Direct3D 12, OpenGL ES / WebGL2 | 🟠 **No driver yet** | Translation, allocators and state cache are tested against recording mocks |

### What the shader compiler refuses

Refused shaders fail with a reason instead of producing code that does something else.

- **WGSL in:** `modf`, `frexp`, `arrayLength`, `atomicCompareExchangeWeak`, `r64uint` storage textures, `@blend_src` and `@interpolate(per_vertex)`. The list isn't complete; see the `naga` test-suite figure above.
- **SPIR-V, HLSL and GLSL out:** any call to a WGSL built-in function the backend has no code for, such as `dot`, `textureSample` or `atomicAdd`. About half of the 101 GPU shaders are refused for this.
- **SPIR-V in:** `sin` and most of GLSL.std.450, atomics, image sampling and queries, derivatives, row-major matrices, and variables with an initializer.
- **GLSL in:** built-in functions other than bit casts, comparisons, `not`, barriers and boolean `mix`; `continue` inside `switch`; array sizes and layout values that aren't plain numbers; row-major matrices.

Two WGSL attributes are accepted but have no effect: `@invariant` and `@early_depth_test`.

MSL output guards loops against running forever, but not in the way Rust `naga` does: Apple's compiler miscompiles up to 4% of random programs with `naga`'s guard.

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
                rev: "<commit>"
                path: "pkg/naga_wgsl"
            }
        }
        Dep {
            name: "naga_msl"
            source: .Git {
                url: "https://github.com/julionav/blood-gpu"
                rev: "<commit>"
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

Replace `<commit>` with the full 40-character commit you want. This example skips IR validation; add `naga_valid` for untrusted shaders. To see WGSL running on Metal, read [`pkg/blood_gpu/metal_e2e.blood`](pkg/blood_gpu/metal_e2e.blood).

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
- **A recorded pass can't be replayed yet.** Draw and dispatch counts are exact, but packed commands drop some fields, such as copy offsets. One draw takes fewer than 2²⁴ vertices and instances.
- **49 texture formats can be created.** All 118 can be queried. The library refuses the others.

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
| [`wgpu_types`](pkg/wgpu_types/) | 10,782 | 133 | Packed format tables, limits, copy math, C layouts |
| [`naga_ir_core`](pkg/naga_ir_core/) | 301 | 1 | Shared shader IR |
| [`naga_ir`](pkg/naga_ir/) | 12,366 | 54 | Layout, type inference, constant evaluation, compaction |
| [`naga_wgsl`](pkg/naga_wgsl/) | 12,349 | 93 | WGSL parser and lowering |
| [`naga_valid`](pkg/naga_valid/) | 14,494 | 260 | IR validator |
| [`naga_msl`](pkg/naga_msl/) | 12,095 | 64 | Metal output |
| [`naga_spv`](pkg/naga_spv/) | 14,984 | 43 | SPIR-V reader, verifier and writer |
| [`naga_hlsl_glsl`](pkg/naga_hlsl_glsl/) | 14,936 | 74 | GLSL parser; HLSL, GLSL and WGSL output |
| [`wgpu_core`](pkg/wgpu_core/) | 12,694 | 51 | Handles, state tracking, barriers, validation |
| [`wgpu_hal`](pkg/wgpu_hal/) | 14,283 | 119 | Direct3D 12, OpenGL ES and Noop backends |
| [`wgpu_hal_metal`](pkg/wgpu_hal_metal/) | 9,095 | 38 | Metal backend, over a small Objective-C bridge |
| [`wgpu_hal_vulkan`](pkg/wgpu_hal_vulkan/) | 15,050 | 48 | Vulkan 1.3 backend and memory allocator |
| [`wgpu_api`](pkg/wgpu_api/) | 5,985 | 13 | Public API and C library, with a C fast path for recording |
| [`blood_gpu`](pkg/blood_gpu/) | 3,470 | 20 | WGSL-to-Metal pipeline and command-line tool |

Three ideas run through the code:

- **Handles are generation-tagged integers.** Stale handles are rejected with one slot check instead of reference counting.
- **Compiler stages keep their memory.** Reusing the same buffers for each shader keeps hot paths allocation-free.
- **Authority is explicit.** Twelve packages declare no capabilities at all. Only `wgpu_hal_metal`, `wgpu_api` and `blood_gpu` can reach the host.

[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) covers the internals.

## License

Licensed under either MIT or Apache-2.0, at your option. See [LICENSE](LICENSE).
