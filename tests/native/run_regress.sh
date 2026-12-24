#!/bin/bash
# Builds and runs the programs in regress/, most of which once showed a bug, on two builds of
# libwgpu_native.dylib and compares exit codes and stdout. Where NAME.expected exists the reference is
# known to be wrong or to end the process, and the library under test must print exactly that instead.
#   [GPU_RUN="wrapper args"] [OUT=dir] tests/native/run_regress.sh REF_LIB TEST_LIB [test...]
# REF_LIB and TEST_LIB are the directories holding each libwgpu_native.dylib.
# Exits 0 when every selected program matches, 1 when any differs or crashes.
set -u
here=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 2 ] || { sed -n '2,8s/^# \{0,1\}//p' "$0" >&2; exit 2; }
REF_LIB=$(cd "$1" && pwd) && TEST_LIB=$(cd "$2" && pwd) || exit 2
shift 2
for d in "$REF_LIB" "$TEST_LIB"; do
    [ -f "$d/libwgpu_native.dylib" ] || { echo "no libwgpu_native.dylib in $d" >&2; exit 2; }
done
OUT=${OUT:-$here/../../target/native-regress}
mkdir -p "$OUT/bin" "$OUT/ref" "$OUT/test" && OUT=$(cd "$OUT" && pwd) || exit 2
read -r -a run <<< "${GPU_RUN:-}"

cc -std=c11 -Wall -Wextra -Werror -O1 -g -I "$here/../../pkg/wgpu_native/include" -I "$here/common" \
    -c "$here/common/bt.c" -o "$OUT/bin/bt.o" || exit 2

tests=()
if [ $# -gt 0 ]; then
    tests=("$@")
else
    for f in "$here"/regress/*.c; do
        [ -f "$f" ] && tests+=("$(basename "$f" .c)")
    done
fi
[ ${#tests[@]} -gt 0 ] || { echo "no tests in $here/regress" >&2; exit 2; }

for name in "${tests[@]}"; do
    src="$here/regress/$name.c"
    [ -f "$src" ] || { echo "missing test source: $src" >&2; exit 2; }
    cc -std=c11 -Wall -Wextra -Werror -O1 -g -I "$here/../../pkg/wgpu_native/include" -I "$here/common" \
        "$src" "$OUT/bin/bt.o" -L"$REF_LIB" -lwgpu_native -framework QuartzCore -framework Foundation -lobjc -o "$OUT/bin/$name" || exit 2
done

# Tests that catch Metal API misuse via the Metal validation layer.
needs_mtl_debug() {
    case "$1" in
        destroy_vb_before_draw|compressed_mip_copy_size) return 0 ;;
        *) return 1 ;;
    esac
}

echo "reference $(shasum -a 256 "$REF_LIB/libwgpu_native.dylib" | cut -c1-16)  test $(shasum -a 256 "$TEST_LIB/libwgpu_native.dylib" | cut -c1-16)  results in $OUT"

same=0
diff_count=0
for name in "${tests[@]}"; do
    bin="$OUT/bin/$name"
    for side in ref test; do
        [ "$side" = ref ] && lib=$REF_LIB || lib=$TEST_LIB
        if needs_mtl_debug "$name"; then
            ${run[@]+"${run[@]}"} /usr/bin/env MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 DYLD_LIBRARY_PATH="$lib" "$bin" \
                > "$OUT/$side/$name.out" 2> "$OUT/$side/$name.err"
        else
            ${run[@]+"${run[@]}"} /usr/bin/env DYLD_LIBRARY_PATH="$lib" "$bin" \
                > "$OUT/$side/$name.out" 2> "$OUT/$side/$name.err"
        fi
        echo $? > "$OUT/$side/$name.rc"
    done

    rrc=$(cat "$OUT/ref/$name.rc")
    trc=$(cat "$OUT/test/$name.rc")
    want=$here/regress/$name.expected
    if [ -f "$want" ] && [ "$trc" = 0 ] && cmp -s "$want" "$OUT/test/$name.out"; then
        same=$((same + 1))
        cmp -s "$want" "$OUT/ref/$name.out" && how="so is the reference's" || how="the reference's isn't (rc=$rrc)"
        printf 'OK    %-32s as expected; %s\n' "$name" "$how"
    elif [ -f "$want" ] || [ "$rrc" != "$trc" ] || ! cmp -s "$OUT/ref/$name.out" "$OUT/test/$name.out"; then
        diff_count=$((diff_count + 1))
        printf 'DIFF  %-32s ref_rc=%-3s test_rc=%-3s\n' "$name" "$rrc" "$trc"
        printf '  ref:  %s\n' "$(tr '\n' ' | ' < "$OUT/ref/$name.out")"
        printf '  test: %s\n' "$(tr '\n' ' | ' < "$OUT/test/$name.out")"
        [ -s "$OUT/test/$name.err" ] && printf '  test stderr: %s\n' "$(head -n 4 "$OUT/test/$name.err" | tr '\n' ' ')"
    else
        same=$((same + 1))
        printf 'SAME  %-32s rc=%-3s  %s\n' "$name" "$rrc" "$(tr '\n' ' | ' < "$OUT/ref/$name.out")"
    fi
done

echo "$((same + diff_count)) tests: $same ok, $diff_count different"
[ "$diff_count" -eq 0 ]
