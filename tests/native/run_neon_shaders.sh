#!/bin/bash
# Runs tests/native/neon_shaders/run.c on two builds of libwgpu_native.dylib and diffs their output.
#   [GPU_RUN="wrapper args"] [OUT=dir] [REUSE_REF=1] tests/native/run_neon_shaders.sh REF_LIB TEST_LIB [case.wgsl...]
# REF_LIB and TEST_LIB are directories containing libwgpu_native.dylib. Exits 0 iff all cases match.
set -u
here=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 2 ] || { sed -n '2,4s/^# \{0,1\}//p' "$0" >&2; exit 2; }
REF_LIB=$(cd "$1" && pwd) && TEST_LIB=$(cd "$2" && pwd) || exit 2
shift 2
for d in "$REF_LIB" "$TEST_LIB"; do
    [ -f "$d/libwgpu_native.dylib" ] || { echo "no libwgpu_native.dylib in $d" >&2; exit 2; }
done

OUT=${OUT:-$here/../../target/neon-shaders}
mkdir -p "$OUT" && OUT=$(cd "$OUT" && pwd) || exit 2
read -r -a run <<< "${GPU_RUN:-}"

cc -std=c11 -Wall -Wextra -Werror -O1 -g \
    -I "$here/../../pkg/wgpu_native/include" \
    "$here/neon_shaders/run.c" \
    -L"$REF_LIB" -lwgpu_native -framework QuartzCore -framework Foundation -lobjc \
    -o "$OUT/neon_shaders" || exit 2

args=()
if [ $# -gt 0 ]; then
    args=("$@")
else
    args=(--dir "$here/neon_shaders/cases")
fi

echo "reference $(shasum -a 256 "$REF_LIB/libwgpu_native.dylib" | cut -c1-16)  test $(shasum -a 256 "$TEST_LIB/libwgpu_native.dylib" | cut -c1-16)  results in $OUT"

need_ref=1
if [ "${REUSE_REF:-}" = 1 ] && [ -s "$OUT/ref.txt" ]; then
    need_ref=0
fi

# Run ref and test back-to-back inside a single GPU_RUN acquisition to minimize lock contention.
${run[@]+"${run[@]}"} /bin/bash -c '
    bin=$1; ref_lib=$2; test_lib=$3; out=$4; need_ref=$5; shift 5
    rc=0
    if [ "$need_ref" = 1 ]; then
        /usr/bin/env DYLD_LIBRARY_PATH="$ref_lib" "$bin" "$@" > "$out/ref.txt" 2> "$out/ref.log" || rc=$?
    fi
    /usr/bin/env DYLD_LIBRARY_PATH="$test_lib" "$bin" "$@" > "$out/test.txt" 2> "$out/test.log" || rc=$?
    exit $rc
' _ "$OUT/neon_shaders" "$REF_LIB" "$TEST_LIB" "$OUT" "$need_ref" "${args[@]}"
run_code=$?

if [ $run_code -ne 0 ] || [ ! -s "$OUT/ref.txt" ] || [ ! -s "$OUT/test.txt" ]; then
    echo "runner failed (exit $run_code), see $OUT/ref.log and $OUT/test.log" >&2
    exit 2
fi

diff -u "$OUT/ref.txt" "$OUT/test.txt" > "$OUT/diff.txt"
diff_code=$?

total=$(wc -l < "$OUT/ref.txt" | tr -d ' ')
same=$(awk 'NR==FNR { a[$0]=1; next } $0 in a { n++ } END { print n+0 }' "$OUT/ref.txt" "$OUT/test.txt")
differ=$((total - same))

if [ $diff_code -ne 0 ]; then
    awk '
    NR == FNR {
        sp = index($0, " ")
        name = substr($0, 1, sp - 1)
        ref[name] = substr($0, sp + 1)
        order[++n] = name
        next
    }
    {
        sp = index($0, " ")
        name = substr($0, 1, sp - 1)
        val = substr($0, sp + 1)
        seen[name] = 1
        if (!(name in ref)) {
            printf "DIFF %s\n  ref:  (missing)\n  test: %s\n", name, val
        } else if (ref[name] != val) {
            printf "DIFF %s\n  ref:  %s\n  test: %s\n", name, ref[name], val
        }
    }
    END {
        for (i = 1; i <= n; i++) {
            name = order[i]
            if (!(name in seen)) {
                printf "DIFF %s\n  ref:  %s\n  test: (missing)\n", name, ref[name]
            }
        }
    }' "$OUT/ref.txt" "$OUT/test.txt"
fi

echo "summary: total=$total matched=$same differ=$differ"
[ $diff_code -eq 0 ] && [ $differ -eq 0 ]
