# blood-gpu

`wgpu` and `naga` rewritten in [Blood](https://github.com/anomalyco/blood) — ships the drop-in `libwgpu_native.dylib` (`wgpu-native` 29.0.1.1 ABI, 228 functions) for Apple silicon macOS 15+, the official C headers (`webgpu.h`, `wgpu.h`), and the standalone `blood-gpu` WGSL shader compiler CLI (MSL, SPIR-V, HLSL, GLSL).

```sh
npm install blood-gpu
```

## CLI

```sh
npx blood-gpu --live-metal-diff   # compile WGSL -> MSL and run on Apple GPU
npx blood-gpu --bench-naga        # benchmark the WGSL shader compiler
npx blood-gpu --dylib-path        # print path to libwgpu_native.dylib
npx blood-gpu --include-dir       # print path to include/webgpu/{webgpu.h,wgpu.h}
```

## JavaScript / TypeScript API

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

Currently ships prebuilt binaries for **Apple silicon macOS 15+** (`darwin-arm64`). Full documentation, verification suites, and benchmarks are in [julionav/blood-gpu](https://github.com/julionav/blood-gpu).

## License

Dual-licensed under MIT or Apache-2.0.
