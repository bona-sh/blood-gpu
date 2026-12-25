# blood-gpu-darwin-arm64

Prebuilt Apple silicon (`darwin-arm64`, macOS 15+) binaries for [`blood-gpu`](https://github.com/julionav/blood-gpu):

- `lib/libwgpu_native.dylib` — drop-in replacement for `wgpu-native` 29.0.1.1 (228 functions)
- `include/webgpu/webgpu.h` and `include/webgpu/wgpu.h` — official `wgpu-native` 29.0.1.1 C headers
- `bin/blood-gpu` — standalone WGSL shader compiler (MSL, SPIR-V, HLSL, GLSL) and live Metal benchmark CLI

Install the main [`blood-gpu`](https://www.npmjs.com/package/blood-gpu) package instead of importing this platform package directly.
