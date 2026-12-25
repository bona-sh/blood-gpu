#!/bin/bash
# Renders every scene on two builds of libwgpu_native.dylib and compares the pictures.
#   REF_LIB=dir TEST_LIB=dir [GPU_RUN="wrapper args"] [OUT=dir] [FRAMES=n] [RUNS=6] tests/native/run_scenes.sh [scene...]
# REF_LIB and TEST_LIB are the directories holding each libwgpu_native.dylib. The same binary runs on both.
# GPU_RUN goes in front of every program that uses the GPU, e.g. a script that takes a lock and sets a time limit.
# A few pixels of many_draws and ocean change from run to run on a busy M4, with the official library too. A scene that
# differs is therefore drawn again on both, up to RUNS times. It passes if the reference gave more than one result and both
# gave the same at least once, picture and extra buffers alike.
# Exits non-zero if a scene does not build, run cleanly, or match.
set -u
here=$(cd "$(dirname "$0")" && pwd)
: "${REF_LIB:?set REF_LIB to the directory of the reference libwgpu_native.dylib}"
: "${TEST_LIB:?set TEST_LIB to the directory of the libwgpu_native.dylib under test}"
REF_LIB=$(cd "$REF_LIB" && pwd) || exit 2
TEST_LIB=$(cd "$TEST_LIB" && pwd) || exit 2
for d in "$REF_LIB" "$TEST_LIB"; do [ -f "$d/libwgpu_native.dylib" ] || { echo "no libwgpu_native.dylib in $d" >&2; exit 2; }; done
OUT=${OUT:-$here/../../target/native-scenes}
mkdir -p "$OUT/ref" "$OUT/test" "$OUT/again" && OUT=$(cd "$OUT" && pwd) || exit 2
read -r -a run <<< "${GPU_RUN:-}"
RUNS=${RUNS:-6}

flags=(-std=c11 -Wall -Wextra -Werror -O2 -I "$here/../../pkg/wgpu_native/include")
cc "${flags[@]}" "$here/common/compare.c" -o "$OUT/compare" || exit 2
helpers=()
for f in "$here"/common/*.c; do [ "$(basename "$f")" = compare.c ] || helpers+=("$f"); done

if [ $# -gt 0 ]; then scenes=("$@"); else
    scenes=()
    for f in "$here"/scenes/*.c; do scenes+=("$(basename "$f" .c)"); done
fi
[ ${#scenes[@]} -gt 0 ] || { echo "no scenes" >&2; exit 2; }

field() { sed -n 's/^{"scene":.*"'"$2"'":\([0-9.]*\).*/\1/p' "$1" 2>/dev/null | tail -1; }
# The variable goes through env because the system strips DYLD_* from wrapper scripts. No rpath is linked in, so a
# missing library is an error and never a silent fallback to another copy.
render() { # lib directory, ref|test, scene
    rm -f "$OUT/$2/$3".*
    local extra=()
    [ -n "${FRAMES:-}" ] && extra=(--frames "$FRAMES")
    ${run[@]+"${run[@]}"} /usr/bin/env DYLD_LIBRARY_PATH="$1" BT_SHADER_DIR="$here/scenes" "$OUT/$3" --out "$OUT/$2/$3" ${extra[@]+"${extra[@]}"} > "$OUT/$2/$3.log" 2>&1
}

# Fails without a picture: two runs that drew nothing didn't draw the same.
digest() { [ -s "$OUT/$1/$2.raw" ] && cat "$OUT/$1/$2".raw "$OUT/$1/$2".*.raw 2>/dev/null | shasum | cut -d' ' -f1; } # ref|test|again, scene

echo "reference $(shasum -a 256 "$REF_LIB/libwgpu_native.dylib" | cut -c1-16)  test $(shasum -a 256 "$TEST_LIB/libwgpu_native.dylib" | cut -c1-16)  pictures in $OUT"
printf '%-14s %9s %9s %9s %9s  %s\n' scene 'cpu ref' 'cpu test' 'wall ref' 'wall test' 'result (ms per frame)'
failed=0
for s in "${scenes[@]}"; do
    verdict=
    if ! cc "${flags[@]}" "$here/scenes/$s.c" "${helpers[@]}" -L"$REF_LIB" -lwgpu_native -o "$OUT/$s" > "$OUT/$s.build.log" 2>&1; then
        verdict="FAIL does not build, see $OUT/$s.build.log"
    else
        for side in ref test; do
            [ $side = ref ] && lib=$REF_LIB || lib=$TEST_LIB
            render "$lib" $side "$s"
            code=$?
            [ $code -eq 0 ] || verdict="${verdict:+$verdict; }FAIL $side run exited $code, see $OUT/$side/$s.log"
        done
    fi
    if [ -z "$verdict" ]; then
        # every extra result either side wrote has to exist and be equal on both
        extras=()
        while IFS= read -r x; do [ -n "$x" ] && extras+=(--extra "$x"); done < <(
            for f in "$OUT/ref/$s".*.raw "$OUT/test/$s".*.raw; do [ -f "$f" ] && basename "$f" .raw | cut -c$((${#s} + 2))-; done | sort -u)
        verdict=$("$OUT/compare" "$OUT/ref/$s" "$OUT/test/$s" ${extras[@]+"${extras[@]}"})
        code=$?
        if [ $code -eq 1 ] && [[ "$verdict" == "FAIL max "* && "$verdict" != *BLANK* ]]; then
            refs=$(digest ref "$s") tests=$(digest test "$s")
            for ((n = 2; n <= RUNS; n++)); do
                render "$REF_LIB" again "$s" && refs+=$'\n'$(digest again "$s") && render "$TEST_LIB" again "$s" && tests+=$'\n'$(digest again "$s") \
                    || { verdict="$verdict; run $n failed, see $OUT/again/$s.log"; break; }
                both=$(comm -12 <(sort -u <<< "$refs") <(sort -u <<< "$tests") | head -1)
                [ -n "$both" ] && [ "$(sort -u <<< "$refs" | grep -c .)" -gt 1 ] && { code=0; break; }
            done
            if [ $code -eq 0 ]; then
                verdict="ok the reference varies: $(grep -c "$both" <<< "$refs") of its $n runs and $(grep -c "$both" <<< "$tests") of $n here gave the same (run 1: ${verdict#FAIL })"
            else
                verdict="$verdict ($(sort -u <<< "$refs" | grep -c .) different results in $(grep -c . <<< "$refs") runs of the reference, $(sort -u <<< "$tests" | grep -c .) in $(grep -c . <<< "$tests") here)"
            fi
        fi
        [ $code -eq 0 ] || case $verdict in FAIL*) ;; *) verdict="FAIL compare exited $code: $verdict" ;; esac
    fi
    case $verdict in ok*) ;; *) failed=$((failed + 1)) ;; esac
    printf '%-14s %9s %9s %9s %9s  %s\n' "$s" "$(field "$OUT/ref/$s.log" cpu_ms_per_frame)" "$(field "$OUT/test/$s.log" cpu_ms_per_frame)" \
        "$(field "$OUT/ref/$s.log" wall_ms_per_frame)" "$(field "$OUT/test/$s.log" wall_ms_per_frame)" "$verdict"
done
if [ $failed -ne 0 ]; then echo "$failed of ${#scenes[@]} scenes failed"; exit 1; fi
echo "all ${#scenes[@]} scenes match"
