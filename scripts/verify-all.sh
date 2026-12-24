#!/usr/bin/env bash
# Full blood-gpu verification gate:
#   1. blood check --all-errors
#   2. blood lint across all 15 workspace packages
#   3. blood test --release across all workspace packages
#      (with MTL_DEBUG_LAYER=1 for wgpu_hal_metal and blood_gpu)
#   4. blood test --engine native --release pkg/wgpu_types
#   5. scripts/build-dist.sh + C11 header & consumer check
#   6. oracle Rust wgpu 31.0.1 cargo test --release + API differential + live GPU differential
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
    "pkg/wgpu_hal"
    "pkg/wgpu_core"
    "pkg/wgpu_hal_metal"
    "pkg/wgpu_hal_vulkan"
    "pkg/wgpu_api"
    "pkg/blood_gpu"
)

cd "$ROOT_DIR"

echo "================================================================================"
echo "  [1/6] blood check --all-errors"
echo "================================================================================"
"$BLOOD_BIN" check ${BLOOD_ARGS[@]+"${BLOOD_ARGS[@]}"} --all-errors

echo ""
echo "================================================================================"
echo "  [2/6] blood lint across all ${#PACKAGES[@]} workspace packages"
echo "================================================================================"
for pkg in "${PACKAGES[@]}"; do
    echo "--- lint $pkg ---"
    "$BLOOD_BIN" lint ${BLOOD_ARGS[@]+"${BLOOD_ARGS[@]}"} "$pkg"
done

echo ""
echo "================================================================================"
echo "  [3/6] blood test --release across all ${#PACKAGES[@]} workspace packages"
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
echo "  [4/6] blood test --engine native --release pkg/wgpu_types"
echo "================================================================================"
"$BLOOD_BIN" test ${BLOOD_ARGS[@]+"${BLOOD_ARGS[@]}"} --engine native --release pkg/wgpu_types

echo ""
echo "================================================================================"
echo "  [5/6] scripts/build-dist.sh + C11 header & consumer verification"
echo "================================================================================"
BLOOD_BIN="$BLOOD_BIN" BLOOD_DB="${BLOOD_DB:-}" "$ROOT_DIR/scripts/build-dist.sh"

echo ""
echo "================================================================================"
echo "  [6/6] Rust wgpu 31.0.1 differential oracle (cargo test --release + diff + e2e)"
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
