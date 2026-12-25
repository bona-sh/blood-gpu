import assert from "node:assert/strict";
import { existsSync } from "node:fs";
import { spawnSync } from "node:child_process";
import { test } from "node:test";
import { fileURLToPath } from "node:url";
import {
  benchNaga,
  compileWgsl,
  compileWgslBatch,
  resolveNativePaths,
  runLiveMetalDiff,
} from "./dist/index.js";

const cliBin = fileURLToPath(new URL("./bin/blood-gpu.mjs", import.meta.url));

test("resolves prebuilt darwin-arm64 binaries and headers", async () => {
  const paths = await resolveNativePaths();
  assert.ok(paths, "expected native paths on darwin-arm64");
  assert.equal(paths.platform, "darwin-arm64");
  assert.ok(existsSync(paths.binPath), `missing CLI at ${paths.binPath}`);
  assert.ok(existsSync(paths.dylibPath), `missing dylib at ${paths.dylibPath}`);
  assert.ok(existsSync(paths.webgpuHeaderPath), `missing webgpu.h at ${paths.webgpuHeaderPath}`);
  assert.ok(existsSync(paths.wgpuHeaderPath), `missing wgpu.h at ${paths.wgpuHeaderPath}`);
});

test("CLI prints library and header paths", () => {
  for (const flag of ["--dylib-path", "--lib-dir", "--include-dir"]) {
    const res = spawnSync(process.execPath, [cliBin, flag], { encoding: "utf8" });
    assert.equal(res.status, 0, `${flag} failed: ${res.stderr}`);
    assert.ok(existsSync(res.stdout.trim()), `${flag} path does not exist: ${res.stdout}`);
  }
});

test("compiles WGSL to Metal, SPIR-V, HLSL, GLSL, and WGSL", async () => {
  const wgsl = `
@group(0) @binding(0) var<storage, read_write> out: array<f32>;
@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) id: vec3<u32>) {
  out[id.x] = f32(id.x) * 2.0;
}
`;
  const res = await compileWgsl(wgsl, { id: "scale" });
  assert.equal(res.id, "scale");
  assert.equal(res.ok, true, res.error);
  assert.ok(res.msl.includes("kernel void"), "expected Metal kernel output");
  assert.ok(res.spv.length > 0 && res.spv[0] === 0x07230203, "expected valid SPIR-V magic");
  assert.equal(res.spvValid, true);
  assert.ok(res.hlsl.length > 0, "expected HLSL output");
  assert.ok(res.glsl.length > 0, "expected GLSL output");
  assert.ok(res.wgsl.length > 0, "expected WGSL output");
});

test("rejects invalid WGSL cleanly and batches multiple shaders", async () => {
  const results = await compileWgslBatch([
    { id: "ok_shader", wgsl: "@compute @workgroup_size(1) fn main() {}" },
    { id: "bad_shader", wgsl: "fn broken( {}" },
  ]);
  assert.equal(results.length, 2);
  assert.equal(results[0].ok, true);
  assert.equal(results[1].ok, false);
  assert.ok(results[1].error && results[1].error.length > 0);
});

test("runs Naga benchmark and live Metal GPU diff", async () => {
  const bench = await benchNaga(5);
  assert.equal(bench.ok, true);
  assert.ok(bench.corpus_shaders > 0);
  assert.ok(bench.wgsl_to_msl_us_per_shader > 0);

  const live = await runLiveMetalDiff();
  assert.equal(live.ok, true);
  assert.equal(live.saxpy.verified, true);
  assert.equal(live.saxpy.max_abs_err, 0);
  assert.equal(live.triangle.verified, true);
  assert.equal(live.triangle.fnv1a, "0x26c852ec2ad5d53d");
});
