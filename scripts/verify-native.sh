#!/usr/bin/env bash
# Builds libwgpu_native.dylib and compares it with the official wgpu-native release on this Mac's GPU.
#
#   scripts/verify-native.sh [PART...]     (default: all parts, in this order)
#
#   build     the library, a copy with address checking, and the headers against the release's
#   compiler  the shader compiler on its own: reflection, errors, threads, and that Apple's compiler takes its output
#   scenes    eleven demanding scenes, picture against picture
#   samples   thirteen official WebGPU samples, picture against picture
#   compute   compute shaders, result against result
#   regress   one program for each bug found so far
#   conform   what every call of the API returns and reports, right or wrong
#   examples  wgpu-native's own C examples, unmodified
#   asan      the programs above with memory and undefined-behaviour checks
#   metal     the programs above under Apple's API and shader validation
#
# Prints one line per part and exits non-zero if any fails. Every other part needs "build" to have run once.
#
# Environment variables:
#   REF_LIB    - Directory of the official libwgpu_native.dylib (default: the pinned release, downloaded into OUT)
#   OUT        - Logs, pictures and results (default: <repo>/target/verify-native)
#   GPU_RUN    - Goes in front of every program that uses the GPU, e.g. a script that takes a lock and sets a time limit
#                (default: a limit of five minutes)
#   BLOOD_BIN  - Path to the blood compiler binary (default: blood)

set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export OUT="${OUT:-$ROOT/target/verify-native}"
export BLOOD_BIN="${BLOOD_BIN:-blood}" GPU_RUN="${GPU_RUN:-}"
mkdir -p "$OUT/logs" && OUT="$(cd "$OUT" && pwd)" || exit 2
BASE="$OUT"
cat > "$BASE/timeout" <<'EOF'
#!/usr/bin/perl
use strict; use warnings;
use Errno qw(EINTR);
my $secs = shift @ARGV;
my $pid = fork();
die "fork: $!" unless defined $pid;
if ($pid == 0) {
    setpgrp(0, 0);
    exec @ARGV or exit 127;
}
my $timed_out = 0;
$SIG{ALRM} = sub {
    $timed_out = 1;
    kill 'TERM', -$pid;
    select(undef, undef, undef, 2);
    kill 'KILL', -$pid;
};
$SIG{TERM} = $SIG{INT} = sub { kill 'TERM', -$pid; exit 130; };
alarm($secs);
my $r;
do { $r = waitpid($pid, 0); } while $r < 0 && $! == EINTR;
alarm(0);
exit 124 if $timed_out;
exit($? & 127 ? 128 + ($? & 127) : $? >> 8);
EOF
chmod +x "$BASE/timeout"
if [[ -z "$GPU_RUN" ]]; then
    printf '#!/bin/sh\nexec %q 300 "$@"\n' "$BASE/timeout" > "$BASE/limit"
    chmod +x "$BASE/limit"
    GPU_RUN="$BASE/limit"
fi
LIB="$ROOT/dist/wgpu-native/lib"
CHECKED="$ROOT/dist/wgpu-native-sanitize/lib"
TESTS="$ROOT/tests/native"

release=https://github.com/gfx-rs/wgpu-native/releases/download/v29.0.1.1/wgpu-macos-aarch64-release.zip
sha256=a5797a37b1adf720bcd5dcffb291edbbd5b7b14be0a3874c28e6393a655a7a3e
if [[ -z "${REF_LIB:-}" ]]; then
    zip="$BASE/wgpu-native-v29.0.1.1.zip"
    [[ -f "$zip" ]] || curl -fsSL --connect-timeout 30 --max-time 120 -o "$zip" "$release" || { echo "error: can't download $release" >&2; exit 2; }
    [[ "$(shasum -a 256 "$zip" | cut -d' ' -f1)" == "$sha256" ]] || { echo "error: $zip has the wrong checksum" >&2; exit 2; }
    [[ -d "$BASE/release" ]] || unzip -q "$zip" -d "$BASE/release" || exit 2
    REF_LIB="$BASE/release/lib"
fi
REF_LIB="$(cd "$REF_LIB" && pwd)" || exit 2
export REF_LIB TEST_LIB="$LIB"

build() {
    "$BASE/timeout" 900 "$ROOT/scripts/build-native.sh" || return 1
    SANITIZE=address,undefined SHADER_LIB="$ROOT/dist/wgpu-native/obj/libbgn_shader.a" "$BASE/timeout" 900 "$ROOT/scripts/build-native.sh" || return 1
    local h dir="$REF_LIB/../include/webgpu"
    [[ -d "$dir" ]] || dir="$REF_LIB/include/webgpu"
    for h in webgpu.h wgpu.h; do cmp "$dir/$h" "$ROOT/dist/wgpu-native/include/webgpu/$h" || return 1; done
}
compiler() {
    mkdir -p "$OUT"
    cc -dynamiclib -Wl,-force_load,"$ROOT/dist/wgpu-native/obj/libbgn_shader.a" -o "$OUT/libbgn_shader.dylib" || return 1
    cc -O2 "$TESTS/shader_service_test.c" -o "$OUT/service" || return 1
    clang -fobjc-arc -framework Metal -framework Foundation "$TESTS/shader_service_gpu.m" -o "$OUT/service_gpu" || return 1
    "$BASE/timeout" 300 "$OUT/service" "$OUT/libbgn_shader.dylib" "$OUT" "$TESTS"/shaders/*.wgsl || return 1
    $GPU_RUN "$OUT/service_gpu" "$OUT/libbgn_shader.dylib"
}
scenes() { "$TESTS/run_scenes.sh"; }
samples() { "$TESTS/run_samples.sh"; }
compute() { "$TESTS/run_compute.sh" "$REF_LIB" "$LIB"; }
regress() { "$TESTS/run_regress.sh" "$REF_LIB" "$LIB"; }
conform() { "$TESTS/run_conform.sh" "$REF_LIB" "$LIB"; }
examples() { "$TESTS/run_upstream_examples.sh" "$REF_LIB" "$LIB"; }
asan() { "$TESTS/run_robust.sh" asan "$CHECKED"; }
metal() { "$TESTS/run_robust.sh" metal "$LIB"; }

parts=("$@")
[[ ${#parts[@]} -gt 0 ]] || parts=(build compiler scenes samples compute regress conform examples asan metal)
failed=0
for p in "${parts[@]}"; do
    case "$p" in build | compiler | scenes | samples | compute | regress | conform | examples | asan | metal) ;; *) echo "unknown part $p" >&2; exit 2 ;; esac
    log="$BASE/logs/$p.txt"
    from=$SECONDS
    if (OUT="$BASE/$p"; "$p") > "$log" 2>&1; then verdict=ok; else verdict=FAIL; failed=1; fi
    printf '%-4s  %-8s  %4d s  %s\n' "$verdict" "$p" "$((SECONDS - from))" "$(tail -1 "$log")"
    [[ $verdict == ok ]] || echo "      see $log"
done
exit $failed
