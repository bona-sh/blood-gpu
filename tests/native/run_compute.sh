#!/bin/bash
# Runs the shaders in compute/cases on two builds of libwgpu_native.dylib and compares what they compute. A case is WGSL, or
# SPIR-V that glslang made from the .comp file of the same name. Where NAME.expected exists the reference is wrong by the
# WGSL specification or by the layout in the SPIR-V, and the library under test must give that instead.
# A shader with a first line "// endless on the reference" isn't run there: it would block the GPU for everyone.
#   [GPU_RUN="wrapper args"] [OUT=dir] [REUSE_REF=1] tests/native/run_compute.sh REF_LIB TEST_LIB [case.wgsl|case.spv...]
# REF_LIB and TEST_LIB are the directories holding each libwgpu_native.dylib.
# Exits 0 when every shader matches, 1 when any differs.
set -u
here=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 2 ] || { sed -n '2,8s/^# \{0,1\}//p' "$0" >&2; exit 2; }
REF_LIB=$(cd "$1" && pwd) && TEST_LIB=$(cd "$2" && pwd) || exit 2
shift 2
for d in "$REF_LIB" "$TEST_LIB"; do
    [ -f "$d/libwgpu_native.dylib" ] || { echo "no libwgpu_native.dylib in $d" >&2; exit 2; }
done
OUT=${OUT:-$here/../../target/native-compute}
mkdir -p "$OUT" && OUT=$(cd "$OUT" && pwd) || exit 2
read -r -a run <<< "${GPU_RUN:-}"

cc -std=c11 -Wall -Wextra -Werror -O1 -g -I "$here/../../pkg/wgpu_native/include" "$here/compute/run.c" \
    -L"$REF_LIB" -lwgpu_native -o "$OUT/run" || exit 2

[ $# -gt 0 ] || set -- "$here"/compute/cases/*.{wgsl,spv}
echo "reference $(shasum -a 256 "$REF_LIB/libwgpu_native.dylib" | cut -c1-16)  test $(shasum -a 256 "$TEST_LIB/libwgpu_native.dylib" | cut -c1-16)  results in $OUT"

finite=()
for case in "$@"; do [ "$(head -n 1 "$case" | LC_ALL=C tr -d '\0')" = "// endless on the reference" ] || finite+=("$case"); done
for side in ref test; do
    [ "$side" = ref ] && lib=$REF_LIB || lib=$TEST_LIB
    [ "$side" = ref ] && cases=(${finite[@]+"${finite[@]}"}) || cases=("$@")
    [ ${#cases[@]} -gt 0 ] || { : > "$OUT/$side.txt"; continue; }
    [ "$side" = ref ] && [ "${REUSE_REF:-}" = 1 ] && [ -s "$OUT/ref.txt" ] && continue
    ${run[@]+"${run[@]}"} /usr/bin/env DYLD_LIBRARY_PATH="$lib" "$OUT/run" "${cases[@]}" > "$OUT/$side.txt" 2> "$OUT/$side.log" \
        || { echo "the runner failed, see $OUT/$side.log" >&2; exit 2; }
done

result() { grep "^$2 " "$OUT/$1.txt"; }
same=0 expected=0 differ=0
for case in "$@"; do
    name=$(basename "${case%.*}")
    ref=$(result ref "$name") test=$(result test "$name")
    want=${case%.*}.expected
    if [ -f "$want" ] && [ "$test" = "$(cat "$want")" ]; then
        expected=$((expected + 1))
        [ "$ref" != "$test" ] || echo "NOTE $name: the reference gives the expected result too"
    # An error is never right, even when the reference has the same one.
    elif [ -f "$want" ] || [ -z "$test" ] || [ "$ref" != "$test" ] || [[ "$test" == "$name error"* ]]; then
        differ=$((differ + 1))
        printf 'DIFF %s\n  ref:  %s\n  test: %s\n' "$name" "${ref#* }" "${test#* }"
        [ -f "$want" ] && printf '  want: %s\n' "$(cut -d' ' -f2- "$want")"
    else
        same=$((same + 1))
    fi
done
echo "$# shaders: $same the same, $expected as expected where the reference is wrong, $differ different"
[ "$differ" -eq 0 ]
