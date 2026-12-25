<p align="center"><img src="assets/blood-gpu-hero.png" alt="blood-gpu" width="100%"></p>

<h3 align="center">wgpu and naga, rewritten in Blood and checked against the originals.</h3>

<p align="center">
  <a href="LICENSE"><img alt="License: MIT or Apache-2.0" src="https://img.shields.io/badge/license-MIT%20%2F%20Apache--2.0-blue"></a>
  <a href="https://github.com/julionav/blood-gpu/releases/tag/v0.1.0"><img alt="Release: v0.1.0" src="https://img.shields.io/badge/release-v0.1.0-0969da"></a>
  <a href="https://www.npmjs.com/package/blood-gpu"><img alt="npm: blood-gpu" src="https://img.shields.io/npm/v/blood-gpu?color=cb3837"></a>
  <img alt="Drop-in for wgpu-native 29.0.1.1" src="https://img.shields.io/badge/drop--in%20for-wgpu--native%2029.0.1.1-8a2be2">
  <img alt="Blood 0.0.22" src="https://img.shields.io/badge/Blood-0.0.22-c1121f">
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

`blood-gpu` is a from-scratch implementation of the `wgpu` runtime and the `naga` shader compiler in [Blood](https://github.com/anomalyco/blood). It has 18 packages, about 175,000 lines of Blood, and no dependency on the Rust code it reimplements.

- **A drop-in `libwgpu_native.dylib` for Apple silicon.** It has the same headers and the same 228 functions as the official `wgpu-native` 29.0.1.1, so a program built against that release runs on it without a rebuild. Available as a [GitHub Release](https://github.com/julionav/blood-gpu/releases) tarball or via `npm install blood-gpu`. The shader compiler is Blood; the Metal runtime is Objective-C.
- **The same pictures.** Twelve test scenes, most of them demanding, and thirteen official WebGPU samples render on both libraries. They come out **bit for bit** the same. In one scene the official library itself alternates between two pictures on an M4 Max, and this one draws one of the two.
- **A fast shader compiler.** WGSL goes in; MSL, SPIR-V, HLSL and GLSL come out. Against Rust `naga 31.0.1` it is [4.7 times as fast](#shader-compiler) to MSL on an M1 Max, and 1.8 times as fast to all four on an M4 Max. MSL is the most complete; [the others have gaps](#what-the-shader-compiler-refuses).
- **An oracle, not a promise.** The repo compares its answers with the real Rust crates and the real `wgpu-native`. One command reruns the checks and another the benchmarks.

> [!IMPORTANT]
> This is a young project. It draws on **macOS 15 or later with Apple silicon only**: Vulkan, DX12 and GLES don't talk to a real driver yet. See [Status](#status) and [Benchmarks](#benchmarks) before you build on it.

## Verification

```sh
./scripts/verify-all.sh
```

That script runs the type check, lint, tests, library builds and the comparisons below, except the two that need downloads and other tools: `shader-corpus.sh` and `check-backends.sh`. The last step leaves out four routes that can't give the right answer through a fault of Rust `naga`'s GLSL or of Apple's compiler; [`cases.txt`](oracle/gpu/cases.txt) names them with the reasons.

[CI](.github/workflows/ci.yml) runs the type check, the tests, the comparison of API decisions with Rust and `verify-native.sh` on Apple silicon runners, for pull requests and pushes to `main`. Their virtual GPU can't do what the tests of `wgpu_hal_metal` need. Those, the lint and the GPU comparison with Rust run only on a real Mac.

### Against `wgpu-native` 29.0.1.1

```sh
./scripts/verify-native.sh
```

It builds `libwgpu_native.dylib`, downloads the official release, and runs the same programs on both. These are the results on an M4 Max. Every row but the last has also run on an M1 Max.

| Compared | Result |
|---|---|
| [Scenes](tests/native/scenes/): PBR with shadows, deferred lighting, ocean, clouds, fluid, path tracer, GPU culling, reflection probe, 10,000s of draws | **12 / 12** bit-identical. On the M4 Max the official library draws GPU culling in one of two ways from run to run, and this one matches one of them exactly. On a busy M4 Max a few pixels of the ocean and of the many draws change from run to run with either library; both then have to give the same picture at least once |
| [Official WebGPU samples](tests/native/samples/), with their WGSL unmodified | **13 / 13** bit-identical. On the M1 Max the official library doesn't draw `imageBlur` the same way twice, and this one stays within that |
| [Compute shaders](tests/native/compute/), result against result | 277 shaders, 8 of them SPIR-V: 183 the same, 94 where the official library is [wrong by the specification](#where-the-official-library-is-wrong) on at least one of the two GPUs, or refuses a valid shader. |
| [Every group of API calls](tests/native/conform/), right and wrong: results, errors, limits, lifetimes | no unexplained difference; the [accepted ones](tests/native/conform/accepted.txt) are listed with their reasons |
| [Programs for past bugs](tests/native/regress/) | **40 / 40** |
| `wgpu-native`'s own C examples | 5 / 5 the same, apart from Metal's command queue, which the official library leaves null; the 2 that open a window aren't run |
| Unit, soak, API, past-bug and (small) scene programs with address and undefined-behaviour checks, and under Apple's API and shader validation | no reports from 72 programs on the M4 Max. Under Apple's validation also none on the M1 Max, and none from the 64 there were before on GitHub's Apple silicon runners |
| The same programs with a data race checker, and all but the API ones with a leak checker | no reports from 68 and 52 programs, on the M4 Max |

[`scripts/shader-corpus.sh`](scripts/shader-corpus.sh) puts the WGSL of 22 public projects, such as Bevy, Vello, rerun, Ruffle and `wgpu` itself, through both shader compilers. On all **2,062** shaders, Blood accepts and rejects the same ones as `naga` 29, apart from [known faults and limits of `naga`](tests/native/shader_diff/accepted.txt). Apple's compiler takes 2,124 of the 2,129 Metal files that Blood writes for them. Four of the others use more vertex attributes than Metal has, and the fifth fails in the same way with the code `naga` writes.

#### Where the official library is wrong

Where the official library breaks the WebGPU or WGSL specification, this one follows the specification. The tests hold the right answer for each such case. For example, the official library:

- **leaves workgroup memory as it was.** WGSL says it starts at zero. On an M1 Max, shaders read what earlier ones left there; an M4 Max happens to give zeros.
- doesn't reset a variable declared in a loop.
- adds up old numbers in a loop that reads a buffer and writes to it: Apple's compiler takes the first value for all rounds, unless a [fence](pkg/naga_msl/module_writer.blood) stops it.
- gives `firstLeadingBit(0xffffffffu)` as `0xffffffff`.
- forgets an `@align` on a member when the struct is itself a member of another: with `struct A { @align(32) a: u32 }` and `struct B { b: u32, a: A }` it reads `a` from byte 4 instead of 32.
- reads arrays in SPIR-V and GLSL as if their elements touched. In a std140 block the elements of `float f[4]` are 16 bytes apart, but it takes `f[1]` from byte 4.
- writes Metal code that Apple's compiler refuses for a constant structure with a `vec3`, something right behind it and padding, and for `s.v + w` when `v` is such a `vec3<i32>` of a value `s`.
- divides numbers from `0xffffff80` up wrongly when Apple's compiler can work them out but not the divisor. `0xffffff80u % n` is `0xffffff82` for `n = 1`, not 0.
- decides while a command encoder is recorded whether a texture still has contents. If another encoder, submitted first, drops them with `StoreOp_Discard`, it shows the dropped contents instead of zeros, and may zero what was stored afterwards.
- gives old timestamps on an M4. There the GPU stores them some time after the pass, and `wgpuCommandEncoderResolveQuerySet` in the same submission reads what was there before: wrong in 40 to 60 of 60 tries, depending on the pass. An M1 Max has them in time. This library lets the resolve start only when the passes have finished, which costs about 0.1 ms per frame.
- never returns from waiting after `wgpuCommandEncoderWriteTimestamp`.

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

The oracle also runs the 138 small shaders in [`oracle/gpu/cases.txt`](oracle/gpu/cases.txt) on the GPU, each compiled by Rust `naga` and by Blood, and compares the words they write. They cover arithmetic, control flow, WGSL built-ins, atomics, textures, workgroup memory, subgroups, 16-bit floats and fragment shaders.

| Route to the GPU | Same result |
|---|---:|
| WGSL → Blood → MSL | **138** of 138 |
| WGSL → Blood → WGSL → Rust → MSL | **135** |
| WGSL → Blood → SPIR-V → Rust → MSL | **72** |
| WGSL → Blood → SPIR-V → Blood → MSL | **71** |
| WGSL → Rust → SPIR-V → Blood → MSL | **69** |
| WGSL → Blood → GLSL → Rust → MSL | **102** |
| WGSL → Blood → GLSL → Blood → MSL | **110** |
| WGSL → Rust → GLSL → Blood → MSL | **101** |

No result differs. In the rest Blood refuses to write or to read the shader, Rust `naga` can't write it or can't read Blood's GLSL (28 shaders), or it is one of the four skipped routes.

### Inside Blood

| Gate | What passes |
|---|---|
| `blood check --all-errors` | All 18 packages |
| `blood lint` | All 18 packages, with style advisories remaining |
| `blood test --release` | **1,037 tests** |
| Apple's Metal API validation (`MTL_DEBUG_LAYER=1`) | 71 tests, 41 of them on the GPU, with **no errors or warnings**: compute, render, MSAA, MRT, queries, argument buffers, ray tracing, mesh shaders, BC1/ASTC, indirect command buffers |
| Zero-allocation proofs, `@budget(max_heap_allocs: 0)` | Hot paths in `wgpu_types`, `wgpu_core`, `naga_valid`, `naga_msl` and the Vulkan allocator |
| Malformed SPIR-V | 5,000 mutations; the fast and full verifiers must agree on each |
| WGSL fuzzing | 3,000+ inputs |
| GPU memory allocator | 10,000 operations checked by a brute-force O(N²) overlap oracle |
| `wgpu_core` state machines | 448 seeded cases with `blood test --release --seeds 64 pkg/wgpu_core` (the gate runs 8 seeds per test) |
| `libblood_gpu` | 150 `wgpu*` exports, header clean under `-std=c11 -Wall -Wextra`, live C11 consumer |

### What this doesn't prove

- The 2,250 validation vectors test the rules in [`pkg/wgpu_api`](pkg/wgpu_api/). `pkg/wgpu_core` has its own tests but isn't compared with Rust yet.
- The W3C WebGPU conformance suite has been run only in part, through its C++ port ([`run_cts.py`](tests/native/run_cts.py)): 15,080 of its 283,799 cases, which aren't a random choice. Of those, 11,684 pass here and 9,569 with the official library; 832 and 1,213 fail, 583 and 1,808 end the process, here mostly at functions that `wgpu-native` doesn't implement, and the rest are skipped. The official library passes 13 cases that this one fails, [with their reason](tests/native/cts_accepted.txt). The conformance programs in this repo compare two libraries with each other.
- The comparison with `wgpu-native` ran on two real GPUs, an M4 Max and an M1 Max.
- Apple's shader compiler gets a few unusual loops wrong, whoever writes the Metal code. On the M4 Max, this library gave the right numbers for all 9,600 random programs with loops, and the official one was wrong for 64 of the 4,800 that it ran too ([`run_loops.sh`](tests/native/run_loops.sh)). On the M1 Max, this library got all of 2,400 right, and the official one was wrong for 28.
- Very rarely Apple's compiler crashes on valid Metal code. It did on 1 of 1,200 random programs through this library and on 2 of 1,000 through the official one. The library then tries once more with a slower guard in the loops, which works for the only such program known.
- **Version 0.1.0 has faults that are fixed since.** In the library: without the fence, 57 of 8,000 random programs with loops were wrong on the M4 Max (87 with the official library); there is no second try when Apple's compiler crashes; and with 64-bit integers, `/` and `%` don't compile and a `vec3` followed by another struct member is read from the wrong place, as with the official library. In both, and in the official library: some divisions of numbers near 2^32 are wrong when Apple's compiler can work the number out ([more](#what-the-shader-compiler-refuses)), and so are some bit fields without bits. A struct inside another one is in the wrong place when only an `@align` makes its alignment that large. An array in SPIR-V or GLSL whose elements are further apart than they are large, such as `float f[4]` in a std140 block, is read and written in the wrong places. WGSL output loses `@size` and `@align`. On an M4, timestamps read in the submission that writes them are old ones. In the library, as in the official one, a constant structure with a `vec3` and padding, and sums of a `vec3<i32>` that is a member of a value, may not compile. In the `blood-gpu` command: a shift that is used twice gets the type of its count, so `u64(x) << 33u` loses its upper half and a shifted `i32` is divided and compared as unsigned. On an M1, `>>` of a vector of `u16` can bring back bits that a conversion had cut off.
- **Timestamps have limits.** An M1 Max never writes the time at which a render pass without draws ends, with either library. About 4,000 resolves behind timed passes that are recorded but not submitted yet use up Metal's command buffers, and then the next one never returns. With `presentsWithTransaction` on the layer, presenting a frame that resolves timestamps waits until the GPU has done the frame's timed passes.
- SPIR-V, HLSL and GLSL output is checked less than MSL. In the last run, of 1,045 outputs for 349 shaders, `spirv-val`, Microsoft's `dxc` and `glslangValidator` accepted 762 and rejected 16, all of them shaders whose output from Rust `naga` they reject too. Blood refused to write the remaining 267. [`scripts/check-backends.sh`](scripts/check-backends.sh) repeats this. No Vulkan, Direct3D or OpenGL driver has run any of it: the GPU results come from reading it back and running it on Metal.
- Everything here has only been run on macOS.

## Benchmarks

Unless a table says otherwise, the numbers below were measured on the `v0.1.0` tree built with **Blood 0.0.22 (`#609f4152`)** on an **Apple M1 Max** (`macOS 26.7.5`, 10 cores, 64 GB), running alone in the job queue (background OS load averages 28–38 during the run).

### Scenes, against `wgpu-native` 29.0.1.1

Milliseconds per frame (and peak process memory in MB) across all 12 scenes. Each figure is the median of 3 alternating rounds (`ROUNDS=3`), where the two libraries take turns so host state affects both alike:

| Scene | Whole frame (ms): `wgpu-native` | `blood-gpu` | CPU (ms): `wgpu-native` | `blood-gpu` | GPU (ms): `wgpu-native` | `blood-gpu` | Peak RAM (MB): `wgpu-native` | `blood-gpu` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Many draws | 42.16 | **17.34** (2.4×) | 41.84 | **17.14** | 7.29 | **6.09** | 482 | **247** |
| PBR with shadows | 7.40 | **5.84** (1.3×) | 5.26 | **2.84** | 6.04 | **5.59** | 1,165 | **520** |
| Reflection probe | 13.99 | **11.94** (1.2×) | 11.35 | **8.62** | 8.50 | **7.25** | 193 | **104** |
| Clouds | 8.58 | **7.61** (1.1×) | 2.46 | **0.67** | **7.35** | 7.52 | 357 | **320** |
| Triangle | 2.20 | **1.97** (1.1×) | 0.62 | **0.60** | **0.17** | 0.41 | 29 | **27** |
| Particles | 7.87 | **7.39** (1.1×) | 1.69 | **1.17** | 7.64 | **6.75** | 617 | **545** |
| GPU-driven culling | 6.57 | **6.23** (1.1×) | 1.11 | **0.58** | 5.91 | **5.76** | 454 | **434** |
| Fluid | 34.72 | **33.32** (1.04×) | 6.21 | **1.20** | **31.85** | 32.87 | 813 | **645** |
| Deferred lighting | 6.71 | **6.58** (1.02×) | 1.00 | **0.45** | **6.22** | 6.29 | 296 | **250** |
| Ocean | 6.04 | **5.92** (1.02×) | 1.78 | **0.75** | **5.55** | 5.63 | 505 | **428** |
| GPU sort | 61.92 | **61.24** (1.01×) | 10.54 | **0.97** | **55.75** | 59.31 | 306 | **229** |
| Path tracer | **10,912** | 10,917 (1.00×) | 334.4 | **237.4** | **10,769** | 10,848 | **154** | 175 |

- **CPU & memory:** `blood-gpu` uses less CPU per frame in all 12 scenes (up to **10.9×** less in `gpu_sort` and **5.2×** less in `fluid`) and less peak RAM in 11 of 12 scenes (up to **55%** less in `pbr_shadows` and **49%** less in `many_draws`).

And on an **Apple M4 Max** that other programs were using too, measured in the same way (3 alternating rounds):

| Scene | Whole frame (ms): `wgpu-native` | `blood-gpu` | CPU (ms): `wgpu-native` | `blood-gpu` | GPU (ms): `wgpu-native` | `blood-gpu` |
|---|---:|---:|---:|---:|---:|---:|
| Many draws | 27.8 | **10.4** (2.7×) | 27.6 | **10.3** | 3.1 | **2.1** |
| PBR with shadows | 6.0 | **3.5** (1.7×) | 5.9 | **3.2** | **2.5** | 3.3 |
| Ocean | 4.5 | **4.3** (1.05×) | 1.2 | **0.5** | **4.0** | 4.1 |
| GPU-driven culling | 3.5 | **3.4** (1.03×) | 0.8 | **0.4** | 2.9 | 2.9 |
| Clouds | 4.4 | 4.4 (1.00×) | 0.7 | **0.3** | **4.2** | 4.3 |

**Starting** takes about as long as with the official library, or less. This is the time to create the device, the shader modules and the pipelines, in milliseconds. It's the middle of five runs with a filled shader cache, and each library had a cache of its own. Both machines were busy with other programs. On the M4 Max every run of this library was faster than every run of the official one; on the M1 Max the runs of the two overlap in most scenes:

| Scene | M1 Max: `wgpu-native` | `blood-gpu` | M4 Max: `wgpu-native` | `blood-gpu` |
|---|---:|---:|---:|---:|
| GPU-driven culling | 20.2 | **10.6** | 7.5 | **4.6** |
| PBR with shadows | 18.2 | **11.9** | 16.2 | **8.5** |
| Ocean | 17.3 | **11.9** | 12.6 | **8.0** |
| Particles | 14.5 | **12.1** | 10.8 | **7.4** |
| Clouds | 14.0 | **13.1** | 14.0 | **9.8** |
| Many draws | 41.9 | 41.9 | 21.4 | **11.2** |

With an empty cache, measured on the M4 Max only, both need 0.9 to 2.5 seconds for a scene.

An earlier version of this page said that creating pipelines is much slower here. That was a fault of the measurement. The first shader a program compiles also has to open Metal's shader cache. `wgpu-native` does that while it creates the device, which wasn't timed; here it happens in the first pipeline, which was.

One slow start is still unexplained. Command line programs share one shader cache, and where that had grown past 1 GB, Metal compiled some shaders again in every run for more than an hour. That hit both libraries, but this one more often: starting the particles then took about 0.9 seconds here and 0.5 with `wgpu-native`. Later, on the same machine, it was gone.

[`tests/native/bench_scenes.sh`](tests/native/bench_scenes.sh) runs both libraries in turn and prints medians.

### Against `wgpu` and `naga` 31.0.1

Apple M1 Max, release builds (`Blood 0.0.22` vs Rust `wgpu 31.0.1` / `naga 31.0.1`).

#### Shader compiler

| Per shader | Rust `naga 31.0.1` | `blood-gpu` | Speedup |
|---|---:|---:|---:|
| WGSL parse + validate (28 shaders) | 48.7 µs | **8.9 µs** | **5.5×** |
| WGSL → MSL (28 shaders) | 73.3 µs | **15.7 µs** | **4.7×** |
| WGSL → MSL + SPIR-V + HLSL + GLSL (12 shaders), on an M4 Max | 70.5 µs | **40.1 µs** | **1.8×** |

Each time is the fastest of 12 runs. The machines were busy, and that made single runs up to ten times slower, on both sides; the fastest run is the one that was disturbed least. Blood was the faster one in all 12 for the first two rows, and in 11 for the last.

The last row was measured later and on another machine, because the HLSL and GLSL writers have been rewritten since. The new ones give right results and refuse far less, but take almost four times as long as the old. They also need the shader in another form than MSL and SPIR-V do, so it is parsed and checked twice, which takes about 15 of the 40 µs.

Both sides compile the same shaders: 28 for the first two rows, and for the last row the 12 that every Blood backend accepts. Blood reuses its buffers between shaders, except in the HLSL and GLSL writers, while Rust uses `naga`'s standard one-shot calls.

#### Command recording and format tables

These ratios are large partly because **the two sides do different work**. Read them as the speed of Blood's hot loops, not as a whole-engine speedup. Times and ratios are each the middle of three runs, so a ratio isn't exactly one time divided by the other.

| Workload | Rust `wgpu 31.0.1` | `blood-gpu` | Ratio | Range |
|---|---:|---:|---:|---:|
| Draw, one Blood call each | 18.3 M/s | **224.3 M/s** | 11.2× | 9.9–31.8× |
| Draw, one C call each | 18.3 M/s | **203.3 M/s** | 9.5× | 1.7–14.4× |
| Draw, Blood batch | 18.3 M/s | **747.9 M/s** | 44.2× | 20.9–53.1× |
| Draw, C `DrawMulti` | 18.3 M/s | **341.3 M/s** | 17.2× | 15.1–24.4× |
| Draw, C `DrawBatch` | 18.3 M/s | **823.0 M/s** | 43.5× | 36.4–67.0× |
| Format table sweep, 49 formats, Blood | 6.261 ns | **1.098 ns** | 5.7× | 4.6–8.7× |
| Format table sweep, 118 formats, Blood | 7.045 ns | **1.256 ns** | 4.5× | 2.5–22.4× |
| Format table sweep, 49 formats, C | 6.261 ns | **0.261 ns** | 23.8× | 9.8–29.4× |

- **Draws:** the C rows include copying the recorded commands into the library when the pass ends. Rust's time includes `finish()`, where `wgpu-core` validates and replays the pass on its no-op device. Blood's C and `wgpu_api` recorders check the handle and pipeline, write a 16-byte packet, and add up the counts. For a heavier path, `wgpu_core`'s validated draw takes 2.47 ns (4.46 ns indexed), excluding `finish`.
- **Batches:** the batch rows make one call for 200,000 draws. Rust makes 200,000 calls.
- **Formats:** Blood and C sweep a packed table in an unrolled loop, and the C row is a single library call. Rust makes one ordinary `wgpu-types` query at a time.

### Subsystems

Medians from `blood bench --samples 15` (`-O3`, Blood 0.0.22 on Apple M1 Max):

| Subsystem | Result |
|---|---:|
| SPIR-V verify / encode / decode, large module | 1.97 / 1.65 / 0.51 GB/s |
| WGSL emit suite | 374 MB/s |
| GLSL / HLSL emit suite, rewritten writers, on an M4 Max | 187 / 212 MB/s |
| MSL emit, 30-shader suite (reused writer) | 1.48 µs per shader (`44.4 µs` total) |
| IR validation, vertex + fragment module (`check` / `into`) | 262 ns / 295 ns |
| `wgpu_core` validated draw / indexed draw | 2.47 ns / 4.46 ns |
| `wgpu_types` packed format lookup / limits check | 2.02 ns / 1.65 ns |
| Vulkan TLSF allocator, fragmented churn (128 ops) | 18.5 ns per operation |
| Vulkan Sync2 translation, uniform batch (64 barriers) | 0.87 ns per barrier |

### Live Metal

Range across three runs of `blood test --release pkg/wgpu_hal_metal -k live_gpu_benchmarks_report` on Apple M1 Max (Blood 0.0.22):

| Workload | Result |
|---|---:|
| 1M-element SAXPY, 12 MiB of traffic | 383–480 GB/s (GPU: 26.2–32.9 µs) |
| FP32 multiply-add (`FMA-4096 float4`) | 3.57–3.91 TFLOP/s |
| Direct draw encoding into Metal (10k) | 9.0–15.8 M draws/s |
| `RenderCommandStream` IMP batch (10k) | 9.6–20.6 M draws/s |
| Lock-free multithreaded command buffers (240k) | 30.7–37.3 M draws/s |
| GPU-driven indirect command buffer lowering (65k) | 278–423 M draws/s |
| `MTLIndirectCommandBuffer` replay | 16.8–49.9 B draws/s |

In the end-to-end Rust `wgpu 31.0.1` GPU comparison on the same M1 Max, 1M-element SAXPY ran at **44.5 GB/s** (`0.283 ms`, `0.0` max error) against Rust's `35.4 GB/s` (`0.356 ms`), and the 256×256 RGB triangle rendered at **4,047 fps** (`0.247 ms`, identical hash `0x26c852ec2ad5d53d`) against Rust's `3,349 fps` (`0.299 ms`).

### What this means in a real game

**Where it can help**

- **CPU-bound scenes with many draws.** In `many_draws` on the M1 Max, whole-frame time drops from 42.2 ms to 17.3 ms (2.4×) and peak memory drops from 482 MB to 247 MB.
- **Shader loading and hot reload.** Translating WGSL to MSL saves about 58 µs per shader on the M1 Max (58 ms per 1,000 shaders). Apple's own Metal compile step still follows and usually costs more.
- **Steadier frame times and lower RAM.** Allocation-free hot paths remove one source of stutter, and 11 of 12 scenes use 4–55% less peak memory than `wgpu-native`.
- **Apple hardware features.** The Metal backend exposes memoryless tile attachments, indirect command buffers, mesh shaders and ray tracing directly.

**Where it can't**

- **Metal's own encoding cost.** Direct draws run at 9–16 M/s on M1 Max (16–19 M/s on M4 Max). That outweighs the recording cost in either library, so batching and indirect command buffers matter more.
- **GPU-bound frames.** Heavy fragment or path-tracing workloads run on the same silicon at the same speed (`path_tracer` is 10.9 s on both).

More detail is in [docs/BENCHMARKS.md](docs/BENCHMARKS.md), which records an earlier M4 Max round on Blood 0.0.19, so its figures differ from these.

## Status

| Component | State | What that means |
|---|---|---|
| `libwgpu_native.dylib`, macOS on Apple silicon | ✅ **Working** | Drop-in for `wgpu-native` 29.0.1.1: compared picture by picture and call by call |
| WGSL → MSL, WGSL → WGSL | ✅ **Working** | GPU results compared with Rust; gaps are listed below |
| WGSL → GLSL | 🟡 **Tested without a driver** | Built-in functions included. `glslangValidator` accepts what it writes, and the results on Metal are right |
| WGSL → SPIR-V | 🟡 **Partial** | Refuses shaders that call most WGSL built-in functions |
| WGSL → HLSL | 🟡 **Tested without a driver** | Built-in functions included. `dxc` accepts what it writes; no Direct3D driver has run it |
| SPIR-V and GLSL in | 🟡 **Partial** | `libwgpu_native.dylib` accepts both, checked with far fewer shaders than WGSL |
| Metal backend, `wgpu_hal_metal` | ✅ **Live on hardware** | Compute, render, ray tracing and mesh shaders run under Apple's API validation |
| Noop | ✅ **Working** | Deterministic CPU reference for headless tests |
| `wgpu_core` | 🟡 **Tested, not wired in** | Validation, state tracking and barriers work; its commands don't drive Metal yet |
| Older C library, `libblood_gpu` | 🟡 **CPU side only** | Its own API, not `webgpu.h`. Handles, validation, recording and buffer copies work; `wgpuQueueSubmit` doesn't run GPU work |
| Vulkan 1.3 | 🟠 **No driver yet** | Translation, allocator and barriers are tested without a Vulkan driver |
| Direct3D 12, OpenGL ES / WebGL2 | 🟠 **No driver yet** | Translation, allocators and state cache are tested against recording mocks |

### What the shader compiler refuses

A shader that Blood can't translate fails with a reason. How much of the other outputs has been checked is [counted above](#what-this-doesnt-prove).

- **WGSL to MSL:** `@interpolate(per_vertex)`, and what `naga` 29 refuses too.
- **SPIR-V out:** any call to a WGSL built-in function except `arrayLength`, such as `dot`, `textureSample` or `atomicAdd`: 66 of the 138 GPU shaders. Also a uniform buffer with a matrix of two rows, and a pointer to part of a variable as an argument.
- **GLSL out:** 16-bit floats, 64-bit integers, atomic floats, `bgra8unorm` storage, one texture with two samplers, a depth texture that is both compared and read, and binding arrays, which GLSL doesn't have.
- **HLSL out:** atomic floats, arrays of buffers, `draw_index`, 64-bit bit counting, and `frexp`, `modf` and vector `bitcast` of 16-bit floats.
- **WGSL out:** arrays from SPIR-V or GLSL whose elements are further apart than WGSL would put them, and structures whose first member isn't at their start.
- **SPIR-V in:** a constant structure with a row-major matrix or one with a stride of its own, and a pointer to such a matrix as an argument. The command also refuses all other uses of such matrices.
- **GLSL in, on the command line:** `continue` inside `switch`, `row_major`, array sizes that aren't numbers, atomics and textures.

`@early_depth_test` is accepted but has no effect in MSL.

In the C library, MSL output guards loops against running forever with a counter, as Rust `naga` does. Its first value is hidden from Apple's compiler, which otherwise gets about 3% of random programs with loops wrong. A zero that is hidden in the same way is added to the numerator of an integer division, unless the divisor is a constant: Apple's compiler divides numerators from `0xffffff80` to `0xffffffff` wrongly when it can work them out, which it even does with a value from a buffer inside `if a == 0xffffffffu`. The bits of `extractBits` and `insertBits` are guarded too when there may be none of them. A shader that reads and writes the same buffer starts with a memory fence, because Apple's compiler can otherwise read a value before the loop that changes it. The fence needs Metal 3.2, which the C library always uses. The `blood-gpu` command, the npm package's `compileWgsl` and `naga_msl.write_string` use an older writer. It treats divisions and bit fields in the same way, but its loops read a `volatile` flag instead of counting, and it writes no fence.

**Next:** finish the SPIR-V output, make the HLSL and GLSL writers faster, add real drivers for Vulkan and DX12, and run the whole W3C conformance suite.

## Quickstart

### Prebuilt (Apple silicon macOS 15+, no compiler required)

Install from npm to get the CLI, the WGSL shader compiler API, and the drop-in `libwgpu_native.dylib` + C headers:

```sh
npm install blood-gpu
npx blood-gpu --live-metal-diff       # run WGSL on your GPU, print hashes and timings
npx blood-gpu --bench-naga            # time the shader compiler
npx blood-gpu --dylib-path            # path to libwgpu_native.dylib (29.0.1.1 ABI)
```

Or download `blood-gpu-wgpu-native-v0.1.0-macos-arm64.tar.gz` (with `SHA256SUMS.txt`) directly from [GitHub Releases](https://github.com/julionav/blood-gpu/releases/tag/v0.1.0).

### From source

You need an Apple Silicon Mac, [Blood 0.0.22](https://github.com/anomalyco/blood), Xcode with its Metal toolchain, and Rust for the oracle.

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

### From Node or Bun (npm)

```sh
npm install blood-gpu
```

```ts
import { compileWgsl, resolveNativePaths } from "blood-gpu";

const out = await compileWgsl(`
  @group(0) @binding(0) var<storage, read_write> data: array<f32>;
  @compute @workgroup_size(64)
  fn main(@builtin(global_invocation_id) id: vec3<u32>) {
    data[id.x] = f32(id.x) * 2.0;
  }
`);

console.log(out.msl);

const native = await resolveNativePaths();
// native.dylibPath -> .../libwgpu_native.dylib (drop-in for wgpu-native 29.0.1.1)
// native.includeDir -> .../include (webgpu/webgpu.h, webgpu/wgpu.h)
```

### Instead of `wgpu-native`

Download `blood-gpu-wgpu-native-v0.1.0-macos-arm64.tar.gz` from [GitHub Releases](https://github.com/julionav/blood-gpu/releases/tag/v0.1.0), use `npx blood-gpu --dylib-path`, or build from source:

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
                tag: "v0.1.0"
                path: "pkg/naga_wgsl"
            }
        }
        Dep {
            name: "naga_msl"
            source: .Git {
                url: "https://github.com/julionav/blood-gpu"
                tag: "v0.1.0"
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

Pin `tag: "v0.1.0"` (or a 40-character `rev` commit hash). This example skips IR validation; add `naga_valid` for untrusted shaders. To see WGSL running on Metal, read [`pkg/blood_gpu/metal_e2e.blood`](pkg/blood_gpu/metal_e2e.blood).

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
| [`naga_ir`](pkg/naga_ir/) | 12,359 | 47 | Layout, type inference, constant evaluation, compaction |
| [`naga_wgsl`](pkg/naga_wgsl/) | 16,049 | 99 | WGSL parser and lowering |
| [`naga_valid`](pkg/naga_valid/) | 17,097 | 260 | IR validator |
| [`naga_msl`](pkg/naga_msl/) | 16,614 | 65 | Metal output |
| [`naga_spv`](pkg/naga_spv/) | 19,174 | 45 | SPIR-V reader, verifier and writer |
| [`naga_hlsl_glsl`](pkg/naga_hlsl_glsl/) | 13,476 | 19 | GLSL parser; HLSL, GLSL and WGSL output |
| [`naga_glsl`](pkg/naga_glsl/) | 5,270 | 6 | GLSL reader |
| [`naga_text`](pkg/naga_text/) | 517 | 3 | Writes the MSL of a list of shaders, for comparisons |
| [`wgpu_core`](pkg/wgpu_core/) | 12,694 | 51 | Handles, state tracking, barriers, validation |
| [`wgpu_hal`](pkg/wgpu_hal/) | 14,283 | 119 | Direct3D 12, OpenGL ES and Noop backends |
| [`wgpu_hal_metal`](pkg/wgpu_hal_metal/) | 9,095 | 38 | Metal backend, over a small Objective-C bridge |
| [`wgpu_hal_vulkan`](pkg/wgpu_hal_vulkan/) | 15,050 | 48 | Vulkan 1.3 backend and memory allocator |
| [`wgpu_api`](pkg/wgpu_api/) | 5,985 | 13 | Public API and C library, with a C fast path for recording |
| [`blood_gpu`](pkg/blood_gpu/) | 4,544 | 43 | WGSL-to-Metal pipeline and command-line tool |
| [`wgpu_native`](pkg/wgpu_native/) | 1,731 | 46 | The drop-in `libwgpu_native.dylib`: a shader service in Blood and about 6,600 lines of Objective-C on Metal |

Three ideas run through the code:

- **Handles are generation-tagged integers.** Stale handles are rejected with one slot check instead of reference counting.
- **Compiler stages keep their memory.** Reusing the same buffers for each shader keeps hot paths allocation-free. The HLSL and GLSL writers are the exception: they build new text for each shader.
- **Authority is explicit.** Thirteen packages declare neither capabilities nor foreign functions. Only `wgpu_hal_metal`, `wgpu_api`, `wgpu_native`, `blood_gpu` and the test tool `naga_text` can reach the host.

[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) covers the internals.

## License

Licensed under either MIT or Apache-2.0, at your option. See [LICENSE](LICENSE).
