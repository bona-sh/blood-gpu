#!/usr/bin/env bash
# Full blood-gpu verification gate:
#   1. blood check --all-errors
#   2. blood lint across all workspace packages
#   3. blood test --release across all workspace packages
#      (with MTL_DEBUG_LAYER=1 for wgpu_hal_metal and blood_gpu)
#   4. blood test --engine native --release pkg/wgpu_types
#   5. scripts/build-dist.sh + C11 header & consumer check
#   6. scripts/verify-native.sh: libwgpu_native.dylib against the official release on the GPU (Apple silicon only)
#   7. oracle Rust wgpu 31.0.1 cargo test --release + API differential + live GPU differential
#
# Environment variables:
#   BLOOD_BIN  - Path to blood compiler binary (default: blood)
#   BLOOD_DB   - Optional Blood store directory passed via --db

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BLOOD_BIN="${BLOOD_BIN:-blood}"

BLOOD_ARGS=()
if [[ -n "${BLOOD_DB:-}" ]]; then
    BLOOD_ARGS+=(--db "$BLOOD_DB")
fi

PACKAGES=(
    "pkg/wgpu_types_core"
    "pkg/naga_ir_core"
    "pkg/wgpu_types"
    "pkg/naga_ir"
    "pkg/naga_wgsl"
    "pkg/naga_valid"
    "pkg/naga_msl"
    "pkg/naga_spv"
    "pkg/naga_hlsl_glsl"
    "pkg/naga_glsl"
    "pkg/naga_text"
    "pkg/wgpu_hal"
    "pkg/wgpu_core"
    "pkg/wgpu_hal_metal"
    "pkg/wgpu_hal_vulkan"
    "pkg/wgpu_api"
    "pkg/blood_gpu"
    "pkg/wgpu_native"
)

cd "$ROOT_DIR"

echo "================================================================================"
echo "  [1/7] blood check --all-errors"
echo "================================================================================"
"$BLOOD_BIN" check ${BLOOD_ARGS[@]+"${BLOOD_ARGS[@]}"} --all-errors

echo ""
echo "================================================================================"
echo "  [2/7] blood lint across all ${#PACKAGES[@]} workspace packages"
echo "================================================================================"
for pkg in "${PACKAGES[@]}"; do
    echo "--- lint $pkg ---"
    "$BLOOD_BIN" lint ${BLOOD_ARGS[@]+"${BLOOD_ARGS[@]}"} "$pkg"
done

echo ""
echo "================================================================================"
echo "  [3/7] blood test --release across all ${#PACKAGES[@]} workspace packages"
echo "================================================================================"
for pkg in "${PACKAGES[@]}"; do
    if [[ "$pkg" == "pkg/wgpu_hal_metal" || "$pkg" == "pkg/blood_gpu" ]]; then
        echo "--- test $pkg (MTL_DEBUG_LAYER=1) ---"
        MTL_DEBUG_LAYER=1 "$BLOOD_BIN" test ${BLOOD_ARGS[@]+"${BLOOD_ARGS[@]}"} --release "$pkg"
    else
        echo "--- test $pkg ---"
        "$BLOOD_BIN" test ${BLOOD_ARGS[@]+"${BLOOD_ARGS[@]}"} --release "$pkg"
    fi
done

echo ""
echo "================================================================================"
echo "  [4/7] blood test --engine native --release pkg/wgpu_types"
echo "================================================================================"
"$BLOOD_BIN" test ${BLOOD_ARGS[@]+"${BLOOD_ARGS[@]}"} --engine native --release pkg/wgpu_types

echo ""
echo "================================================================================"
echo "  [5/7] scripts/build-dist.sh + C11 header & consumer verification"
echo "================================================================================"
BLOOD_BIN="$BLOOD_BIN" BLOOD_DB="${BLOOD_DB:-}" "$ROOT_DIR/scripts/build-dist.sh"

echo ""
echo "================================================================================"
echo "  [6/7] libwgpu_native.dylib against the official wgpu-native release"
echo "================================================================================"
if [[ "$(uname -s)-$(uname -m)" == "Darwin-arm64" ]]; then
    BLOOD_BIN="$BLOOD_BIN" "$ROOT_DIR/scripts/verify-native.sh"
else
    echo "skipped: needs macOS on Apple silicon"
fi

echo ""
echo "================================================================================"
echo "  [7/7] Rust wgpu 31.0.1 differential oracle (cargo test --release + diff + e2e)"
echo "================================================================================"
(
    cd "$ROOT_DIR/oracle"
    cargo test --release
    cargo run --release -- diff
    # Shader accept/reject, SAXPY and triangle parity, and the GPU results of gpu/cases.txt.
    cargo run --release -- e2e
)

echo ""
echo "================================================================================"
echo "  ALL blood-gpu VERIFICATION GATES PASSED"
echo "================================================================================"
