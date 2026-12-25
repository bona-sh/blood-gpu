#!/bin/bash
# Runs random integer programs on a build of libwgpu_native.dylib and compares each result with a small interpreter that
# follows the WGSL specification (compute/random). A program that differs was translated wrongly or miscompiled by
# Apple's compiler, for which valid Metal text is no protection: wgpu-native 29.0.1.1 gets 33 of the first 400 wrong.
#   [GPU_RUN="wrapper args"] [OUT=dir] tests/native/run_random.sh LIB [COUNT] [SEED] [KIND]
# LIB is the directory holding libwgpu_native.dylib, KIND which types to use (see generate.py). Exits 0 when every
# program gives the right words.
set -u
here=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 1 ] || { sed -n '2,8s/^# \{0,1\}//p' "$0" >&2; exit 2; }
LIB=$(cd "$1" && pwd) && [ -f "$LIB/libwgpu_native.dylib" ] || { echo "no libwgpu_native.dylib in $1" >&2; exit 2; }
count=${2:-200} seed=${3:-1} kind=${4:-plain}
OUT=${OUT:-$here/../../target/native-random}
mkdir -p "$OUT" && OUT=$(cd "$OUT" && pwd) || exit 2
read -r -a run <<< "${GPU_RUN:-}"

cc -std=c11 -Wall -Wextra -Werror -O1 -g -I "$here/../../pkg/wgpu_native/include" "$here/compute/run.c" \
    -L"$LIB" -lwgpu_native -o "$OUT/run" || exit 2
python3 "$here/compute/random/generate.py" "$OUT/seed$seed" "$count" "$seed" "$kind" || exit 2
cases=()
for ((k = 0; k < count; k++)); do cases+=("$OUT/seed$seed/$(printf 'random_%s_%03d.wgsl' "$seed" "$k")"); done
python3 "$here/compute/random/interpret.py" "${cases[@]}" > "$OUT/right.txt" || exit 2
${run[@]+"${run[@]}"} /usr/bin/env DYLD_LIBRARY_PATH="$LIB" "$OUT/run" "${cases[@]}" > "$OUT/got.txt" 2> "$OUT/run.log" \
    || { echo "the runner failed, see $OUT/run.log" >&2; exit 2; }

diff "$OUT/right.txt" "$OUT/got.txt" > "$OUT/differences.txt"
wrong=$(grep -c '^<' "$OUT/differences.txt")
sed -n 's/^< \([^ ]*\) .*/WRONG \1/p' "$OUT/differences.txt"
echo "$count programs, $wrong wrong; library $(shasum -a 256 "$LIB/libwgpu_native.dylib" | cut -c1-16), results in $OUT"
[ "$wrong" -eq 0 ]
