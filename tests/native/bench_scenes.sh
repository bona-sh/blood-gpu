#!/bin/bash
# Compares the speed of two builds of libwgpu_native.dylib on the native scenes.
#   REF_LIB=dir TEST_LIB=dir [ROUNDS=5] [COLD=1] [GPU_RUN="wrapper args"] [OUT=dir] [FRAMES=n] tests/native/bench_scenes.sh [scene...]
# Both libraries run in turn, the first one alternating, so that a busy or throttled machine hurts both alike. The
# table has the median of the rounds with the fastest and the slowest in brackets, and the ratio of the medians.
# GPU_RUN goes in front of one command per scene, which does all rounds of that scene.
#   cpu/frame    recording, finishing and submitting a frame, as the scene measures it
#   wall/frame   frame time with the CPU and GPU overlapping
#   gpu/frame    time the GPU was busy in the whole run, by the number of frames
#   process cpu  CPU time of the whole process, with setup and Metal's threads
#   device       wgpuAdapterRequestDevice
#   shaders      all wgpuDeviceCreateShaderModule calls
#   pipelines    all wgpuDeviceCreate{Compute,Render}Pipeline calls
#   start        the three together. The first compile of a process also starts Metal's compiler, and which of the three
#                pays for that differs from library to library: only this sum compares them.
#   cold         the same sum with an empty shader cache (only with COLD=1: it can take longer than all the rest)
#   peak memory  largest footprint of the process, GPU memory included
# Each library has its own shader cache, filled before the rounds. All command line programs of a user share Metal's
# usual one. Where that had grown to gigabytes, opening it took up to half a second, and for hours it didn't keep new
# shaders of either library, so that whatever text was newer looked slower.
set -u
here=$(cd "$(dirname "$0")" && pwd)

if [ "${1:-}" = --measure ]; then # scene; everything else comes from the outer call
    s=$2
    run() { # library directory, program, results file
        local extra=() line hook
        [ -n "${FRAMES:-}" ] && extra=(--frames "$FRAMES")
        rm -f "$OUT/hook"
        line=$(/usr/bin/env DIRHELPER_USER_DIR_SUFFIX="$suffix" DYLD_LIBRARY_PATH="$1" DYLD_INSERT_LIBRARIES="$OUT/bench_hook.dylib" BENCH_OUT="$OUT/hook" \
            BT_SHADER_DIR="$here/scenes" "$2" ${extra[@]+"${extra[@]}"} 2> "$OUT/err") || { echo "$s failed with $1:"; cat "$OUT/err"; exit 1; }
        read -r hook < "$OUT/hook" || { echo "$s wrote no measurements"; exit 1; }
        echo "$(sed -n 's/.*"frames":\([0-9]*\).*"cpu_ms_per_frame":\([0-9.]*\).*"wall_ms_per_frame":\([0-9.]*\).*/\1 \2 \3/p' <<< "$line") $hook" >> "$3"
    }
    rm -f "$OUT/$s".{ref,test,coldref,coldtest}
    caches=$(getconf DARWIN_USER_CACHE_DIR)
    [ "$COLD" = 1 ] && for i in 1 2 3; do
        for side in ref test; do
            [ $side = ref ] && lib=$REF_LIB || lib=$TEST_LIB
            suffix=blood-gpu-bench-$$-$i-$side
            run "$lib" "$OUT/$s" "$OUT/$s.cold$side"
            [ -d "$caches$suffix/com.apple.metal" ] || { echo "Metal did not use its own cache for the cold start"; exit 1; }
            rm -rf "${caches:?}${suffix:?}"
        done
    done
    ref() { suffix=blood-gpu-bench-ref; run "$REF_LIB" "$OUT/$s" "$1"; }
    ours() { suffix=blood-gpu-bench-test; run "$TEST_LIB" "$OUT/$s" "$1"; }
    ref /dev/null
    ours /dev/null
    for ((i = 0; i < ROUNDS; i++)); do
        if ((i % 2)); then ours "$OUT/$s.test"; ref "$OUT/$s.ref"; else ref "$OUT/$s.ref"; ours "$OUT/$s.test"; fi
    done
    exit 0
fi

: "${REF_LIB:?set REF_LIB to the directory of the reference libwgpu_native.dylib}"
: "${TEST_LIB:?set TEST_LIB to the directory of the libwgpu_native.dylib under test}"
REF_LIB=$(cd "$REF_LIB" && pwd) || exit 2
TEST_LIB=$(cd "$TEST_LIB" && pwd) || exit 2
for d in "$REF_LIB" "$TEST_LIB"; do [ -f "$d/libwgpu_native.dylib" ] || { echo "no libwgpu_native.dylib in $d" >&2; exit 2; }; done
OUT=${OUT:-$here/../../target/native-bench}
mkdir -p "$OUT" && OUT=$(cd "$OUT" && pwd) || exit 2
ROUNDS=${ROUNDS:-5}
COLD=${COLD:-0}
export REF_LIB TEST_LIB OUT ROUNDS COLD
read -r -a wrapper <<< "${GPU_RUN:-}"
# A wrapper that hands the program to a queue may not pass the environment on.
settings=(/usr/bin/env REF_LIB="$REF_LIB" TEST_LIB="$TEST_LIB" OUT="$OUT" ROUNDS="$ROUNDS" COLD="$COLD" FRAMES="${FRAMES:-}")

inc=(-I "$here/../../pkg/wgpu_native/include")
cc -dynamiclib -fobjc-arc -Wall -Wextra -Werror -O2 "${inc[@]}" "$here/bench_hook.m" -framework Metal -framework Foundation \
    -L"$REF_LIB" -lwgpu_native -o "$OUT/bench_hook.dylib" || exit 2
helpers=()
for f in "$here"/common/*.c; do [ "$(basename "$f")" = compare.c ] || helpers+=("$f"); done
if [ $# -gt 0 ]; then scenes=("$@"); else
    scenes=()
    for f in "$here"/scenes/*.c; do scenes+=("$(basename "$f" .c)"); done
fi

# values of one column of both sides -> one table row
row() { # scene, title, awk expression, ref file, test file
    awk -v title="$2" -v scene="$1" "
        { v = $3; if (FILENAME == ARGV[1]) a[++n] = v; else b[++m] = v }
        function sort(x, k,  i, j, t) { for (i = 2; i <= k; i++) { t = x[i]; for (j = i - 1; j > 0 && x[j] > t; j--) x[j + 1] = x[j]; x[j + 1] = t } }
        function mid(x, k) { return k % 2 ? x[(k + 1) / 2] : (x[k / 2] + x[k / 2 + 1]) / 2 }
        function text(x, k) { return sprintf(\"%9.3f [%8.3f %9.3f]\", mid(x, k), x[1], x[k]) }
        END { sort(a, n); sort(b, m); r = mid(a, n); printf \"%-12s %-15s %s  %s  %s\n\", scene, title, text(a, n), text(b, m), (r > 0 ? sprintf(\"%.2f\", mid(b, m) / r) : \"-\") }" "$4" "$5"
}

echo "reference $(shasum -a 256 "$REF_LIB/libwgpu_native.dylib" | cut -c1-16)  test $(shasum -a 256 "$TEST_LIB/libwgpu_native.dylib" | cut -c1-16)  $ROUNDS rounds, load $(sysctl -n vm.loadavg)"
printf '%-12s %-15s %-30s  %-30s  %s\n' scene '' 'reference [min max]' 'test [min max]' 'test/reference'
failed=0
for s in "${scenes[@]}"; do
    if ! cc -std=c11 -Wall -Wextra -Werror -O2 "${inc[@]}" "$here/scenes/$s.c" "${helpers[@]}" -L"$REF_LIB" -lwgpu_native -o "$OUT/$s" ||
        ! ${wrapper[@]+"${wrapper[@]}"} "${settings[@]}" /bin/bash "$here/bench_scenes.sh" --measure "$s"; then failed=1; continue; fi
    # columns: frames, cpu, wall, shader, pipeline, gpu, process cpu, peak, device
    row "$s" 'cpu/frame ms' '$2' "$OUT/$s.ref" "$OUT/$s.test"
    row '' 'wall/frame ms' '$3' "$OUT/$s.ref" "$OUT/$s.test"
    row '' 'gpu/frame ms' '$6 / $1' "$OUT/$s.ref" "$OUT/$s.test"
    row '' 'process cpu ms' '$7' "$OUT/$s.ref" "$OUT/$s.test"
    row '' 'device ms' '$9' "$OUT/$s.ref" "$OUT/$s.test"
    row '' 'shaders ms' '$4' "$OUT/$s.ref" "$OUT/$s.test"
    row '' 'pipelines ms' '$5' "$OUT/$s.ref" "$OUT/$s.test"
    row '' 'start ms' '$4 + $5 + $9' "$OUT/$s.ref" "$OUT/$s.test"
    [ "$COLD" = 1 ] && row '' 'cold ms' '$4 + $5 + $9' "$OUT/$s.coldref" "$OUT/$s.coldtest"
    row '' 'peak memory MB' '$8' "$OUT/$s.ref" "$OUT/$s.test"
done
exit $failed
