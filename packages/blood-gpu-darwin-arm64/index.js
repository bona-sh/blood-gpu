import { fileURLToPath } from "node:url";

export const platform = "darwin-arm64";
export const binPath = fileURLToPath(new URL("./bin/blood-gpu", import.meta.url));
export const libDir = fileURLToPath(new URL("./lib", import.meta.url));
export const dylibPath = fileURLToPath(new URL("./lib/libwgpu_native.dylib", import.meta.url));
export const includeDir = fileURLToPath(new URL("./include", import.meta.url));
export const webgpuHeaderPath = fileURLToPath(new URL("./include/webgpu/webgpu.h", import.meta.url));
export const wgpuHeaderPath = fileURLToPath(new URL("./include/webgpu/wgpu.h", import.meta.url));

export default {
  platform,
  binPath,
  libDir,
  dylibPath,
  includeDir,
  webgpuHeaderPath,
  wgpuHeaderPath,
};
