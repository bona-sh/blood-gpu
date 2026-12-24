# Integrating `blood-gpu`

`blood-gpu` is completely standalone and has zero dependencies on any external game engine. You can consume it in two ways:

1. **Native Blood dependency** — import `blood_gpu` (or any individual `wgpu_*` / `naga_*` package) directly in `package.blood`.
2. **C11 shared library** — link `dist/lib/libblood_gpu.dylib` (or `.so`) and `#include "webgpu.h"` from **C, C++, Rust, Zig, or Swift**. It isn't a drop-in for `libwgpu_native.dylib`, and it doesn't run GPU work yet.

---

## 1. Consuming `blood-gpu` in a Blood Project

### Option 1A: Git Dependency (`package.blood`)

There is no tagged release yet, so replace `<commit>` with the full 40-character commit you want. Add `blood_gpu` via `.Git` (Blood supports `tag`, `branch`, or 40-char `rev`, plus `path` for workspace subdirectories):

```blood
Package {
    name: "my_app"
    entry: "my_app.main"
    deps: [
        Dep {
            name: "blood_gpu"
            source: .Git {
                url: "https://github.com/julionav/blood-gpu"
                rev: "<commit>"
                path: "pkg/blood_gpu"
            }
            caps: [.Stdio, .Env, .Clock]
            allow_ffi: true
        }
    ]
    caps: [.Stdio, .Env, .Clock]
    grants: [Grant { via: ["blood_gpu", "wgpu_hal_metal"], allow_ffi: true }]
}
```

`blood_gpu` depends on the Metal backend, which contains Objective-C, so Blood needs the `Grant` as well. Then run `blood pkg lock`.

### Option 1B: Local Checkout

A `.Path` dependency only works inside one workspace, so it can't reach into a `blood-gpu` checkout. Use the same Git dependency with a `file://` URL to a local clone, and allow local sources:

```sh
# in package.blood: url: "file:///path/to/blood-gpu", rev: "<commit>"
BLOOD_PKG_ALLOW_LOCAL=1 blood pkg lock
```

Only committed changes are visible this way.

### Importing Individual Pure Packages (Zero Capabilities Required)

If you only need shader compilation or WebGPU validation without Metal FFI or host capabilities, depend directly on the pure packages (`caps: []`, no `allow_ffi` needed):

```blood
Package {
    name: "shader_tool"
    deps: [
        Dep {
            name: "naga_wgsl"
            source: .Git { url: "https://github.com/julionav/blood-gpu", rev: "<commit>", path: "pkg/naga_wgsl" }
        }
        Dep {
            name: "naga_valid"
            source: .Git { url: "https://github.com/julionav/blood-gpu", rev: "<commit>", path: "pkg/naga_valid" }
        }
        Dep {
            name: "naga_msl"
            source: .Git { url: "https://github.com/julionav/blood-gpu", rev: "<commit>", path: "pkg/naga_msl" }
        }
    ]
}
```

---

## 2. Consuming `libblood_gpu.dylib` + `webgpu.h` (C / C++ / Rust / Zig)

### Step 1: Build Distributable Artifacts

```sh
./scripts/build-dist.sh
```

This produces a self-contained, relocatable `dist/` tree and automatically verifies header syntax (`cc -fsyntax-only -std=c11 -Wall -Wextra`) and the full C11 consumer test suite (`cc -O3`):

```text
dist/
├── include/
│   ├── webgpu.h                 # Umbrella header (includes webgpu_blood_core.h)
│   └── webgpu_blood_core.h      # Generated Blood core C ABI declarations (150 wgpu* exports total)
├── lib/
│   ├── libblood_gpu.dylib       # Public shared library (@rpath/libblood_gpu.dylib)
│   └── libblood_gpu_core.dylib  # Re-exported Blood core (@rpath/libblood_gpu_core.dylib)
└── bin/
    └── blood-gpu                # Optional CLI binary (when pkg/blood_gpu/cli.blood is present)
```

Both dylibs are installed with `@rpath` IDs and `libblood_gpu.dylib` sets `@loader_path` in its `LC_RPATH`, so copying both `libblood_gpu.dylib` and `libblood_gpu_core.dylib` into the same `lib/` folder works anywhere with zero hardcoded build paths.

### Step 2: Thread Runtime Contract

Because `libblood_gpu_core.dylib` runs compiled Blood code, each OS thread that calls into `wgpu*` functions **must** register once with the Blood runtime before its first `wgpu*` call and unregister before thread exit:

```c
#include "webgpu.h"
#include <assert.h>

int main(void) {
    assert(blood_thread_enter() == 0);

    uint64_t inst = wgpuCreateInstance(0, 0);
    uint64_t adapter = wgpuInstanceRequestAdapter(inst, 2 /* Metal */, 0);
    uint64_t dev = wgpuAdapterRequestDevice(adapter, 0);
    uint64_t queue = wgpuDeviceGetQueue(dev);

    /* ... create buffers/textures/pipelines, encode passes, submit ... */

    wgpuQueueRelease(queue);
    wgpuDeviceRelease(dev);
    wgpuAdapterRelease(adapter);
    wgpuInstanceRelease(inst);

    blood_thread_leave();
    return 0;
}
```

### Step 3: Compiling & Linking

#### C / C++ (`clang` / `cc` / CMake)

```sh
cc -O3 -std=c11 app.c \
    -I/path/to/blood-gpu/dist/include \
    -L/path/to/blood-gpu/dist/lib -lblood_gpu \
    -Wl,-rpath,/path/to/blood-gpu/dist/lib \
    -o app
```

CMake snippet:

```cmake
add_library(blood_gpu SHARED IMPORTED GLOBAL)
set_target_properties(blood_gpu PROPERTIES
    IMPORTED_LOCATION "${BLOOD_GPU_DIST}/lib/libblood_gpu${CMAKE_SHARED_LIBRARY_SUFFIX}"
    INTERFACE_INCLUDE_DIRECTORIES "${BLOOD_GPU_DIST}/include"
)
target_link_libraries(my_engine PRIVATE blood_gpu)
```

#### Rust (`build.rs`)

```rust
fn main() {
    let dist = std::env::var("BLOOD_GPU_DIST")
        .unwrap_or_else(|_| "../blood-gpu/dist".to_string());
    println!("cargo:rustc-link-search=native={dist}/lib");
    println!("cargo:rustc-link-lib=dylib=blood_gpu");
    println!("cargo:rustc-link-arg=-Wl,-rpath,{dist}/lib");
    println!("cargo:rerun-if-env-changed=BLOOD_GPU_DIST");
}
```

#### Zig (`build.zig`)

```zig
exe.addIncludePath(.{ .cwd_relative = "../blood-gpu/dist/include" });
exe.addLibraryPath(.{ .cwd_relative = "../blood-gpu/dist/lib" });
exe.linkSystemLibrary("blood_gpu");
exe.addRPath(.{ .cwd_relative = "../blood-gpu/dist/lib" });
```

---

## 3. Porting from `libwgpu_native.dylib` (e.g., Zomi's `zomi_gpu_hal`)

Engines that link `wgpu-native` (`libwgpu_native.dylib` + `webgpu.h`) can try `blood-gpu` with the steps below. **Your app won't render:** `wgpuQueueSubmit` doesn't run GPU work yet. Handles are `uint64_t` and many signatures differ, so calls need changes as well.

1. **Build `dist/` from `blood-gpu`:**
   ```sh
   (cd /path/to/blood-gpu && ./scripts/build-dist.sh)
   ```
2. **Swap library & header search paths:**
   - Replace `-I<wgpu_native>/include` with `-I<blood_gpu>/dist/include`.
   - Replace `-lwgpu_native` with `-lblood_gpu` and bundle both `libblood_gpu.dylib` and `libblood_gpu_core.dylib` side-by-side in your app bundle's `Frameworks/` or `lib/` directory (matching `@rpath` + `@loader_path`).
   - For Rust crates such as `zomi_gpu_hal`, point `build.rs` at `BLOOD_GPU_DIST/lib` (`cargo:rustc-link-lib=dylib=blood_gpu`) and generate or bind FFI signatures from `dist/include/webgpu.h`.
3. **Wire thread lifecycle hooks:**
   - Call `blood_thread_enter()` once on your render thread (and any worker thread recording command encoders) during HAL initialization, and `blood_thread_leave()` on shutdown.
4. **Use the high-throughput draw paths where beneficial:**
   - Standard single-call `wgpuRenderPassEncoderDraw` / `DrawIndexed` runs at about **2 ns/call (500M draws/s)** across the C ABI.
   - Pre-reserving expected draw counts per pass (`wgpuRenderPassEncoderReserveDraws(pass, count)`) avoids mid-pass slab growth.
   - For ECS batch submitters (like instanced scene renderers), `wgpuRenderPassEncoderDrawMulti(pass, args, len)` submits packed `{vertex_count, instance_count, first_vertex, first_instance}` arrays in a single FFI crossing at about **1.6 ns/draw (639M draws/s)**.

### Key ABI Notes vs. Upstream `wgpu-native`

- **Opaque handles are `uint64_t` generation-tagged IDs** (rather than raw heap pointers). Always check `handle != 0` and release handles explicitly via `wgpu*Release(handle)`. Recycled slots automatically reject stale generation handles with `ERR_INVALID_HANDLE` (`7`).
- **Fast-path format metadata** is exposed directly via `wgpuFormatGetPackedMeta`, `wgpuFormatGetBlockCopySize`, `wgpuFormatGetBlockWidth`, `wgpuFormatGetBlockHeight`, `wgpuFormatGetComponents`, `wgpuFormatIsSrgb`, `wgpuFormatIsCompressed`, and `wgpuVertexFormatGetSize` (`118` texture formats + `46` vertex formats).
- **Error scopes** work synchronously via `wgpuDevicePushErrorScope` / `wgpuDevicePopErrorScope`, returning `0` (`ERR_OK`) or `1` (`ERR_VALIDATION`).

---

## 4. Packaging & Distribution Checklist

When shipping an application linked against `blood-gpu`:

- **macOS**: Copy both `libblood_gpu.dylib` and `libblood_gpu_core.dylib` into the same directory (e.g., `MyApp.app/Contents/Frameworks/`) and ensure the executable has `-Wl,-rpath,@executable_path/../Frameworks`. Verify with:
  ```sh
  otool -L dist/lib/libblood_gpu.dylib
  # Should show only @rpath/libblood_gpu.dylib, @rpath/libblood_gpu_core.dylib, and /usr/lib/libSystem.B.dylib
  ```
- **Linux**: Copy both `libblood_gpu.so` and `libblood_gpu_core.so` into the same `lib/` directory; `libblood_gpu.so` uses `RUNPATH=$ORIGIN` so it resolves `libblood_gpu_core.so` automatically.
- **Re-signing on macOS**: `scripts/build-dist.sh` ad-hoc signs `libblood_gpu_core.dylib` after setting its `@rpath` install name. For notarized macOS releases, re-sign both `.dylib` files with your Developer ID certificate.
