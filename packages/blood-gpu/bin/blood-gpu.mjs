#!/usr/bin/env node
import { spawnSync } from "node:child_process";
import { resolveNativePaths } from "../dist/index.js";

const native = await resolveNativePaths();
if (!native) {
  console.error(
    `blood-gpu: no prebuilt Apple silicon binary available for ${process.platform}-${process.arch}. ` +
      `macOS 15+ on arm64 is currently supported.`
  );
  process.exit(1);
}

const args = process.argv.slice(2);
if (args.length === 1) {
  if (args[0] === "--dylib-path") {
    process.stdout.write(`${native.dylibPath}\n`);
    process.exit(0);
  }
  if (args[0] === "--lib-dir") {
    process.stdout.write(`${native.libDir}\n`);
    process.exit(0);
  }
  if (args[0] === "--include-dir") {
    process.stdout.write(`${native.includeDir}\n`);
    process.exit(0);
  }
}

const res = spawnSync(native.binPath, args, { stdio: "inherit" });
if (res.error) {
  console.error(`blood-gpu: failed to launch ${native.binPath}: ${res.error.message}`);
  process.exit(1);
}
process.exit(res.status ?? 1);
