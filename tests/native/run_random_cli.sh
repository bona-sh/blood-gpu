#!/bin/bash
# As run_random.sh, for the Metal code the `blood-gpu` command writes, which another writer makes than the library's.
#   [GPU_RUN="wrapper args"] [OUT=dir] tests/native/run_random_cli.sh BLOOD_GPU [COUNT] [SEED] [KIND]
# BLOOD_GPU is the command. Exits 0 when every program gives the right words.
set -u
here=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 1 ] && [ -x "$1" ] || { sed -n '2,4s/^# \{0,1\}//p' "$0" >&2; exit 2; }
cli=$1 count=${2:-200} seed=${3:-1} kind=${4:-plain}
OUT=${OUT:-$here/../../target/native-random-cli}
mkdir -p "$OUT" && OUT=$(cd "$OUT" && pwd) || exit 2
read -r -a run <<< "${GPU_RUN:-}"

clang -fobjc-arc -Wall -Wextra -Werror -O1 -g "$here/compute/run_metal.m" -framework Foundation -framework Metal \
    -o "$OUT/run" || exit 2
python3 "$here/compute/random/generate.py" "$OUT/seed$seed" "$count" "$seed" "$kind" || exit 2
# Writes the words of the input buffer, and the Metal code of each program next to it.
python3 -B - "$cli" "$OUT" "$here/compute/random" "$OUT/seed$seed"/*.wgsl <<'EOF' || exit 2
import json, struct, subprocess, sys
command, out, random, *paths = sys.argv[1:]
sys.path.insert(0, random)
import interpret
open(out + '/input.bin', 'wb').write(struct.pack('<256I', *interpret.INPUT))
lines = ''.join(json.dumps({'id': p, 'wgsl': open(p).read()}) + '\n' for p in paths)
answers = [json.loads(x) for x in subprocess.run([command, '--to-msl-ndjson'], input=lines, stdout=subprocess.PIPE, text=True).stdout.splitlines()]
if len(answers) != len(paths): sys.exit(f'{len(answers)} answers for {len(paths)} programs')
for a in answers:
    if not a['ok']: print('REFUSED', a['id'].rsplit('/', 1)[-1], a['error'].splitlines()[0])
    open(a['id'][:-5] + '.metal', 'w').write(a['msl'] if a['ok'] else '')
EOF
sources=() cases=()
for ((k = 0; k < count; k++)); do
    name=$OUT/seed$seed/$(printf 'random_%s_%03d' "$seed" "$k")
    sources+=("$name.wgsl") cases+=("$name.metal")
done
python3 "$here/compute/random/interpret.py" "${sources[@]}" > "$OUT/right.txt" || exit 2
${run[@]+"${run[@]}"} "$OUT/run" "$OUT/input.bin" "${cases[@]}" > "$OUT/got.txt" 2> "$OUT/run.log" \
    || { echo "the runner failed, see $OUT/run.log" >&2; exit 2; }

diff "$OUT/right.txt" "$OUT/got.txt" > "$OUT/differences.txt"
wrong=$(grep -c '^<' "$OUT/differences.txt")
sed -n 's/^< \([^ ]*\) .*/WRONG \1/p' "$OUT/differences.txt"
echo "$count programs, $wrong wrong; command $(shasum -a 256 "$cli" | cut -c1-16), results in $OUT"
[ "$wrong" -eq 0 ]
