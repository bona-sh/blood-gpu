#!/usr/bin/env bash
# Reproducible standalone build script for blood-gpu distributable artifacts.
# Outputs into dist/:
#   - dist/lib/libblood_gpu_core.{dylib,so}
#   - dist/lib/libblood_gpu.{dylib,so}
#   - dist/include/webgpu_blood_core.h
#   - dist/include/webgpu.h
#   - dist/bin/blood-gpu (when pkg/blood_gpu/cli.blood exists)
#
# Environment variables:
#   BLOOD_BIN  - Path to blood compiler binary (default: blood)
#   BLOOD_DB   - Optional Blood store directory passed via --db (for isolated builds)
#   CC         - C11 compiler (default: cc)
#   DIST_DIR   - Output directory (default: <repo>/dist)

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DIST_DIR="${DIST_DIR:-$ROOT_DIR/dist}"
BLOOD_BIN="${BLOOD_BIN:-blood}"
CC_BIN="${CC:-cc}"

BLOOD_ARGS=()
if [[ -n "${BLOOD_DB:-}" ]]; then
    BLOOD_ARGS+=(--db "$BLOOD_DB")
fi

OS_NAME="$(uname -s)"
if [[ "$OS_NAME" == "Darwin" ]]; then
    SHLIB_EXT="dylib"
else
    SHLIB_EXT="so"
fi

CORE_LIB="$DIST_DIR/lib/libblood_gpu_core.$SHLIB_EXT"
PUBLIC_LIB="$DIST_DIR/lib/libblood_gpu.$SHLIB_EXT"
CORE_HDR="$DIST_DIR/include/webgpu_blood_core.h"
PUBLIC_HDR="$DIST_DIR/include/webgpu.h"
CLI_BIN="$DIST_DIR/bin/blood-gpu"

mkdir -p "$DIST_DIR/lib" "$DIST_DIR/include" "$DIST_DIR/bin"

echo "==> [1/5] Building Blood core shared library ($CORE_LIB) + header ($CORE_HDR)"
(
    cd "$ROOT_DIR"
    "$BLOOD_BIN" build ${BLOOD_ARGS[@]+"${BLOOD_ARGS[@]}"} wgpu_api.main \
        --release \
        --emit cdylib \
        --emit-header "$CORE_HDR" \
        -o "$CORE_LIB"
)

if [[ "$OS_NAME" == "Darwin" ]]; then
    install_name_tool -id "@rpath/libblood_gpu_core.dylib" "$CORE_LIB"
    codesign --force --sign - "$CORE_LIB" 2>/dev/null || true
fi

echo "==> [2/5] Building fast C11 umbrella library ($PUBLIC_LIB)"
FAST_C="$ROOT_DIR/pkg/wgpu_api/csrc/wgpu_fast_cabi.c"
if [[ "$OS_NAME" == "Darwin" ]]; then
    "$CC_BIN" -O3 -std=c11 -shared -fPIC \
        "$FAST_C" \
        -Wl,-reexport_library,"$CORE_LIB" \
        -Wl,-rpath,@loader_path \
        -Wl,-install_name,@rpath/libblood_gpu.dylib \
        -o "$PUBLIC_LIB"
else
    "$CC_BIN" -O3 -std=c11 -shared -fPIC \
        "$FAST_C" \
        -L"$DIST_DIR/lib" -Wl,--no-as-needed -lblood_gpu_core \
        -Wl,-rpath,'$ORIGIN' \
        -Wl,-soname,libblood_gpu.so \
        -ldl \
        -o "$PUBLIC_LIB"
fi

echo "==> [3/5] Installing and verifying C11 headers ($PUBLIC_HDR)"
cp "$ROOT_DIR/pkg/wgpu_api/include/webgpu.h" "$PUBLIC_HDR"
"$CC_BIN" -fsyntax-only -std=c11 -Wall -Wextra -I"$DIST_DIR/include" -x c "$PUBLIC_HDR"

EXPORT_COUNT=$(
    cat "$CORE_HDR" "$PUBLIC_HDR" \
    | grep -E '^extern .*wgpu' \
    | wc -l \
    | tr -d ' '
)
echo "    Header syntax clean (-std=c11 -Wall -Wextra); $EXPORT_COUNT wgpu* C ABI exports."

echo "==> [4/5] Checking for blood-gpu CLI (pkg/blood_gpu/cli.blood)"
if [[ -f "$ROOT_DIR/pkg/blood_gpu/cli.blood" ]]; then
    echo "    Building $CLI_BIN"
    (
        cd "$ROOT_DIR"
        "$BLOOD_BIN" build ${BLOOD_ARGS[@]+"${BLOOD_ARGS[@]}"} blood_gpu.main \
            --release \
            -o "$CLI_BIN"
    )
    chmod +x "$CLI_BIN"
else
    echo "    pkg/blood_gpu/cli.blood not present; skipping CLI binary."
fi

echo "==> [5/5] Smoke-testing $PUBLIC_LIB with C11 consumer (cc -O3)"
SMOKE_TMP="$(mktemp -d "${TMPDIR:-/tmp}/blood-gpu-smoke.XXXXXX")"
trap 'rm -rf "$SMOKE_TMP"' EXIT
SMOKE_BIN="$SMOKE_TMP/cabi_consumer"

if [[ "$OS_NAME" == "Darwin" ]]; then
    "$CC_BIN" -O3 -std=c11 -Wall -Wextra \
        -I"$DIST_DIR/include" \
        "$ROOT_DIR/pkg/wgpu_api/tests/cabi_consumer.c" \
        -L"$DIST_DIR/lib" -lblood_gpu \
        -Wl,-rpath,"$DIST_DIR/lib" \
        -o "$SMOKE_BIN"
else
    "$CC_BIN" -O3 -std=c11 -Wall -Wextra \
        -I"$DIST_DIR/include" \
        "$ROOT_DIR/pkg/wgpu_api/tests/cabi_consumer.c" \
        -L"$DIST_DIR/lib" -lblood_gpu \
        -Wl,-rpath,"$DIST_DIR/lib" \
        -o "$SMOKE_BIN"
fi

SMOKE_JSON="$("$SMOKE_BIN")"
echo "    C11 consumer passed: $SMOKE_JSON"

echo ""
echo "blood-gpu dist build complete:"
ls -lh "$DIST_DIR/lib" "$DIST_DIR/include"
if [[ -x "$CLI_BIN" ]]; then
    ls -lh "$CLI_BIN"
fi
