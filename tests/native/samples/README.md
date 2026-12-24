# WebGPU Samples Native Ports

Offscreen C11 ports of 13 samples from [webgpu/webgpu-samples](https://github.com/webgpu/webgpu-samples) using their original, unmodified WGSL shaders. Each sample renders to a 1280x720 offscreen target for deterministic fixed timesteps and saves the final frame via `bt_save_rgba8`, allowing pixel-exact comparison between official `wgpu-native` and `blood-gpu`.

## Upstream Provenance

- Repository: `https://github.com/webgpu/webgpu-samples`
- Commit: `e040ec1a20dbbe01afed30c812e825b2639cfe5b`
- WGSL files under `wgsl/<sample>/` are copied byte-for-byte unchanged from upstream.
- Where an upstream sample downloads an external model or image asset, the C host code generates a deterministic procedural stand-in (procedural teapot-like meshes, procedural albedo/normal/height textures, procedural cubemap/logo/planet/moon textures, procedural test patterns) so no binary assets are committed.

## Samples

| Sample | Key WebGPU features exercised |
|---|---|
| `a-buffer` | Order-independent transparency (OIT), fragment read-write storage buffers, `atomicAdd`/`atomicExchange`, `writeMask = 0`, dynamic uniform buffer offsets, `setScissorRect` multipass slicing, depth texture `textureLoad`, alpha blending |
| `computeBoids` | Compute shader flocking simulation, ping-pong storage buffers reused as instanced vertex buffers (`stepMode = Instance`) |
| `cubemap` | 6-layer 2D array texture viewed as `texture_cube<f32>` (`WGPUTextureViewDimension_Cube`), fullscreen skybox triangle, inverse view-projection sampling |
| `deferredRendering` | Multiple Render Targets (`rgba16float` normal + `bgra8unorm` albedo + `depth24plus`), compute light update, fullscreen deferred shading reading G-buffers and depth via `textureLoad` |
| `fractalCube` | `wgpuCommandEncoderCopyTextureToTexture` frame-to-frame feedback texture sampled on a rotating 3D cube |
| `imageBlur` | Multi-pass separable compute blur, `var<workgroup>` shared memory, `workgroupBarrier()`, `textureSampleLevel`, `rgba8unorm` storage texture `textureStore`, fullscreen textured quad |
| `instancedCube` | Instanced 3D rendering (`@builtin(instance_index)`), uniform array of 16 MVP matrices, depth testing, backface culling |
| `normalMap` | Tangent-space normal & steep parallax mapping, 5 vertex attributes (`pos`, `normal`, `uv`, `tangent`, `bitangent`), `dpdx`/`dpdy`/`textureSampleGrad`, procedural albedo/normal/height maps |
| `particles` | Multi-pass mipmap probability map compute generation (`rgba8unorm` storage texture), 50k-particle compute simulation, HDR `rgba16float` render target with additive blending and read-only depth test |
| `renderBundles` | `WGPURenderBundleEncoder` / `WGPURenderBundle` (`executeBundles`), per-object bind groups, textured planet sphere and asteroid ring |
| `samplerParameters` | Pipeline `override` constants (`kTextureBaseSize`, `kViewportSize`), 4-level custom colored mipmaps, linear/anisotropic sampler filtering, `setViewport` 4x4 grid, `firstInstance`, vertex-stage storage buffer, `textureLoad` by mip level |
| `stencilMask` | `depth24plus-stencil8`, 6-face stencil cube (`stencilFront.passOp = Replace`, `setStencilReference`), 7 masked 3D primitive scenes (`stencilFront.compare = Equal`), multi-pass stencil preservation |
| `wireframe` | `depthBias` + `depthBiasSlopeScale`, vertex-stage storage-buffer vertex pulling, barycentric `fwidth()` antialiased wireframe with alpha blending and `discard` |

## Upstream License (BSD-3-Clause)

```
Copyright 2019 WebGPU Samples Contributors

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

   1. Redistributions of source code must retain the above copyright notice,
      this list of conditions and the following disclaimer.

   2. Redistributions in binary form must reproduce the above copyright notice,
      this list of conditions and the following disclaimer in the documentation
      and/or other materials provided with the distribution.

   3. Neither the name of the copyright holder nor the names of its
      contributors may be used to endorse or promote products derived from this
      software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```
