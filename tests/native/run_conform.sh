#!/bin/bash
# Runs the API conformance program on two builds of libwgpu_native.dylib and compares what they print.
#   [GPU_RUN="wrapper args"] [OUT=dir] tests/native/run_conform.sh REF_LIB TEST_LIB [group...]
# REF_LIB and TEST_LIB are the directories holding each libwgpu_native.dylib. The same binary runs on both.
# GPU_RUN goes in front of every program that uses the GPU, e.g. a script that takes a lock and sets a time limit.
# BATCH=n runs n groups in each such program instead of one. REUSE_REF=1 keeps the reference results already in OUT.
# Differences reviewed and accepted are listed, each with its reason, in conform/accepted.txt. Exits 1 on any other.
set -u
here=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 2 ] || { sed -n '2,8s/^# \{0,1\}//p' "$0" >&2; exit 2; }
REF_LIB=$(cd "$1" && pwd) && TEST_LIB=$(cd "$2" && pwd) || exit 2
shift 2
for d in "$REF_LIB" "$TEST_LIB"; do [ -f "$d/libwgpu_native.dylib" ] || { echo "no libwgpu_native.dylib in $d" >&2; exit 2; }; done
OUT=${OUT:-$here/../../target/native-conform}
mkdir -p "$OUT/ref" "$OUT/test" && OUT=$(cd "$OUT" && pwd) || exit 2
read -r -a run <<< "${GPU_RUN:-}"

cc -std=c11 -Wall -Wextra -Werror -O1 -g -I "$here/../../pkg/wgpu_native/include" "$here"/conform/*.c "$here/common/bt.c" \
    -L"$REF_LIB" -lwgpu_native -framework QuartzCore -framework Foundation -lobjc -o "$OUT/conform" || exit 2

groups=("$@")
# The variable goes through env because the system strips DYLD_* from wrapper scripts. No rpath is linked in, so a
# missing library is an error and never a silent fallback to another copy.
[ ${#groups[@]} -gt 0 ] || while read -r x; do groups+=("$x"); done < <(/usr/bin/perl -e 'alarm 30; exec @ARGV' /usr/bin/env DYLD_LIBRARY_PATH="$REF_LIB" "$OUT/conform" --list)
[ ${#groups[@]} -gt 0 ] || { echo "no groups" >&2; exit 2; }

echo "reference $(shasum -a 256 "$REF_LIB/libwgpu_native.dylib" | cut -c1-16)  test $(shasum -a 256 "$TEST_LIB/libwgpu_native.dylib" | cut -c1-16)  results in $OUT"
broken=0
batch=${BATCH:-1}
for side in ref test; do
    [ $side = ref ] && lib=$REF_LIB || lib=$TEST_LIB
    todo=()
    for s in "${groups[@]}"; do
        [ $side = ref ] && [ "${REUSE_REF:-}" = 1 ] && [ -s "$OUT/ref/$s.txt" ] || todo+=("$s")
    done
    for ((at = 0; at < ${#todo[@]}; at += batch)); do
        now=("${todo[@]:at:batch}")
        : > "$OUT/$side.log"
        ${run[@]+"${run[@]}"} /usr/bin/env DYLD_LIBRARY_PATH="$lib" "$OUT/conform" --log "$OUT/$side.log" "${now[@]}" > "$OUT/$side.out"
        code=$?
        for s in "${now[@]}"; do
            grep "^$s/" "$OUT/$side.out" > "$OUT/$side/$s.txt"
            grep -v '^stack backtrace\|^ *[0-9]*: \|^  *at ' "$OUT/$side.log" > "$OUT/$side/$s.log"
            [ $code -eq 0 ] && [ -s "$OUT/$side/$s.txt" ] || { echo "$s: the $side run exited $code, see $OUT/$side/$s.log"; broken=1; }
        done
    done
done

files() { for s in "${groups[@]}"; do printf '%s\n' "$OUT/$1/$s.txt"; done; }
ref_files=() test_files=()
while read -r f; do ref_files+=("$f"); done < <(files ref)
while read -r f; do test_files+=("$f"); done < <(files test)
# Lines are matched by name; a name printed several times is matched in order.
key() { cat "$@" | awk '{ i = index($0, ": "); k = substr($0, 1, i - 1); printf "%s\t%d\t%s\n", k, ++n[k], substr($0, i + 2) }'; }
key "${ref_files[@]}" > "$OUT/ref.tsv"
key "${test_files[@]}" > "$OUT/test.tsv"
awk -F'\t' 'NR == FNR { k = $1 "\t" $2; ref[k] = $3; order[++n] = k; next }
    { k = $1 "\t" $2; if (!(k in ref)) printf "%s\t%s\t%s\n", $1, "(no line)", $3; else if (ref[k] != $3) printf "%s\t%s\t%s\n", $1, ref[k], $3; seen[k] = 1 }
    END { for (i = 1; i <= n; i++) if (!(order[i] in seen)) { split(order[i], p, "\t"); printf "%s\t%s\t%s\n", p[1], ref[order[i]], "(no line)" } }' "$OUT/ref.tsv" "$OUT/test.tsv" | sort > "$OUT/differences.tsv"

# accepted.txt: name | reference outcome | test outcome | reason, the first three as shell patterns.
trim() { local s=$1; s=${s#"${s%%[![:space:]]*}"}; printf '%s' "${s%"${s##*[![:space:]]}"}"; }
names=() refs=() tests=() reasons=() used=()
while IFS='|' read -r a b c d; do
    a=$(trim "$a")
    case $a in ''|'#'*) continue ;; esac
    d=$(trim "${d:-}")
    [ -n "$d" ] || { echo "accepted.txt: '$a' has no reason" >&2; exit 2; }
    names+=("$a"); refs+=("$(trim "$b")"); tests+=("$(trim "$c")"); reasons+=("$d"); used+=(0)
done < "$here/conform/accepted.txt"
: > "$OUT/unexpected.txt"; : > "$OUT/accepted.txt"
while IFS=$'\t' read -r name was is; do
    hit=
    for ((i = 0; i < ${#names[@]}; i++)); do
        # shellcheck disable=SC2053
        if [[ $name == ${names[i]} && $was == ${refs[i]} && $is == ${tests[i]} ]]; then hit=$i; break; fi
    done
    if [ -n "$hit" ]; then
        used[hit]=$((used[hit] + 1))
        printf '%s: %s -> %s (%s)\n' "$name" "$was" "$is" "${reasons[hit]}" >> "$OUT/accepted.txt"
    else
        printf '%s\n    reference: %s\n    test:      %s\n' "$name" "${was:0:300}" "${is:0:300}" >> "$OUT/unexpected.txt"
    fi
done < "$OUT/differences.tsv"

cat "$OUT/unexpected.txt"
if [ ${#names[@]} -gt 0 ] && [ -s "$OUT/accepted.txt" ]; then
    echo "accepted differences:"
    for ((i = 0; i < ${#names[@]}; i++)); do [ "${used[i]}" -gt 0 ] && printf '  %4d  %s: %s\n' "${used[i]}" "${names[i]}" "${reasons[i]}"; done
fi
printf '%-14s %7s %7s %9s %10s\n' group lines same accepted different
total=0
for s in "${groups[@]}"; do
    lines=$(wc -l < "$OUT/ref/$s.txt" | tr -d ' ')
    a=$(grep -c "^$s/" "$OUT/accepted.txt"); u=$(grep -c "^$s/" "$OUT/unexpected.txt"); all=$(grep -c "^$s/" "$OUT/differences.tsv")
    printf '%-14s %7s %7s %9s %10s\n' "$s" "$lines" "$((lines - all < 0 ? 0 : lines - all))" "$a" "$u"
    total=$((total + u))
done
wrong() { cat "$@" | grep -c ': WRONG\|OUT OF ORDER'; }
echo "$total unexpected differences. Outcomes that are wrong by themselves: reference $(wrong "${ref_files[@]}"), test $(wrong "${test_files[@]}")"
[ "$total" -eq 0 ] && [ $broken -eq 0 ]
