#!/bin/bash
# Runs the unit, conformance, regression, soak and scene programs on one libwgpu_native.dylib under a checker, and lists its reports.
#   [GPU_RUN="wrapper args"] [OUT=dir] tests/native/run_robust.sh asan|tsan|metal|leaks LIB [program...]
# asan and tsan need a library built with SANITIZE=address,undefined or SANITIZE=thread (scripts/build-native.sh);
# metal turns on Apple's API and shader validation; leaks looks for unreachable memory when each program exits. It needs
# a library built with KEEP_SYMBOLS=1 and LLVM's clang (LLVM=directory, default Homebrew's), as Apple's has no leak checker.
# GPU_RUN goes in front of each batch of BATCH=2 programs, e.g. a script that takes a lock and sets a time limit.
# Programs: runtime, faults, soak, soak-threads, regress-NAME, conform-GROUP, scene-NAME (default: all). Exits 1 on any report or failure.
set -u
here=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 2 ] || { sed -n '2,9s/^# \{0,1\}//p' "$0" >&2; exit 2; }
mode=$1
LIB=$(cd "$2" && pwd) || exit 2
shift 2
[ -f "$LIB/libwgpu_native.dylib" ] || { echo "no libwgpu_native.dylib in $LIB" >&2; exit 2; }
flags=(-std=c11 -Wall -Wextra -Werror -O1 -g -I "$here/../../pkg/wgpu_native/include")
vars=() keep=() frames=600
bad='ERROR: AddressSanitizer|runtime error:|: bad memory access$|: exit$|: timeout$|WARNING: ThreadSanitizer'
cc=cc llvm=${LLVM:-/opt/homebrew/opt/llvm}/bin
# atos, the default, is slow, and waits for a password unless developer mode is on.
names=symbolize=0
[ -x "$llvm/llvm-symbolizer" ] && names=external_symbolizer_path=$llvm/llvm-symbolizer
case $mode in
    asan) flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); vars=(ASAN_OPTIONS=quarantine_size_mb=8:$names UBSAN_OPTIONS=print_stacktrace=1:$names) ;;
    tsan) flags+=(-fsanitize=thread); vars=(TSAN_OPTIONS=exitcode=66:second_deadlock_stack=1:$names) ;;
    # Shader validation slows a frame down ten to thirty times.
    metal) vars=(MTL_DEBUG_LAYER=1 MTL_DEBUG_LAYER_ERROR_MODE=nslog MTL_SHADER_VALIDATION=1 MTL_SHADER_VALIDATION_REPORT_TO_STDERR=1); frames=150
        bad+='|failed assertion|MTLDebug|Invalid device (load|store)|Invalid (load|store)|Invalid texture type|Shader Validation Error| Validation$' ;;
    leaks) cc=$llvm/clang; [ -x "$cc" ] || { echo "leaks needs LLVM's clang, not found in $llvm" >&2; exit 2; }
        nm "$LIB/libwgpu_native.dylib" | grep -q ' _bgn_panic$' || { echo "leaks needs a library built with KEEP_SYMBOLS=1" >&2; exit 2; }
        flags+=(-fsanitize=address -O0 -Dmain=program_main); keep=("$here/keep_stack.c"); vars=(ASAN_OPTIONS=detect_leaks=1:exitcode=0:$names); bad+='|^leak in the runtime' ;;
    *) echo "unknown mode $mode" >&2; exit 2 ;;
esac
# Metal opens the shader cache that all command line programs share, which takes a checker minutes once it is large.
vars+=(DIRHELPER_USER_DIR_SUFFIX=blood-gpu-robust)
OUT=${OUT:-$here/../../target/native-robust}/$mode
mkdir -p "$OUT/lib" && OUT=$(cd "$OUT" && pwd) || exit 2
# A copy, so that the library can be built again while this runs.
cp "$LIB/libwgpu_native.dylib" "$OUT/lib/" && LIB=$OUT/lib || exit 2
read -r -a run <<< "${GPU_RUN:-}"

helpers=()
for f in "$here"/common/*.c; do [ "$(basename "$f")" = compare.c ] || helpers+=("$f"); done
link=(${keep[@]+"${keep[@]}"} -L"$LIB" -lwgpu_native -framework QuartzCore -framework Foundation -lobjc)
"$cc" "${flags[@]}" "$here"/conform/*.c "$here/common/bt.c" "${link[@]}" -o "$OUT/conform" || exit 2
"$cc" "${flags[@]}" "$here/unit/runtime.c" "$here/common/bt.c" "${link[@]}" -o "$OUT/runtime" || exit 2
"$cc" -fobjc-arc "${flags[@]:1}" "$here/unit/faults.m" "$here/common/bt.c" "${link[@]}" -framework Metal -o "$OUT/faults" || exit 2
"$cc" "${flags[@]}" "$here/soak.c" "$here/common/bt.c" "${link[@]}" -o "$OUT/soak" || exit 2

programs=("$@")
if [ ${#programs[@]} -eq 0 ]; then
    programs=(runtime faults soak soak-threads)
    # The conform program ends with _exit, before anything can look for leaks.
    [ $mode = leaks ] || while read -r x; do programs+=("conform-$x"); done < <("$here/common/timeout.pl" 30 /usr/bin/env DYLD_LIBRARY_PATH="$LIB" "$OUT/conform" --list)
    for f in "$here"/regress/*.c; do programs+=("regress-$(basename "$f" .c)"); done
    for f in "$here"/scenes/*.c; do programs+=("scene-$(basename "$f" .c)"); done
fi
gpu_name=$(cc -x objective-c -framework Metal -framework Foundation -o "$OUT/gpu_name" - <<'EOF' 2>/dev/null && "$OUT/gpu_name"
#import <Metal/Metal.h>
#include <stdio.h>
int main(void) { id<MTLDevice> d = MTLCreateSystemDefaultDevice(); if (d) puts(d.name.UTF8String); return 0; }
EOF
)
virtual_gpu=0
case "$gpu_name" in *[Vv]irtual*) virtual_gpu=1 ;; esac
script=$OUT/batch.sh
: > "$script.new"
for p in "${programs[@]}"; do
    case $p in
        runtime | faults) c=("$OUT/$p") ;;
        soak) c=("$OUT/soak" --frames $frames) ;;
        soak-threads) c=("$OUT/soak" --frames $frames --threads 6) ;;
        conform-*) c=("$OUT/conform" "${p#conform-}") ;;
        regress-*) "$cc" "${flags[@]}" "$here/regress/${p#regress-}.c" "$here/common/bt.c" "${link[@]}" -o "$OUT/$p" || exit 2
                   c=("$OUT/$p") ;;
        scene-*) "$cc" "${flags[@]}" "$here/scenes/${p#scene-}.c" "${helpers[@]}" "${link[@]}" -o "$OUT/$p" || exit 2
                 c=("$OUT/$p" --size 320x180 --frames 4) ;;
        *) echo "unknown program $p" >&2; exit 2 ;;
    esac
    rm -f "$OUT/$p.log" "$OUT/$p.code"
    # The variables go through env because the system strips DYLD_* from wrapper scripts.
    # Each has its own process-group time limit so forked children can't outlive a timed-out program.
    # Metal's shader validation now and then takes a texture made while other threads free some for one of the wrong type, and
    # reads zeros. So it does to a program that uses Metal alone, and to the official library. A program with threads may start again,
    # which the output says.
    again=1
    [ $mode = metal ] && case $p in *threads*) again=3 ;; esac
    printf 'for i in %s; do ' "$(seq -s ' ' $again)" >> "$script.new"
    printf '%q ' "$here/common/timeout.pl" 150 /usr/bin/env CF_SECONDS=60 "${vars[@]}" DYLD_LIBRARY_PATH="$LIB" BT_SHADER_DIR="$here/scenes" "${c[@]}" >> "$script.new"
    printf '> %q 2>&1; echo $? > %q; grep -q "^Invalid texture type" %q || break; echo %q; done\n' "$OUT/$p.log" "$OUT/$p.code" "$OUT/$p.log" "$p: Metal's checker took a texture for one of the wrong type" >> "$script.new"
done
mv "$script.new" "$script"
rm -f "$OUT"/part.??
split -l "${BATCH:-2}" "$script" "$OUT/part."
for b in "$OUT"/part.??; do ${run[@]+"${run[@]}"} /bin/bash "$b"; rm "$b"; done

# Metal also gives advice, such as a state set twice or a binding that the shader doesn't use, often as a line
# "... Validation" and then the advice. faults asks for a buffer of the largest size there is, which it calls too large.
problems() { awk '/ redundant setting of / { next } / Validation$/ { held = $0; next } held && /^(unused binding in|endEncoding without|previous setVisibilityResultMode was unused|newBufferWith.*must not exceed)/ { held = ""; next } held { print held; held = "" } { print } END { if (held) print held }' "$1"; }

# The leaks that count: made by a call into the library, but neither in the shader compiler, whose lists of free blocks the
# checker can't follow (soak.c checks that they stop growing), nor the system's: pages of autorelease pools and CoreFoundation's
# table (1128 bytes), which every thread keeps out of the checker's sight, and dispatch queues, which end a moment after their
# owner. An owner that is itself lost, such as a Metal queue, has a report of its own. What a program allocates in a function
# that the library calls is not the library's either: there the frame of the program, with its line, comes first.
[ $mode = leaks ] && problems() {
    awk 'function end() { if (ours && !known) print "leak in the runtime: " head }
        /^(Direct|Indirect) leak/ { end(); head = $0; ours = known = 0; page = $4 == 4096 * $7; table = $4 == 1128 * $7; next }
        /^ *#/ { if (/ in blood\$/ || (page && /#[12] .*libobjc/) || (table && /#2 .*CoreFoundation/) || /#3 .*libdispatch/) known = 1; if (/\.[cm]:[0-9]+/ && !ours) known = 1; if (/libwgpu_native/) ours = 1; next }
        { print } END { end() }' "$1"
}

failed=0
not_run=0
for p in "${programs[@]}"; do
    code=$(cat "$OUT/$p.code" 2>/dev/null || echo "none: not run")
    n=$(problems "$OUT/$p.log" | grep -cE "$bad")
    if [ "$mode" = metal ] && [ "$virtual_gpu" = 1 ] && [ "$p" = conform-sampling ] && [ "$code" = 0 ] && [ "$n" -gt 0 ]; then
        # On Apple Paravirtual device, Metal API validation warns on MTLSamplerBorderColor even though the GPU
        # handles ClampToBorderColor and the official library enables it the same way. Check no other report exists.
        other=$(problems "$OUT/$p.log" | awk '/ Sampler Descriptor Validation$/ { held = $0; next } held && /^MTLSamplerBorderColor.* is not supported on this device$/ { held = ""; next } held { print held; held = "" } { print } END { if (held) print held }' | grep -cE "$bad")
        if [ "$other" = 0 ]; then
            not_run=$((not_run + 1))
            echo "$p (border-color validation): not run on this GPU (Metal API validation warns on MTLSamplerBorderColor on $gpu_name, on the official library too)"
            continue
        fi
    fi
    # keep_stack.c loses blocks of this size on purpose.
    [ $mode = leaks ] && ! awk '/^Direct leak/ && $4 == 12347 * $7 { found = 1 } END { exit !found }' "$OUT/$p.log" && code="$code, but the leak checker did not work"
    # The checkers keep freed memory for a while, so the soak test's own measurement means nothing here.
    [ "$code" = 1 ] && grep -q '"result":"memory grows"' "$OUT/$p.log" && code=0
    [ "$code" = 0 ] && [ "$n" = 0 ] && continue
    failed=$((failed + 1))
    echo "$p: exit $code, $n reports, see $OUT/$p.log"
done
note=""
[ "$not_run" -gt 0 ] && note=" ($not_run check(s) not run on this GPU)"
echo "$failed of ${#programs[@]} programs with reports$note"
[ $failed -eq 0 ]
