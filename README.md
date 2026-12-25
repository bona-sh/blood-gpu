<p align="center"><img src="assets/blood-gpu-hero.png" alt="blood-gpu" width="100%"></p>

<h3 align="center">wgpu and naga, rewritten in Blood and checked against the originals.</h3>

<p align="center">
  <a href="LICENSE"><img alt="License: MIT or Apache-2.0" src="https://img.shields.io/badge/license-MIT%20%2F%20Apache--2.0-blue"></a>
  <img alt="Drop-in for wgpu-native 29.0.1.1" src="https://img.shields.io/badge/drop--in%20for-wgpu--native%2029.0.1.1-8a2be2">
  <img alt="Blood 0.0.19" src="https://img.shields.io/badge/Blood-0.0.19-c1121f">
  <img alt="Metal: live" src="https://img.shields.io/badge/Metal-live%20on%20hardware-2ea44f">
  <a href="https://github.com/julionav/blood-gpu/actions/workflows/ci.yml"><img alt="CI" src="https://github.com/julionav/blood-gpu/actions/workflows/ci.yml/badge.svg?branch=main"></a>
</p>

<p align="center">
  <a href="#verification">Verification</a> ·
  <a href="#benchmarks">Benchmarks</a> ·
  <a href="#status">Status</a> ·
  <a href="#quickstart">Quickstart</a> ·
  <a href="#use-it">Use it</a> ·
  <a href="#architecture">Architecture</a>
</p>

`blood-gpu` is a from-scratch implementation of the `wgpu` runtime and the `naga` shader compiler in [Blood](https://github.com/anomalyco/blood). It has 18 packages, about 174,000 lines of Blood, and no dependency on the Rust code it reimplements.

- **A drop-in `libwgpu_native.dylib` for Apple silicon.** It has the same headers and the same 228 functions as the official `wgpu-native` 29.0.1.1, so a program built against that release runs on it without a rebuild. The shader compiler is Blood; the Metal runtime is Objective-C.
- **The same pictures.** Twelve test scenes, most of them demanding, and thirteen official WebGPU samples render on both libraries. They come out **bit for bit** the same. In one scene the official library itself alternates between two pictures on an M4 Max, and this one draws one of the two.
- **A fast shader compiler.** WGSL goes in; MSL, SPIR-V, HLSL and GLSL come out. An earlier version was [4–5× faster than Rust `naga`](#shader-compiler). MSL is the most complete; [the others have gaps](#what-the-shader-compiler-refuses).
- **An oracle, not a promise.** The repo compares its answers with the real Rust crates and the real `wgpu-native`. One command reruns the checks and another the benchmarks.

> [!IMPORTANT]
> This is a young project. It draws on **macOS 15 or later with Apple silicon only**: Vulkan, DX12 and GLES don't talk to a real driver yet. Creating pipelines takes [much longer](#benchmarks) than with the official library, so a program starts more slowly. See [Status](#status) before you build on it.

## Verification

```sh
./scripts/verify-all.sh
```

That script runs the type check, lint, tests, library builds and the comparisons below, except the two that need downloads and other tools: `shader-corpus.sh` and `check-backends.sh`. It currently stops at its last step, on two shaders: Rust `naga` can't read the SPIR-V that Blood writes for `bool_ops`, and `nested_structs` gives another value in one word of padding when it arrives as GLSL. Neither is on the way from WGSL to Metal.

[CI](.github/workflows/ci.yml) runs the type check, the tests, the comparison of API decisions with Rust and `verify-native.sh` on Apple silicon runners, for pull requests and pushes to `main`. Their virtual GPU can't do what the tests of `wgpu_hal_metal` need. Those, the lint and the GPU comparison with Rust run only on a real Mac.

### Against `wgpu-native` 29.0.1.1

```sh
./scripts/verify-native.sh
```

It builds `libwgpu_native.dylib`, downloads the official release, and runs the same programs on both. These are the results on an M4 Max. Every row but the last has also run on an M1 Max, without the GPU culling scene.

| Compared | Result |
|---|---|
| [Scenes](tests/native/scenes/): PBR with shadows, deferred lighting, ocean, clouds, fluid, path tracer, GPU culling, reflection probe, 10,000s of draws | **12 / 12** bit-identical. On the M4 Max the official library draws GPU culling in one of two ways from run to run, and this one matches one of them exactly. On a busy M4 Max a few pixels of the ocean and of the many draws change from run to run with either library; both then have to give the same picture at least once |
| [Official WebGPU samples](tests/native/samples/), with their WGSL unmodified | **13 / 13** bit-identical. On the M1 Max the official library doesn't draw `imageBlur` the same way twice, and this one stays within that |
| [Compute shaders](tests/native/compute/), result against result | 251 shaders: 180 the same, 71 where the official library is [wrong by the specification](#where-the-official-library-is-wrong) on at least one of the two GPUs. The last two have only run on the M4 Max |
| [Every group of API calls](tests/native/conform/), right and wrong: results, errors, limits, lifetimes | no unexplained difference; the [accepted ones](tests/native/conform/accepted.txt) are listed with their reasons |
| [Programs for past bugs](tests/native/regress/) | **32 / 32** |
| `wgpu-native`'s own C examples | 5 / 5 the same, apart from Metal's command queue, which the official library leaves null; the 2 that open a window aren't run |
| Unit, soak, API, past-bug and (small) scene programs with address and undefined-behaviour checks, and under Apple's API and shader validation | no reports from 64 programs, on the M4 Max and on GitHub's Apple silicon runners |

[`scripts/shader-corpus.sh`](scripts/shader-corpus.sh) puts the WGSL of 22 public projects, such as Bevy, Vello, rerun, Ruffle and `wgpu` itself, through both shader compilers. On all **2,062** shaders, Blood accepts and rejects the same ones as `naga` 29, apart from [known faults and limits of `naga`](tests/native/shader_diff/accepted.txt). Apple's compiler takes 2,124 of the 2,129 Metal files that Blood writes for them. Four of the others use more vertex attributes than Metal has, and the fifth fails in the same way with the code `naga` writes.

#### Where the official library is wrong

Where the official library breaks the WebGPU or WGSL specification, this one follows the specification. The tests hold the right answer for each such case. For example, the official library:

- **leaves workgroup memory as it was.** WGSL says it starts at zero. On an M1 Max, shaders read what earlier ones left there; an M4 Max happens to give zeros.
- doesn't reset a variable declared in a loop.
- adds up old numbers in a loop that reads a buffer and writes to it: Apple's compiler takes the first value for all rounds, unless a [fence](pkg/naga_msl/module_writer.blood) stops it.
- gives `firstLeadingBit(0xffffffffu)` as `0xffffffff`.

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

### Against Rust `wgpu` on the GPU

The same WGSL runs through `naga_wgsl → naga_valid → naga_msl → wgpu_hal_metal` in Blood and through Rust `wgpu`, on the same M4 Max.

| Workload | Rust `wgpu` | `blood-gpu` |
|---|---|---|
| SAXPY, 1,048,576 elements | max error `0.0` | max error `0.0` |
| 256×256 RGB triangle, FNV-1a hash | `0x26c852ec2ad5d53d` | `0x26c852ec2ad5d53d` |
| Center / corner pixel | `[127,63,65,255]` / `[0,0,0,255]` | identical |

The oracle also runs the 128 small shaders in [`oracle/gpu/cases.txt`](oracle/gpu/cases.txt) on the GPU, each compiled by Rust `naga` and by Blood, and compares the words they write. They cover arithmetic, control flow, WGSL built-ins, atomics, textures, workgroup memory, subgroups, 16-bit floats and fragment shaders.

| Route to the GPU | Same result |
|---|---:|
| WGSL → Blood → MSL | **128** of 128 |
| WGSL → Blood → WGSL → Rust → MSL | **125** |
| WGSL → Blood → SPIR-V → Rust → MSL | **62** |
| WGSL → Blood → SPIR-V → Blood → MSL | **61** |
| WGSL → Rust → SPIR-V → Blood → MSL | **60** |
| WGSL → Blood → GLSL → Rust → MSL | **57** |
| WGSL → Blood → GLSL → Blood → MSL | **61** |
| WGSL → Rust → GLSL → Blood → MSL | **59** |

Blood refuses the rest, except for the two mismatches named above.

### Inside Blood

| Gate | What passes |
|---|---|
| `blood check --all-errors` | All 18 packages |
| `blood lint` | All 18 packages, with style advisories remaining |
| `blood test --release` | **1,046 tests** |
| Apple's Metal API validation (`MTL_DEBUG_LAYER=1`) | 58 tests, 39 of them on the GPU, with **no errors or warnings**: compute, render, MSAA, MRT, queries, argument buffers, ray tracing, mesh shaders, BC1/ASTC, indirect command buffers |
| Zero-allocation proofs, `@budget(max_heap_allocs: 0)` | Hot paths in `wgpu_types`, `wgpu_core`, `naga_valid`, `naga_msl` and the Vulkan allocator |
| Malformed SPIR-V | 5,000 mutations; the fast and full verifiers must agree on each |
| WGSL fuzzing | 3,000+ inputs |
| GPU memory allocator | 10,000 operations checked by a brute-force O(N²) overlap oracle |
| `wgpu_core` state machines | 448 seeded cases with `blood test --release --seeds 64 pkg/wgpu_core` (the gate runs 8 seeds per test) |
| `libblood_gpu` | 150 `wgpu*` exports, header clean under `-std=c11 -Wall -Wextra`, live C11 consumer |

### What this doesn't prove

- The 2,250 validation vectors test the rules in [`pkg/wgpu_api`](pkg/wgpu_api/). `pkg/wgpu_core` has its own tests but isn't compared with Rust yet.
- The W3C WebGPU conformance suite has been run only in part, to find bugs ([`run_cts.py`](tests/native/run_cts.py)). The conformance programs in this repo compare two libraries with each other.
- The comparison with `wgpu-native` ran on two real GPUs, an M4 Max and an M1 Max. The GPU culling scene hasn't run on the M1 Max since it was changed to clear its own workgroup memory.
- Apple's shader compiler gets a few unusual loops wrong, whoever writes the Metal code. On the M4 Max, this library gave the right numbers for all 9,600 random programs with loops, and the official one was wrong for 64 of the 4,800 that it ran too ([`run_loops.sh`](tests/native/run_loops.sh)). On the M1 Max, an earlier version of this library got 5 of 800 wrong, and the official one 8. The present version hasn't run them there.
- SPIR-V, HLSL and GLSL output isn't reliable yet. In the last run, of 1,012 outputs for 338 shaders, `spirv-val`, Microsoft's `dxc` and `glslangValidator` accepted 386 and rejected 71; Rust `naga` gets 12 of those wrong too. Blood refused to write the remaining 555. [`scripts/check-backends.sh`](scripts/check-backends.sh) repeats this.
- Everything here has only been run on macOS.

## Benchmarks

### Scenes, against `wgpu-native`

Milliseconds per frame on an M1 Max, one GPU program at a time. Each figure is the middle one of three runs, and the two libraries took turns:

| Scene | Whole frame: `wgpu-native` | `blood-gpu` | CPU: `wgpu-native` | `blood-gpu` | GPU: `wgpu-native` | `blood-gpu` |
|---|---:|---:|---:|---:|---:|---:|
| Many draws | 56.3 | **15.9** | 56.0 | **15.4** | 7.2 | **6.1** |
| PBR with shadows | 22.3 | **5.8** | 19.4 | **3.1** | 7.8 | **5.6** |
| Deferred lighting | 28.8 | **11.2** | 19.2 | **1.6** | 8.1 | **7.3** |
| Reflection probe | 20.7 | **13.8** | 17.3 | **10.3** | 8.0 | **7.0** |
| Particles | 8.0 | **7.0** | 1.9 | **0.9** | 7.4 | **6.5** |
| Ocean | 7.9 | **6.5** | 3.9 | **1.7** | 5.7 | 5.7 |
| Clouds | 8.8 | **7.8** | 1.3 | **0.4** | **7.4** | 7.7 |
| Fluid | 34.4 | **33.2** | 4.5 | **1.7** | **32.1** | 32.7 |

And on an M4 Max that other programs were using too, measured in the same way:

| Scene | Whole frame: `wgpu-native` | `blood-gpu` | CPU: `wgpu-native` | `blood-gpu` | GPU: `wgpu-native` | `blood-gpu` |
|---|---:|---:|---:|---:|---:|---:|
| Many draws | 27.8 | **10.4** | 27.6 | **10.3** | 3.1 | **2.1** |
| PBR with shadows | 6.0 | **3.5** | 5.9 | **3.2** | **2.5** | 3.3 |
| Ocean | 4.5 | **4.3** | 1.2 | **0.5** | **4.0** | 4.1 |
| GPU-driven culling | 3.5 | **3.4** | 0.8 | **0.4** | 2.9 | 2.9 |
| Clouds | 4.4 | 4.4 | 0.7 | **0.3** | **4.2** | 4.3 |

**Creating pipelines is slower here**, once per program start. All pipelines of a scene together, in milliseconds:

| Scene | M4 Max: `wgpu-native` | `blood-gpu` | M1 Max: `wgpu-native` | `blood-gpu` |
|---|---:|---:|---:|---:|
| Clouds | **30** | 682 | **6** | 15 |
| Ocean | **33** | 363 | **5** | 19 |
| PBR with shadows | **37** | 315 | 22 | **18** |
| GPU-driven culling | **238** | 1,077 | not run | not run |
| Many draws | **21** | 40 | 12 | **11** |

The reason isn't known yet.

[`tests/native/bench_scenes.sh`](tests/native/bench_scenes.sh) runs both libraries in turn and prints medians.

### Against `wgpu` and `naga` 31.0.1

These figures are from an earlier version of the shader compiler. Apple M4 Max, release builds. The figures are the middle one of three runs, and the last column is the spread of all three. Other programs were running, so expect some variation.

#### Shader compiler

| Per shader | Rust `naga` | `blood-gpu` | Speedup | Range |
|---|---:|---:|---:|---:|
| WGSL parse + validate | 29.03 µs | **5.51 µs** | **5.3×** | 5.2–5.5× |
| WGSL → MSL | 39.67 µs | **9.08 µs** | **4.4×** | 4.2–4.5× |
| WGSL → MSL + SPIR-V + HLSL + GLSL | 62.77 µs | **12.53 µs** | **5.0×** | 4.9–5.4× |

Both sides compile the same shaders: 28 for the first two rows, and for the last row the 12 that every Blood backend accepts. Blood reuses its buffers between shaders, while Rust uses `naga`'s standard one-shot calls.

#### Command recording and format tables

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
| `libwgpu_native.dylib`, macOS on Apple silicon | ✅ **Working** | Drop-in for `wgpu-native` 29.0.1.1: compared picture by picture and call by call |
| WGSL → MSL, WGSL → WGSL | ✅ **Working** | GPU results compared with Rust; gaps are listed below |
| WGSL → SPIR-V and GLSL | 🟡 **Partial** | Refuses shaders that call WGSL built-in functions, and some output is invalid |
| WGSL → HLSL | 🟡 **Partial, never run** | Same limits; `dxc` checks the output, but nothing has run it |
| SPIR-V and GLSL in | 🟡 **Partial** | `libwgpu_native.dylib` accepts both, checked with far fewer shaders than WGSL |
| Metal backend, `wgpu_hal_metal` | ✅ **Live on hardware** | Compute, render, ray tracing and mesh shaders run under Apple's API validation |
| Noop | ✅ **Working** | Deterministic CPU reference for headless tests |
| `wgpu_core` | 🟡 **Tested, not wired in** | Validation, state tracking and barriers work; its commands don't drive Metal yet |
| Older C library, `libblood_gpu` | 🟡 **CPU side only** | Its own API, not `webgpu.h`. Handles, validation, recording and buffer copies work; `wgpuQueueSubmit` doesn't run GPU work |
| Vulkan 1.3 | 🟠 **No driver yet** | Translation, allocator and barriers are tested without a Vulkan driver |
| Direct3D 12, OpenGL ES / WebGL2 | 🟠 **No driver yet** | Translation, allocators and state cache are tested against recording mocks |

### What the shader compiler refuses

From WGSL to MSL, a shader that Blood can't translate fails with a reason. The other outputs aren't there yet: some of what they write is invalid, as [counted above](#what-this-doesnt-prove).

- **WGSL to MSL:** `@interpolate(per_vertex)`, and what `naga` 29 refuses too.
- **SPIR-V, HLSL and GLSL out:** any call to a WGSL built-in function the backend has no code for, such as `dot`, `textureSample` or `atomicAdd`. About half of the 128 GPU shaders are refused for this.

`@early_depth_test` is accepted but has no effect in MSL.

MSL output guards loops against running forever with a counter, as Rust `naga` does. Its first value is hidden from Apple's compiler, which otherwise gets about 3% of random programs with loops wrong. A shader that reads and writes the same buffer starts with a memory fence, because Apple's compiler can otherwise read a value before the loop that changes it. The fence needs Metal 3.2, which the C library always uses; text for older versions goes without.

**Next:** find what makes creating pipelines slow, finish the SPIR-V, HLSL and GLSL output, add real drivers for Vulkan and DX12, and run the whole W3C conformance suite.

## Quickstart

You need an Apple Silicon Mac, [Blood 0.0.19](https://github.com/anomalyco/blood), Xcode with its Metal toolchain, and Rust for the oracle.

```sh
git clone https://github.com/julionav/blood-gpu
cd blood-gpu

./scripts/build-native.sh             # build libwgpu_native.dylib into dist/wgpu-native/
./scripts/build-dist.sh               # build the command-line tool into dist/
dist/bin/blood-gpu --live-metal-diff  # run WGSL on your GPU, print hashes and timings
dist/bin/blood-gpu --bench-naga       # time the shader compiler
```

| Command | What it does |
|---|---|
| `./scripts/verify-all.sh` | Runs the full verification gate |
| `./scripts/verify-native.sh` | Compares `libwgpu_native.dylib` with the official release |
| `./scripts/shader-corpus.sh` | Compares the shader compiler with `naga` 29 on public shaders |
| `./scripts/bench-all.sh` | Runs the benchmarks of the packages, the GPU and the Rust comparison |
| `./tests/native/bench_scenes.sh` | Times the scenes on `wgpu-native` and `blood-gpu` in turn |
| `cd oracle && cargo run --release -- diff` | Compares formats, limits and validation with Rust |
| `cd oracle && cargo run --release -- e2e` | Compares shaders and live GPU output with Rust |

## Use it

### Instead of `wgpu-native`

```sh
./scripts/build-native.sh
```

This writes `dist/wgpu-native/lib/libwgpu_native.dylib` and the two official headers, unchanged. Put the library where your program has the one from [`wgpu-native` v29.0.1.1](https://github.com/gfx-rs/wgpu-native/releases/tag/v29.0.1.1). Nothing else changes: no rebuild, no other file to ship. It needs macOS 15 or later on Apple silicon.

It works from anything that uses that release's C API. A few features it doesn't have: `Multiview`, `TextureCompressionAstcHdr`, `RayQuery`, `CooperativeMatrix` and `TextureInt64Atomic`, which the official C API lists but can't use. These and every other known difference are in [`accepted.txt`](tests/native/conform/accepted.txt).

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

### The older C library

`libblood_gpu` came first and has its own API. It doesn't draw; use `libwgpu_native.dylib` above for that. `./scripts/build-dist.sh` produces `libblood_gpu.dylib`, `libblood_gpu_core.dylib` and `webgpu.h`. Ship both libraries side by side.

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

- **It isn't a drop-in for `wgpu-native`.** Function names follow `webgpu.h`, but handles are `uint64_t` and many signatures differ, so existing code needs changes.
- **It doesn't render yet.** Use it to try the API, validation and recording, not to ship frames.
- **Record passes from one thread.** The C pass recorder has no locking.
- **A recorded pass can't be replayed yet.** Draw and dispatch counts are exact, but packed commands drop some fields, such as copy offsets. One draw takes fewer than 2²⁴ vertices or indices.
- **49 texture formats can be created.** All 118 can be queried. The library refuses the others.

Rust, Zig and CMake build snippets are in [docs/INTEGRATION.md](docs/INTEGRATION.md).

## Architecture

```mermaid
flowchart LR
    WGSL([WGSL]) --> F[naga_wgsl<br/>parse] --> V[naga_valid<br/>validate]
    V --> M[naga_msl] --> H[wgpu_hal_metal] --> GPU([Apple GPU])
    V --> S[naga_spv<br/>SPIR-V]
    V --> G[naga_hlsl_glsl<br/>HLSL · GLSL · WGSL]
    V --> N[wgpu_native<br/>drop-in library] --> GPU
    C[wgpu_core<br/>validation · tracking] -.-> H
    A[wgpu_api<br/>older C library] -.-> C
```

Solid lines work today; dotted lines aren't connected. `wgpu_native` has a Metal runtime of its own and uses neither `wgpu_core` nor `wgpu_hal_metal`.

| Package | Lines | Tests | Role |
|---|---:|---:|---|
| [`wgpu_types_core`](pkg/wgpu_types_core/) | 377 | 1 | Shared enums, limits and usage flags |
| [`wgpu_types`](pkg/wgpu_types/) | 10,782 | 133 | Packed format tables, limits, copy math, C layouts |
| [`naga_ir_core`](pkg/naga_ir_core/) | 387 | 1 | Shared shader IR |
| [`naga_ir`](pkg/naga_ir/) | 12,225 | 46 | Layout, type inference, constant evaluation, compaction |
| [`naga_wgsl`](pkg/naga_wgsl/) | 15,948 | 98 | WGSL parser and lowering |
| [`naga_valid`](pkg/naga_valid/) | 17,089 | 260 | IR validator |
| [`naga_msl`](pkg/naga_msl/) | 16,350 | 65 | Metal output |
| [`naga_spv`](pkg/naga_spv/) | 18,335 | 43 | SPIR-V reader, verifier and writer |
| [`naga_hlsl_glsl`](pkg/naga_hlsl_glsl/) | 15,063 | 74 | GLSL parser; HLSL, GLSL and WGSL output |
| [`naga_glsl`](pkg/naga_glsl/) | 5,270 | 6 | GLSL reader |
| [`naga_text`](pkg/naga_text/) | 512 | 3 | Writes the MSL of a list of shaders, for comparisons |
| [`wgpu_core`](pkg/wgpu_core/) | 12,694 | 51 | Handles, state tracking, barriers, validation |
| [`wgpu_hal`](pkg/wgpu_hal/) | 14,283 | 119 | Direct3D 12, OpenGL ES and Noop backends |
| [`wgpu_hal_metal`](pkg/wgpu_hal_metal/) | 9,095 | 38 | Metal backend, over a small Objective-C bridge |
| [`wgpu_hal_vulkan`](pkg/wgpu_hal_vulkan/) | 15,050 | 48 | Vulkan 1.3 backend and memory allocator |
| [`wgpu_api`](pkg/wgpu_api/) | 5,985 | 13 | Public API and C library, with a C fast path for recording |
| [`blood_gpu`](pkg/blood_gpu/) | 3,484 | 20 | WGSL-to-Metal pipeline and command-line tool |
| [`wgpu_native`](pkg/wgpu_native/) | 1,381 | 22 | The drop-in `libwgpu_native.dylib`: a shader service in Blood and about 6,500 lines of Objective-C on Metal |

Three ideas run through the code:

- **Handles are generation-tagged integers.** Stale handles are rejected with one slot check instead of reference counting.
- **Compiler stages keep their memory.** Reusing the same buffers for each shader keeps hot paths allocation-free.
- **Authority is explicit.** Thirteen packages declare neither capabilities nor foreign functions. Only `wgpu_hal_metal`, `wgpu_api`, `wgpu_native`, `blood_gpu` and the test tool `naga_text` can reach the host.

[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) covers the internals.

## License

Licensed under either MIT or Apache-2.0, at your option. See [LICENSE](LICENSE).
