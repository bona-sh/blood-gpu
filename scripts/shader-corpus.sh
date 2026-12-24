#!/usr/bin/env bash
# Compares this repository's shader compiler with the official naga 29 on the WGSL of public projects:
# which shaders each accepts, and whether xcrun metal compiles what this one writes.
#
#   scripts/shader-corpus.sh [PROJECT...]     (default: all but dawn, whose 12000 small tests take ten minutes)
#
# Needs git, python3, cargo, blood and Xcode's Metal toolchain. The projects are fetched at fixed commits, only the files
# that hold shaders, and nothing in them runs. All have permissive licenses; none of their files are part of this
# repository.
#
# Environment variables:
#   CORPUS_DIR   - Downloads and results (default: <repo>/dist/shader-corpus)
#   CAPABILITIES - naga::valid::Capabilities bits, in hexadecimal (default: those of an Apple M GPU with every feature on)
#   JOBS         - Metal compilers at a time (default: 4)
#   BLOOD_BIN    - Path to the blood compiler binary (default: blood)

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DIFF="$ROOT/tests/native/shader_diff"
OUT="${CORPUS_DIR:-$ROOT/dist/shader-corpus}"
CAPABILITIES="${CAPABILITIES:-20d35d7d6ad}"
BLOOD_BIN="${BLOOD_BIN:-blood}"

# name repository commit file patterns
PROJECTS='
ambient            AmbientRun/Ambient            ef44a742ef8e1467a6b7485e61f9e28095fc8764  *.wgsl
bevy               bevyengine/bevy               f667c282dad2c1419afb5836ded22a3ec263970e  *.wgsl
blade              kvark/blade                   1c7ed041cb24b707ed84fb986df366e36425989c  *.wgsl
dawn               google/dawn                   d61d773cac79bc61431ad0c5d11b1956e1e6dc89  /test/tint/**/*.wgsl
egui               emilk/egui                    74e4dac7ac472446af76e8e6ec85581bb777fdfb  *.wgsl
glyphon            grovesNL/glyphon              8c1c2abdac42b08a4d835022809cd0be13d7fe06  *.wgsl
iced               iced-rs/iced                  1778a675d3183f40c2e7cc2ab3234fe03cdba734  *.wgsl
learn-wgpu         sotrh/learn-wgpu              cbf52e19527725132f1ad49fc19dbad8af83e26c  *.wgsl
lyon               nical/lyon                    2b484f04b017caaba7a3a6c00f523bc5237330a2  *.wgsl
nannou             nannou-org/nannou             02860f42c400aa32403824dc2fc7d327b8c9ad7c  *.wgsl
orillusion         Orillusion/orillusion         908fd3d65c8d4b6b4fc11117e3323bee047faa76  /src/**/*.ts
pixels             parasyte/pixels               c681486feaaaf413b2db5c7b57d342677f0dfd87  *.wgsl
rend3              BVE-Reborn/rend3              d088a841b0469d07d5a7ff3f4d784e97b4a194d5  *.wgsl
rerun              rerun-io/rerun                c026e1ec0e3040cdc3f0190fbb285de40aeec055  *.wgsl
ruffle             ruffle-rs/ruffle              a2040c9aea45a91f73cfef708bf5f8a9b74446a4  *.wgsl
vello              linebender/vello              b14c41d4efb5aa1127c8509366185559cbd08720  *.wgsl
webgpu-samples     webgpu/webgpu-samples         e040ec1a20dbbe01afed30c812e825b2639cfe5b  *.wgsl /sample/**/*.ts
webgpu-test        cx20/webgpu-test              f10164f44e89caba5b703e6b46d8710562fa1fae  /examples/**/*.html /examples/**/*.js *.wgsl
webgpu-utils       greggman/webgpu-utils         e6552a1b6797b3c88d27faa688cd8888837c9b28  /src/*.ts /examples/*.js
webgpufundamentals webgpu/webgpufundamentals     f2c1c4769ee1b7676876756e7986bf8d9907c6ba  /webgpu/*.html
wgpu               gfx-rs/wgpu                   923b896955655600c38ac93d6e9ae26845682f80  *.wgsl
wgpu-native        gfx-rs/wgpu-native            418b61e84a87cfb3230f11f89ec7230b43dd6f8d  *.wgsl
wgpu-py            pygfx/wgpu-py                 5c6054bbc182e244772d60dd180bd58b650d82bf  *.py *.wgsl
'

fetch() {
    local name=$1 repository=$2 commit=$3 dir="$OUT/src/$1"
    shift 3
    [[ -e "$dir/.fetched-$commit" ]] && return
    echo "==> Fetching $name"
    mkdir -p "$dir"
    git init -q "$dir"
    git -C "$dir" config core.sparseCheckout true
    git -C "$dir" config remote.origin.url "https://github.com/$repository"
    printf '%s\n' "$@" '/LICENSE*' > "$dir/.git/info/sparse-checkout"
    git -C "$dir" fetch -q --depth 1 --filter=blob:none origin "$commit"
    git -C "$dir" -c advice.detachedHead=false -c core.hooksPath=/dev/null checkout -q FETCH_HEAD
    touch "$dir/.fetched-$commit"
}

mkdir -p "$OUT/src"
wanted=" $* "
picked=()
while read -r name repository commit patterns; do
    [[ -z "$name" ]] && continue
    if [[ $# -gt 0 ]]; then [[ "$wanted" == *" $name "* ]] || continue
    elif [[ "$name" == dawn ]]; then continue; fi
    set -f; fetch "$name" "$repository" "$commit" $patterns; set +f
    picked+=("$name")
done <<< "$PROJECTS"
[[ ${#picked[@]} -gt 0 ]] || { echo "error: no such project" >&2; exit 1; }

echo "==> Building both compilers"
CARGO_TARGET_DIR="$OUT/target" cargo build -q --release --manifest-path "$DIFF/Cargo.toml"
(cd "$ROOT" && "$BLOOD_BIN" build wgpu_native.main --release --emit staticlib -o "$OUT/libbgn_shader.a" > /dev/null)
cc -std=gnu17 -O2 "$DIFF/blood_verdict.c" "$OUT/libbgn_shader.a" -o "$OUT/blood-verdict"

run="$OUT/run"
rm -rf "$run"
mkdir -p "$run/shaders" "$run/metal"
python3 -I "$DIFF/collect.py" "$OUT/src" "$run/shaders" "${picked[@]}"
find "$run/shaders" -name '*.wgsl' | sort > "$run/list"
"$OUT/target/release/naga-verdict" "$CAPABILITIES" < "$run/list" > "$run/naga.tsv"
"$OUT/blood-verdict" "$CAPABILITIES" "$run/metal" < "$run/list" > "$run/blood.tsv"
status=0
python3 -I "$DIFF/compare.py" "$run/naga.tsv" "$run/blood.tsv" "$DIFF/accepted.txt" || status=1

echo "==> Compiling the Metal code"
(cd "$run/metal" && find . -name '*.metal' -print0 | xargs -0 -n 25 -P "${JOBS:-4}" xcrun metal -std=metal3.2 -w -fsyntax-only) > "$run/metal.log" 2>&1 || true
failed="$(grep -E '^[^ ]+: (fatal )?error:' "$run/metal.log" | cut -d: -f1 | sort -u || true)"
echo "$(find "$run/metal" -name '*.metal' | wc -l | tr -d ' ') files, $(grep -c . <<< "$failed" || true) with errors"
while read -r file; do
    [[ -z "$file" ]] && continue
    number="${file#./}"
    echo "  $(basename "$(sed -n "${number%%.*}p" "$run/list")"): $(grep -m1 -F "$file" "$run/metal.log" | sed 's/^[^ ]* //')"
done <<< "$failed"
exit $status
