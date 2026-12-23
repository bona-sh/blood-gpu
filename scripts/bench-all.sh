#!/usr/bin/env bash
# Runs blood bench across workspace packages, live Apple Metal GPU benchmarks,
# C11 FFI consumer benchmarks, and the Rust wgpu 31.0.1 head-to-head oracle.
#
# Environment variables:
#   BLOOD_BIN      - Path to blood compiler binary (default: blood)
#   BLOOD_DB       - Optional Blood store directory passed via --db
#   BENCH_SAMPLES  - Samples per blood bench (default: 15)
#   SKIP_ORACLE    - Set to 1 to skip Rust oracle benchmarks

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BLOOD_BIN="${BLOOD_BIN:-blood}"
BENCH_SAMPLES="${BENCH_SAMPLES:-15}"

BLOOD_ARGS=()
if [[ -n "${BLOOD_DB:-}" ]]; then
    BLOOD_ARGS+=(--db "$BLOOD_DB")
fi

BENCH_PACKAGES=(
    "pkg/wgpu_types"
    "pkg/wgpu_core"
    "pkg/naga_ir"
    "pkg/naga_wgsl"
    "pkg/naga_valid"
    "pkg/naga_msl"
    "pkg/naga_spv"
    "pkg/naga_hlsl_glsl"
    "pkg/wgpu_hal"
    "pkg/wgpu_hal_vulkan"
)

cd "$ROOT_DIR"

echo "================================================================================"
echo "  blood-gpu Benchmark Suite"
echo "  Host: $(uname -sm) | Compiler: $("$BLOOD_BIN" --version 2>&1 | head -n 1)"
echo "================================================================================"

echo ""
echo "==> [1/3] Blood workspace microbenchmarks (blood bench -O3, samples=$BENCH_SAMPLES)"
SUMMARY_LINES=()
for pkg in "${BENCH_PACKAGES[@]}"; do
    echo ""
    echo "--- $pkg ---"
    if OUT="$("$BLOOD_BIN" bench ${BLOOD_ARGS[@]+"${BLOOD_ARGS[@]}"} --samples "$BENCH_SAMPLES" "$pkg" 2>&1)"; then
        echo "$OUT"
        COUNT="$(echo "$OUT" | grep -E '^bench: ' | tail -n 1 || echo "ok")"
        SUMMARY_LINES+=("$(printf "%-22s %s" "$pkg" "$COUNT")")
    else
        echo "$OUT"
        SUMMARY_LINES+=("$(printf "%-22s FAILED" "$pkg")")
    fi
done

if [[ "$(uname -s)" == "Darwin" ]]; then
    echo ""
    echo "==> [2/3] Live Apple Silicon Metal GPU benchmarks (wgpu_hal_metal)"
    "$BLOOD_BIN" test ${BLOOD_ARGS[@]+"${BLOOD_ARGS[@]}"} --release pkg/wgpu_hal_metal \
        -k live_gpu_benchmarks_report --show-output
    SUMMARY_LINES+=("$(printf "%-22s live Apple Metal GPU report ok" "pkg/wgpu_hal_metal")")
else
    echo ""
    echo "==> [2/3] Skipping live Apple Metal GPU benchmarks (non-macOS host)"
fi

if [[ "${SKIP_ORACLE:-0}" != "1" ]]; then
    echo ""
    echo "==> [3/3] Rust wgpu 31.0.1 + naga 31.0.1 head-to-head oracle benchmark"
    (
        cd "$ROOT_DIR/oracle"
        cargo run --release -- bench
    )
    SUMMARY_LINES+=("$(printf "%-22s Rust wgpu 31.0.1 oracle bench ok" "oracle")")
else
    echo ""
    echo "==> [3/3] Skipping Rust oracle benchmark (SKIP_ORACLE=1)"
fi

echo ""
echo "================================================================================"
echo "  Summary"
echo "================================================================================"
for line in "${SUMMARY_LINES[@]}"; do
    echo "  $line"
done
