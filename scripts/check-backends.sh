#!/usr/bin/env bash
# Validate blood-gpu's SPIR-V, HLSL, and GLSL outputs with the real external validators
# (spirv-val, Microsoft DXC, Khronos glslangValidator) and compare against official
# Rust naga 31.0.1 as a control.
#
# Environment variables:
#   SPIRV_VAL      - Path to spirv-val (default: spirv-val on PATH)
#   DXC            - Path to dxc (default: dxc on PATH)
#   GLSLANG        - Path to glslangValidator (default: glslangValidator on PATH)
#   BLOOD_BIN      - Path to blood compiler (default: blood or ~/.blood/bin/blood)
#   BLOOD_DB       - Optional Blood store directory passed via --db
#   BLOOD_GPU_BIN  - Optional prebuilt blood-gpu CLI binary
#   ORACLE_BIN     - Optional prebuilt blood-gpu-oracle binary
#   NAGA_WGSL_DIR  - Optional directory of naga WGSL test inputs (auto-fetched if unset)
#   REPORT_JSON    - Optional path to write full per-shader JSON results
#   JOBS           - Parallel validator worker count (default: 2)

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SPIRV_VAL="${SPIRV_VAL:-$(command -v spirv-val 2>/dev/null || true)}"
DXC="${DXC:-$(command -v dxc 2>/dev/null || true)}"
GLSLANG="${GLSLANG:-$(command -v glslangValidator 2>/dev/null || true)}"
JOBS="${JOBS:-2}"

if [[ -z "$SPIRV_VAL" || ! -x "$SPIRV_VAL" ]]; then
    echo "error: SPIRV_VAL not found or not executable: '${SPIRV_VAL}'" >&2
    exit 2
fi
if [[ -z "$GLSLANG" || ! -x "$GLSLANG" ]]; then
    echo "error: GLSLANG not found or not executable: '${GLSLANG}'" >&2
    exit 2
fi
if [[ -n "$DXC" && ! -x "$DXC" ]]; then
    echo "error: DXC is set but not executable: '${DXC}'" >&2
    exit 2
fi

BLOOD_BIN="${BLOOD_BIN:-$(command -v blood 2>/dev/null || true)}"
if [[ -z "$BLOOD_BIN" && -x "$HOME/.blood/bin/blood" ]]; then
    BLOOD_BIN="$HOME/.blood/bin/blood"
fi

BLOOD_GPU_BIN="${BLOOD_GPU_BIN:-$ROOT_DIR/dist/bin/blood-gpu}"
if [[ ! -x "$BLOOD_GPU_BIN" ]]; then
    if [[ -z "$BLOOD_BIN" || ! -x "$BLOOD_BIN" ]]; then
        echo "error: blood compiler not found (set BLOOD_BIN or BLOOD_GPU_BIN)" >&2
        exit 2
    fi
    echo "==> Building blood-gpu CLI ($BLOOD_GPU_BIN)" >&2
    mkdir -p "$(dirname "$BLOOD_GPU_BIN")"
    BLOOD_ARGS=()
    if [[ -n "${BLOOD_DB:-}" ]]; then
        BLOOD_ARGS+=(--db "$BLOOD_DB")
    fi
    (
        cd "$ROOT_DIR"
        "$BLOOD_BIN" build ${BLOOD_ARGS[@]+"${BLOOD_ARGS[@]}"} blood_gpu.main --release -o "$BLOOD_GPU_BIN"
    ) >&2
    chmod +x "$BLOOD_GPU_BIN"
fi

ORACLE_BIN="${ORACLE_BIN:-$ROOT_DIR/oracle/target/release/blood-gpu-oracle}"
if [[ ! -x "$ORACLE_BIN" ]]; then
    echo "==> Building blood-gpu-oracle ($ORACLE_BIN)" >&2
    (
        cd "$ROOT_DIR/oracle"
        cargo build --release -j 2
    ) >&2
fi

NAGA_COMMIT="c1581b33f57e9fa48a2fa9dcaa2f7d367abd4951"
if [[ -z "${NAGA_WGSL_DIR:-}" ]]; then
    CACHE_REPO="${TMPDIR:-/tmp}/blood-gpu-naga-31.0.1-wgsl"
    NAGA_WGSL_DIR="$CACHE_REPO/naga/tests/in/wgsl"
    if [[ ! -d "$NAGA_WGSL_DIR" ]] || [[ -z "$(ls -A "$NAGA_WGSL_DIR"/*.wgsl 2>/dev/null || true)" ]]; then
        echo "==> Fetching naga 31.0.1 WGSL test inputs (commit $NAGA_COMMIT)" >&2
        rm -rf "$CACHE_REPO"
        mkdir -p "$CACHE_REPO"
        (
            cd "$CACHE_REPO"
            git init -q
            git remote add origin https://github.com/gfx-rs/wgpu.git
            git config core.sparseCheckout true
            printf "naga/tests/in/wgsl/\n" > .git/info/sparse-checkout
            git fetch -q --depth=1 origin "$NAGA_COMMIT"
            git checkout -q FETCH_HEAD
        ) >&2
    fi
fi

export ROOT_DIR SPIRV_VAL DXC GLSLANG BLOOD_GPU_BIN ORACLE_BIN NAGA_WGSL_DIR JOBS
export REPORT_JSON="${REPORT_JSON:-}"

python3 - << 'PYEOF'
import concurrent.futures
import glob
import json
import os
import re
import struct
import subprocess
import sys
import tempfile

ROOT_DIR = os.environ["ROOT_DIR"]
SPIRV_VAL = os.environ["SPIRV_VAL"]
DXC = os.environ.get("DXC", "")
GLSLANG = os.environ["GLSLANG"]
BLOOD_GPU_BIN = os.environ["BLOOD_GPU_BIN"]
ORACLE_BIN = os.environ["ORACLE_BIN"]
NAGA_WGSL_DIR = os.environ["NAGA_WGSL_DIR"]
REPORT_JSON = os.environ.get("REPORT_JSON", "")
JOBS = max(1, min(int(os.environ.get("JOBS", "2")), 4))

OUTPUT_DECL = "@group(0) @binding(0) var<storage, read_write> o: array<u32, 64>;\n"
TEXTURES_DECL = """@group(0) @binding(1) var t: texture_2d<f32>;
@group(0) @binding(2) var s: sampler;
@group(0) @binding(3) var st: texture_storage_2d<rgba8unorm, write>;
@group(0) @binding(4) var d: texture_depth_2d;
@group(0) @binding(5) var cs: sampler_comparison;
@group(0) @binding(6) var ta: texture_2d_array<f32>;
"""


def load_gpu_cases():
    path = os.path.join(ROOT_DIR, "oracle", "gpu", "cases.txt")
    with open(path, "r", encoding="utf-8") as f:
        text = f.read()
    shaders = []
    parts = text.split("\n### ")
    for part in parts[1:]:
        head, body = part.split("\n", 1)
        words = head.split()
        name = words[0]
        flags = set(words[1:])
        directives = []
        rest = []
        for line in body.splitlines():
            if line.startswith("enable ") or line.startswith("diagnostic("):
                directives.append(line + "\n")
            else:
                rest.append(line + "\n")
        body_clean = "".join(rest)
        src = "".join(directives)
        if "@binding(0)" not in body_clean:
            src += OUTPUT_DECL
        if "!tex" in flags:
            src += TEXTURES_DECL
        if "fn main" in body_clean:
            src += body_clean
        else:
            src += f"@compute @workgroup_size(1) fn main() {{\n{body_clean}\n}}\n"
        shaders.append({"id": f"cases/{name}", "group": "cases", "wgsl": src})
    return shaders


def load_native_scenes():
    scenes_dir = os.path.join(ROOT_DIR, "tests", "native", "scenes")
    # Match the exact multi-file shader assemblies in tests/native/scenes/*.c
    assembled = [
        ("deferred", ["a_common.wgsl", "deferred.wgsl", "deferred_light.wgsl"]),
        ("gpu_driven", ["a_common.wgsl", "gpu_driven.wgsl"]),
        ("pbr_setup", ["a_common.wgsl", "pbr_setup.wgsl"]),
        ("pbr_shadows", ["a_common.wgsl", "pbr_shadows.wgsl"]),
    ]
    used_files = set()
    shaders = []
    for name, files in assembled:
        chunks = []
        ok = True
        for fn in files:
            p = os.path.join(scenes_dir, fn)
            if not os.path.isfile(p):
                ok = False
                break
            used_files.add(fn)
            with open(p, "r", encoding="utf-8") as f:
                chunks.append(f.read())
        if ok:
            shaders.append({
                "id": f"scenes/{name}",
                "group": "scenes",
                "wgsl": "\n".join(chunks),
            })
    for p in sorted(glob.glob(os.path.join(scenes_dir, "*.wgsl"))):
        fn = os.path.basename(p)
        if fn in used_files:
            continue
        stem = os.path.splitext(fn)[0]
        with open(p, "r", encoding="utf-8") as f:
            shaders.append({
                "id": f"scenes/{stem}",
                "group": "scenes",
                "wgsl": f.read(),
            })
    shaders.sort(key=lambda x: x["id"])
    return shaders


def load_native_shaders():
    shaders_dir = os.path.join(ROOT_DIR, "tests", "native", "shaders")
    shaders = []
    for p in sorted(glob.glob(os.path.join(shaders_dir, "*.wgsl"))):
        stem = os.path.splitext(os.path.basename(p))[0]
        with open(p, "r", encoding="utf-8") as f:
            shaders.append({
                "id": f"shaders/{stem}",
                "group": "shaders",
                "wgsl": f.read(),
            })
    return shaders


def load_naga_wgsl():
    shaders = []
    for p in sorted(glob.glob(os.path.join(NAGA_WGSL_DIR, "*.wgsl"))):
        stem = os.path.splitext(os.path.basename(p))[0]
        with open(p, "r", encoding="utf-8") as f:
            shaders.append({
                "id": f"naga/{stem}",
                "group": "naga",
                "wgsl": f.read(),
            })
    return shaders


def run_ndjson_chunked(cmd, items, chunk_size=24):
    """Run an NDJSON compiler in chunks; if a chunk fails or traps, fall back per-item."""
    results = {}

    def run_batch(batch):
        payload = "".join(
            json.dumps({"id": s["id"], "wgsl": s["wgsl"]}) + "\n" for s in batch
        )
        try:
            proc = subprocess.run(
                cmd,
                input=payload,
                text=True,
                capture_output=True,
                timeout=120,
            )
        except subprocess.TimeoutExpired:
            return None, "compiler timed out"
        lines = [ln for ln in proc.stdout.splitlines() if ln.strip()]
        if proc.returncode != 0 or len(lines) != len(batch):
            err = (proc.stderr or "").strip()
            return None, f"compiler crashed (exit {proc.returncode}): {err[:300]}"
        parsed = []
        for ln in lines:
            try:
                parsed.append(json.loads(ln))
            except json.JSONDecodeError as e:
                return None, f"malformed JSON from compiler: {e}"
        return parsed, None

    for i in range(0, len(items), chunk_size):
        batch = items[i : i + chunk_size]
        parsed, err = run_batch(batch)
        if parsed is not None:
            for item in parsed:
                results[item["id"]] = item
        else:
            for s in batch:
                one, one_err = run_batch([s])
                if one is not None:
                    results[one[0]["id"]] = one[0]
                else:
                    results[s["id"]] = {
                        "id": s["id"],
                        "ok": False,
                        "crashed": True,
                        "error": one_err,
                    }
    return results


def spv_header_version(words):
    if len(words) < 5:
        return (1, 0)
    w1 = words[1]
    return ((w1 >> 16) & 0xFF, (w1 >> 8) & 0xFF)


def validate_spv(words, tmpdir, tag):
    if not words:
        return False, "empty SPIR-V output"
    spv_path = os.path.join(tmpdir, f"{tag}.spv")
    with open(spv_path, "wb") as f:
        f.write(struct.pack("<" + "I" * len(words), *words))
    major, minor = spv_header_version(words)
    if (major, minor) <= (1, 3):
        envs = ["vulkan1.1", "vulkan1.2", "vulkan1.3", "vulkan1.4"]
    elif (major, minor) == (1, 4):
        envs = ["vulkan1.1spv1.4", "vulkan1.2", "vulkan1.3", "vulkan1.4"]
    elif (major, minor) == (1, 5):
        envs = ["vulkan1.2", "vulkan1.3", "vulkan1.4"]
    else:
        envs = ["vulkan1.3", "vulkan1.4"]

    last_msg = ""
    for idx, env in enumerate(envs):
        proc = subprocess.run(
            [SPIRV_VAL, "--target-env", env, spv_path],
            text=True,
            capture_output=True,
        )
        if proc.returncode == 0:
            return True, f"ok ({env})"
        msg = ((proc.stderr or "") + "\n" + (proc.stdout or "")).strip()
        last_msg = f"[{env}] {msg}"
        # Escalate only if the rejection is specifically a minimum Vulkan / SPIR-V version requirement.
        version_req = (
            "requires Vulkan " in msg
            or "requires SPIR-V " in msg
            or "is not allowed by Vulkan " in msg
            or "Invalid SPIR-V binary version" in msg
            or "needs Vulkan " in msg
        )
        if not version_req or idx + 1 == len(envs):
            return False, last_msg
    return False, last_msg


HLSL_FN_RE = re.compile(
    r"^(?:[A-Za-z_][A-Za-z0-9_<>,\s]*?)\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(",
    re.MULTILINE,
)


def extract_hlsl_functions(hlsl_src):
    names = []
    for m in HLSL_FN_RE.finditer(hlsl_src):
        name = m.group(1)
        if name not in ("if", "for", "while", "switch", "return", "struct", "cbuffer"):
            names.append(name)
    return names


def resolve_blood_hlsl_entry_names(hlsl_src, entry_points):
    """Map each WGSL entry point to its emitted HLSL function name in Blood's output."""
    defined = extract_hlsl_functions(hlsl_src)
    defined_set = set(defined)
    used = set()
    resolved = []
    for ep in entry_points:
        raw = ep["name"]
        # Try exact, raw_, raw_1..raw_16, or sanitized variants
        sanitized = re.sub(r"[^A-Za-z0-9_]", "_", raw)
        candidates = [raw, f"{raw}_"]
        for k in range(1, 20):
            candidates.append(f"{raw}_{k}")
        if sanitized != raw:
            candidates.extend([sanitized, f"{sanitized}_"])
            for k in range(1, 20):
                candidates.append(f"{sanitized}_{k}")
        picked = None
        for cand in candidates:
            if cand in defined_set and cand not in used:
                picked = cand
                used.add(cand)
                break
        if picked is None:
            # Fallback: any defined function starting with raw
            for d in defined:
                if d.startswith(raw) and d not in used:
                    picked = d
                    used.add(d)
                    break
        resolved.append(picked or raw)
    return resolved


STAGE_TO_DXC_PREFIX = {
    "vertex": "vs",
    "fragment": "ps",
    "compute": "cs",
    "mesh": "ms",
    "task": "as",
}


def validate_hlsl(hlsl_src, entry_points, emitted_names, tmpdir, tag):
    if not DXC:
        return None, "dxc not configured", {}
    if not entry_points:
        return None, "no entry points", {}
    hlsl_path = os.path.join(tmpdir, f"{tag}.hlsl")
    out_path = os.path.join(tmpdir, f"{tag}.dxil")
    with open(hlsl_path, "w", encoding="utf-8") as f:
        f.write(hlsl_src)

    needs_16bit = bool(re.search(r"\b(?:float16_t|uint16_t|int16_t|min16\w+)\b", hlsl_src))
    needs_65 = "RayQuery<" in hlsl_src
    needs_66 = bool(re.search(r"\b(?:uint64_t|int64_t|pack_s8|pack_u8|unpack_s8s32|unpack_u8u32|dot4add_)\b", hlsl_src))

    errors = {}
    for ep, fn_name in zip(entry_points, emitted_names):
        if fn_name is None:
            return None, f"entry point {ep['name']} refused", {}
        stage = ep["stage"]
        prefix = STAGE_TO_DXC_PREFIX.get(stage)
        if prefix is None:
            # Ray tracing stages compile as lib_6_3
            attempts = [("lib_6_3", None, [])]
        else:
            attempts = []
            if prefix in ("ms", "as") or needs_65:
                attempts.append((f"{prefix}_6_5", fn_name, ["-enable-16bit-types"] if needs_16bit else []))
                attempts.append((f"{prefix}_6_6", fn_name, ["-enable-16bit-types"] if needs_16bit else []))
            elif needs_66:
                attempts.append((f"{prefix}_6_6", fn_name, ["-enable-16bit-types"] if needs_16bit else []))
                attempts.append((f"{prefix}_6_7", fn_name, ["-enable-16bit-types"] if needs_16bit else []))
            elif needs_16bit:
                attempts.append((f"{prefix}_6_2", fn_name, ["-enable-16bit-types"]))
                attempts.append((f"{prefix}_6_6", fn_name, ["-enable-16bit-types"]))
            else:
                attempts.append((f"{prefix}_6_0", fn_name, []))
                attempts.append((f"{prefix}_6_2", fn_name, ["-enable-16bit-types"]))
                attempts.append((f"{prefix}_6_6", fn_name, ["-enable-16bit-types"]))

        ep_ok = False
        ep_err = ""
        for idx, (profile, entry_arg, extra) in enumerate(attempts):
            cmd = [DXC, "-HV", "2018", "-T", profile]
            if entry_arg is not None:
                cmd += ["-E", entry_arg]
            cmd += extra + ["-Fo", out_path, hlsl_path]
            proc = subprocess.run(cmd, text=True, capture_output=True)
            if proc.returncode == 0:
                ep_ok = True
                break
            msg = ((proc.stderr or "") + "\n" + (proc.stdout or "")).strip()
            ep_err = f"[{ep['name']} -> {fn_name}, {profile}] {msg}"
            sm_upgrade = (
                "requires shader model" in msg.lower()
                or "only supported in shader model" in msg.lower()
                or "enable-16bit-types" in msg.lower()
                or "requires sm 6." in msg.lower()
            )
            if not sm_upgrade or idx + 1 == len(attempts):
                break
        if not ep_ok:
            errors[(ep["name"], stage)] = ep_err

    if errors:
        return False, "\n".join(errors.values()), errors
    return True, "ok", {}


STAGE_TO_GLSLANG = {
    "vertex": "vert",
    "fragment": "frag",
    "compute": "comp",
    "task": "task",
    "mesh": "mesh",
    "rgen": "rgen",
    "rmiss": "rmiss",
    "rahit": "rahit",
    "rchit": "rchit",
}


def split_blood_glsl(glsl_src):
    if not glsl_src.strip():
        return []
    parts = re.split(r"(?m)(?=^#version\b)", glsl_src)
    return [p.strip() + "\n" for p in parts if p.strip()]


def validate_glsl_entries(entries, tmpdir, tag):
    """entries: list of (ep_name, stage, source_or_None)."""
    if not entries:
        return None, "no entry points", {}
    errors = {}
    for idx, (ep_name, stage, src) in enumerate(entries):
        if not src:
            return None, f"entry point {ep_name} refused", {}
        sflag = STAGE_TO_GLSLANG.get(stage)
        if not sflag:
            return None, f"unsupported stage {stage}", {}
        glsl_path = os.path.join(tmpdir, f"{tag}_{idx}.{sflag}")
        with open(glsl_path, "w", encoding="utf-8") as f:
            f.write(src)
        proc = subprocess.run(
            [GLSLANG, "-S", sflag, glsl_path],
            text=True,
            capture_output=True,
        )
        if proc.returncode != 0:
            msg = ((proc.stdout or "") + "\n" + (proc.stderr or "")).strip()
            errors[(ep_name, stage)] = f"[{ep_name} ({stage})] {msg}"
    if errors:
        return False, "\n".join(errors.values()), errors
    return True, "ok", {}


def main():
    shaders = (
        load_gpu_cases()
        + load_native_scenes()
        + load_native_shaders()
        + load_naga_wgsl()
    )
    print(f"Loaded {len(shaders)} input WGSL shaders "
          f"(cases={sum(s['group']=='cases' for s in shaders)}, "
          f"scenes={sum(s['group']=='scenes' for s in shaders)}, "
          f"shaders={sum(s['group']=='shaders' for s in shaders)}, "
          f"naga={sum(s['group']=='naga' for s in shaders)})", file=sys.stderr)

    print("Compiling with official Rust naga 31.0.1...", file=sys.stderr)
    naga_res = run_ndjson_chunked([ORACLE_BIN, "compile-backends"], shaders, chunk_size=32)

    # Filter out any shaders that official Rust naga 31.0.1 itself rejects as invalid WGSL
    # (keep track of them so nothing is hidden).
    valid_wgsl_shaders = []
    naga_wgsl_rejected = []
    for s in shaders:
        nr = naga_res.get(s["id"], {})
        if nr.get("ok"):
            valid_wgsl_shaders.append(s)
        else:
            naga_wgsl_rejected.append((s["id"], nr.get("error", "unknown")))
    if naga_wgsl_rejected:
        print(f"Note: {len(naga_wgsl_rejected)} shaders rejected by official Rust naga WGSL front-end/validator (excluded from valid-WGSL table):", file=sys.stderr)
        for sid, err in naga_wgsl_rejected[:10]:
            first = (err or "").splitlines()[0] if err else ""
            print(f"  - {sid}: {first[:140]}", file=sys.stderr)

    print(f"Compiling {len(valid_wgsl_shaders)} valid WGSL shaders with blood-gpu...", file=sys.stderr)
    blood_res = run_ndjson_chunked([BLOOD_GPU_BIN, "--wgsl-ndjson"], valid_wgsl_shaders, chunk_size=24)

    def check_one(s):
        sid = s["id"]
        nr = naga_res[sid]
        br = blood_res[sid]
        eps = nr.get("entry_points", [])
        safe_tag = re.sub(r"[^A-Za-z0-9_]", "_", sid)

        rec = {
            "id": sid,
            "group": s["group"],
            "entry_points": eps,
            "blood_ok": bool(br.get("ok")),
            "blood_crashed": bool(br.get("crashed")),
            "blood_error": br.get("error", ""),
            "blood_refused": br.get("refused", []),
            "backends": {},
        }

        with tempfile.TemporaryDirectory() as td:
            # --- SPIR-V ---
            b_spv = br.get("spv") if br.get("spv_words", 0) > 0 else None
            n_spv = nr.get("spv")
            if b_spv is None:
                rec["backends"]["spv"] = {"status": "refused", "blood_err": "; ".join([e for e in [br.get("error")] if e] + br.get("refused", []))}
            else:
                b_ok, b_msg = validate_spv(b_spv, td, f"b_{safe_tag}")
                if b_ok:
                    rec["backends"]["spv"] = {"status": "valid", "msg": b_msg}
                else:
                    if n_spv is None:
                        rec["backends"]["spv"] = {
                            "status": "invalid_naga_refused",
                            "blood_msg": b_msg,
                            "naga_err": nr.get("spv_error"),
                        }
                    else:
                        n_ok, n_msg = validate_spv(n_spv, td, f"n_{safe_tag}")
                        rec["backends"]["spv"] = {
                            "status": "also_invalid_naga" if not n_ok else "invalid_ours_only",
                            "blood_msg": b_msg,
                            "naga_msg": n_msg,
                        }

            # --- HLSL ---
            if not DXC:
                rec["backends"]["hlsl"] = {"status": "not_run"}
            elif not eps:
                rec["backends"]["hlsl"] = {"status": "no_entry_points"}
            else:
                b_hlsl = br.get("hlsl") if br.get("hlsl_bytes", 0) > 0 else None
                n_hlsl = nr.get("hlsl")
                if not b_hlsl:
                    rec["backends"]["hlsl"] = {"status": "refused", "blood_err": "; ".join([e for e in [br.get("error")] if e] + br.get("refused", []))}
                else:
                    b_ep_names = resolve_blood_hlsl_entry_names(b_hlsl, eps)
                    b_ok, b_msg, b_ep_errs = validate_hlsl(b_hlsl, eps, b_ep_names, td, f"b_{safe_tag}")
                    if b_ok:
                        rec["backends"]["hlsl"] = {"status": "valid", "msg": b_msg}
                    else:
                        if not n_hlsl:
                            rec["backends"]["hlsl"] = {
                                "status": "invalid_naga_refused",
                                "blood_msg": b_msg,
                                "naga_err": nr.get("hlsl_error"),
                            }
                        else:
                            n_ep_names = nr.get("hlsl_entry_points", [])
                            n_ok, n_msg, n_ep_errs = validate_hlsl(n_hlsl, eps, n_ep_names, td, f"n_{safe_tag}")
                            if n_ok is None:
                                status = "invalid_naga_refused"
                            elif n_ok or any(k not in n_ep_errs for k in b_ep_errs):
                                status = "invalid_ours_only"
                            else:
                                status = "also_invalid_naga"
                            rec["backends"]["hlsl"] = {
                                "status": status,
                                "blood_msg": b_msg,
                                "naga_msg": n_msg,
                            }

            # --- GLSL ---
            if not eps:
                rec["backends"]["glsl"] = {"status": "no_entry_points"}
            else:
                b_glsl = br.get("glsl") if br.get("glsl_bytes", 0) > 0 else None
                if not b_glsl:
                    rec["backends"]["glsl"] = {"status": "refused", "blood_err": "; ".join([e for e in [br.get("error")] if e] + br.get("refused", []))}
                else:
                    b_chunks = split_blood_glsl(b_glsl)
                    if len(b_chunks) != len(eps):
                        b_ok = False
                        b_msg = f"expected {len(eps)} GLSL shader units (one per entry point), got {len(b_chunks)}"
                        b_ep_errs = {("_module", ""): b_msg}
                    else:
                        b_entries = [
                            (ep["name"], ep["stage"], chunk)
                            for ep, chunk in zip(eps, b_chunks)
                        ]
                        b_ok, b_msg, b_ep_errs = validate_glsl_entries(b_entries, td, f"b_{safe_tag}")
                    if b_ok:
                        rec["backends"]["glsl"] = {"status": "valid", "msg": b_msg}
                    else:
                        n_glsl_list = nr.get("glsl", [])
                        if not n_glsl_list or any(not g.get("source") for g in n_glsl_list):
                            rec["backends"]["glsl"] = {
                                "status": "invalid_naga_refused",
                                "blood_msg": b_msg,
                                "naga_err": "; ".join(
                                    f"{g['name']}: {g.get('error')}"
                                    for g in n_glsl_list if g.get("error")
                                ),
                            }
                        else:
                            n_entries = [
                                (g["name"], g["stage"], g["source"])
                                for g in n_glsl_list
                            ]
                            n_ok, n_msg, n_ep_errs = validate_glsl_entries(n_entries, td, f"n_{safe_tag}")
                            if n_ok is None:
                                status = "invalid_naga_refused"
                            elif n_ok or any(k not in n_ep_errs for k in b_ep_errs):
                                status = "invalid_ours_only"
                            else:
                                status = "also_invalid_naga"
                            rec["backends"]["glsl"] = {
                                "status": status,
                                "blood_msg": b_msg,
                                "naga_msg": n_msg,
                            }
        return rec

    print(f"Validating with real tools (jobs={JOBS})...", file=sys.stderr)
    records = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=JOBS) as ex:
        for rec in ex.map(check_one, valid_wgsl_shaders):
            records.append(rec)

    if REPORT_JSON:
        with open(REPORT_JSON, "w", encoding="utf-8") as f:
            json.dump({
                "total_loaded": len(shaders),
                "naga_wgsl_rejected": naga_wgsl_rejected,
                "records": records,
            }, f, indent=2)

    # Print summary table
    crashed_count = sum(1 for r in records if r["blood_crashed"])
    print("")
    print(f"Backend Validation Summary ({len(records)} valid WGSL shaders"
          f"{f', {crashed_count} blood-gpu traps' if crashed_count else ''}"
          f"{f', {len(naga_wgsl_rejected)} excluded by naga WGSL front-end' if naga_wgsl_rejected else ''})")
    print("")
    header = f"{'Backend':<10} {'Valid':>8} {'Refused':>10} {'INVALID':>10} {'Also inv (naga)':>16} {'No EP':>8} {'Total':>8}"
    print(header)
    print("-" * len(header))

    invalid_ours_naga_ok = 0
    for key, label in [("spv", "SPIR-V"), ("hlsl", "HLSL"), ("glsl", "GLSL")]:
        c_valid = sum(1 for r in records if r["backends"][key]["status"] == "valid")
        c_refused = sum(1 for r in records if r["backends"][key]["status"] == "refused")
        c_inv_only = sum(1 for r in records if r["backends"][key]["status"] == "invalid_ours_only")
        c_inv_nref = sum(1 for r in records if r["backends"][key]["status"] == "invalid_naga_refused")
        c_inv_both = sum(1 for r in records if r["backends"][key]["status"] == "also_invalid_naga")
        c_no_ep = sum(1 for r in records if r["backends"][key]["status"] == "no_entry_points")
        c_not_run = sum(1 for r in records if r["backends"][key]["status"] == "not_run")
        c_inv_total = c_inv_only + c_inv_nref
        invalid_ours_naga_ok += c_inv_only
        if c_not_run == len(records):
            print(f"{label:<10} {'not run':>8} {'-':>10} {'-':>10} {'-':>16} {'-':>8} {len(records):>8}")
        else:
            note = f" ({c_inv_only} naga-ok, {c_inv_nref} naga-ref)" if c_inv_nref else ""
            print(f"{label:<10} {c_valid:>8} {c_refused:>10} {c_inv_total:>10} {c_inv_both:>16} {c_no_ep:>8} {len(records):>8}{note}")

    print("")
    print("Breakdown by corpus:")
    for grp in ["cases", "scenes", "shaders", "naga"]:
        sub = [r for r in records if r["group"] == grp]
        parts = []
        for key, label in [("spv", "SPV"), ("hlsl", "HLSL"), ("glsl", "GLSL")]:
            v = sum(1 for r in sub if r["backends"][key]["status"] == "valid")
            rf = sum(1 for r in sub if r["backends"][key]["status"] == "refused")
            inv = sum(1 for r in sub if r["backends"][key]["status"] in ("invalid_ours_only", "invalid_naga_refused"))
            both = sum(1 for r in sub if r["backends"][key]["status"] == "also_invalid_naga")
            parts.append(f"{label}: {v} ok / {rf} ref / {inv} INV / {both} both-inv")
        print(f"  {grp:<8} ({len(sub):>3}): " + " | ".join(parts))

    if invalid_ours_naga_ok > 0:
        print(f"\nFAIL: {invalid_ours_naga_ok} shader/backend output(s) are INVALID with blood-gpu while official Rust naga produces valid output.")
        sys.exit(1)
    print("\nPASS: No INVALID outputs that official Rust naga gets right.")


if __name__ == "__main__":
    main()
PYEOF
