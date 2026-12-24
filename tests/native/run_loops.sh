#!/bin/bash
# Runs random shaders full of loops, whose results are known, on two builds of libwgpu_native.dylib.
#   [GPU_RUN="wrapper args"] [OUT=dir] [COUNT=1600] tests/native/run_loops.sh REF_LIB TEST_LIB [seed...]
# REF_LIB and TEST_LIB are the directories holding each libwgpu_native.dylib. GPU_RUN goes in front of every program that
# uses the GPU. Apple's compiler gets some loops wrong, more of them with the guard against endless loops that the official
# library puts in, so its count is only printed. Exits 1 when the library under test gets any program wrong.
set -u
here=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 2 ] || { sed -n '2,6s/^# \{0,1\}//p' "$0" >&2; exit 2; }
REF_LIB=$(cd "$1" && pwd) && TEST_LIB=$(cd "$2" && pwd) || exit 2
shift 2
[ $# -gt 0 ] || set -- 1 2
OUT=${OUT:-$here/../../target/native-loops}
COUNT=${COUNT:-1600}
mkdir -p "$OUT" && OUT=$(cd "$OUT" && pwd) || exit 2
read -r -a run <<< "${GPU_RUN:-}"
cc -std=c11 -Wall -Wextra -Werror -O2 -I "$here/../../pkg/wgpu_native/include" "$here/loops/loops.c" "$here/common/bt.c" \
    -L"$REF_LIB" -lwgpu_native -lm -o "$OUT/loops" || exit 2
failed=0
for seed in "$@"; do
    d=$OUT/$seed-$COUNT
    if [ ! -f "$d/answers" ]; then
        python3 "$here/loops/gen.py" "$d" "$seed" "$COUNT" || exit 2
        c++ -w -O1 -fsanitize=undefined,address -fno-sanitize-recover=all "$d/answers.cpp" -o "$d/answers.bin" || exit 2
        "$d/answers.bin" > "$d/answers.tmp" && mv "$d/answers.tmp" "$d/answers" || exit 2
    fi
    for side in reference test; do
        [ $side = test ] && lib=$TEST_LIB || lib=$REF_LIB
        ${run[@]+"${run[@]}"} /usr/bin/env DYLD_LIBRARY_PATH="$lib" "$OUT/loops" "$d" "$COUNT" > "$OUT/$side.out" 2> "$OUT/$side.err"
        rc=$?
        [ $rc -le 1 ] || { echo "seed $seed $side: exit $rc"; tail -3 "$OUT/$side.err"; }
        [ $rc = 0 ] || [ $side = reference ] || failed=1
        sed "s/^/seed $seed $side: /" "$OUT/$side.out"
    done
done
exit $failed
