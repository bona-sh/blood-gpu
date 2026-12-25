import { spawnSync } from "node:child_process";
import { existsSync } from "node:fs";

const PLATFORM_PACKAGES = {
  "darwin-arm64": "blood-gpu-darwin-arm64",
};

let cachedNativePromise = null;

async function loadPlatformModule() {
  const key = `${process.platform}-${process.arch}`;
  const pkgName = PLATFORM_PACKAGES[key];
  if (!pkgName) return null;

  try {
    const mod = await import(pkgName);
    const resolved = mod.default ?? mod;
    if (resolved && typeof resolved.binPath === "string" && existsSync(resolved.binPath)) {
      return resolved;
    }
  } catch {
    // Fallback to sibling package in a source checkout.
  }

  try {
    const localUrl = new URL(`../../${pkgName}/index.js`, import.meta.url);
    const mod = await import(localUrl.href);
    const resolved = mod.default ?? mod;
    if (resolved && typeof resolved.binPath === "string" && existsSync(resolved.binPath)) {
      return resolved;
    }
  } catch {
    return null;
  }

  return null;
}

export async function resolveNativePaths() {
  if (!cachedNativePromise) {
    cachedNativePromise = loadPlatformModule();
  }
  return cachedNativePromise;
}

async function requireNative() {
  const native = await resolveNativePaths();
  if (!native) {
    throw new Error(
      `blood-gpu has no prebuilt binary for ${process.platform}-${process.arch} (macOS 15+ arm64 is currently supported)`
    );
  }
  return native;
}

function runCli(binPath, args, input) {
  const res = spawnSync(binPath, args, {
    input,
    encoding: "utf8",
    maxBuffer: 64 * 1024 * 1024,
  });
  if (res.error) {
    throw new Error(`blood-gpu CLI failed to start: ${res.error.message}`);
  }
  if (res.status !== 0) {
    const stderr = (res.stderr || "").trim();
    const stdout = (res.stdout || "").trim();
    throw new Error(
      `blood-gpu CLI exited with code ${res.status}${stderr ? `: ${stderr}` : stdout ? `: ${stdout}` : ""}`
    );
  }
  return res.stdout;
}

function normalizeCompileEntry(raw) {
  return {
    id: String(raw.id ?? ""),
    ok: Boolean(raw.ok),
    msl: typeof raw.msl === "string" ? raw.msl : "",
    spv: Array.isArray(raw.spv) ? Uint32Array.from(raw.spv) : new Uint32Array(0),
    hlsl: typeof raw.hlsl === "string" ? raw.hlsl : "",
    glsl: typeof raw.glsl === "string" ? raw.glsl : "",
    wgsl: typeof raw.wgsl === "string" ? raw.wgsl : "",
    spvValid: Boolean(raw.spv_valid),
    mslBytes: Number(raw.msl_bytes ?? 0),
    spvWords: Number(raw.spv_words ?? 0),
    hlslBytes: Number(raw.hlsl_bytes ?? 0),
    glslBytes: Number(raw.glsl_bytes ?? 0),
    refused: Array.isArray(raw.refused) ? raw.refused.map(String) : [],
    error: typeof raw.error === "string" ? raw.error : undefined,
  };
}

export async function compileWgslBatch(items) {
  if (!Array.isArray(items) || items.length === 0) return [];
  const native = await requireNative();
  const payload =
    items
      .map((item, idx) =>
        JSON.stringify({
          id: item.id ?? `shader_${idx}`,
          wgsl: item.wgsl,
        })
      )
      .join("\n") + "\n";

  const stdout = runCli(native.binPath, ["--wgsl-ndjson"], payload);
  return stdout
    .split("\n")
    .map((line) => line.trim())
    .filter((line) => line.length > 0)
    .map((line) => normalizeCompileEntry(JSON.parse(line)));
}

export async function compileWgsl(wgsl, options = {}) {
  const [result] = await compileWgslBatch([{ id: options.id ?? "shader", wgsl }]);
  if (!result) {
    throw new Error("blood-gpu returned no output for WGSL shader");
  }
  return result;
}

export async function runLiveMetalDiff() {
  const native = await requireNative();
  const stdout = runCli(native.binPath, ["--live-metal-diff"]);
  return JSON.parse(stdout.trim());
}

export async function benchNaga(iterations = 40) {
  const native = await requireNative();
  const stdout = runCli(native.binPath, ["--bench-naga", String(iterations)]);
  return JSON.parse(stdout.trim());
}
