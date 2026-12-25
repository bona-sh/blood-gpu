#!/bin/bash
# Builds wgpu-native's own C examples, unmodified, and compares what they do on two builds of libwgpu_native.dylib.
#   [GPU_RUN="wrapper args"] [OUT=dir] [TARBALL=file] tests/native/run_upstream_examples.sh REF_LIB TEST_LIB
# REF_LIB and TEST_LIB are the directories holding each libwgpu_native.dylib. Each example is built once against the
# reference and run on both, then built again against the test library to check that it links.
# The source is downloaded from the pinned tag into OUT and must have the checksum below (TARBALL skips the download).
# The examples that open a window (triangle, texture_arrays) need GLFW and are left out.
set -u
tag=v29.0.1.1
sha256=6008651e1d10022d4ded15b69405b4ba88577be5d623938ba98ad241b2cbf818
examples=(capture compute enumerate_adapters immediates metal_interop)

here=$(cd "$(dirname "$0")" && pwd)
[ $# -eq 2 ] || { sed -n '2,8s/^# \{0,1\}//p' "$0" >&2; exit 2; }
REF_LIB=$(cd "$1" && pwd) && TEST_LIB=$(cd "$2" && pwd) || exit 2
for d in "$REF_LIB" "$TEST_LIB"; do [ -f "$d/libwgpu_native.dylib" ] || { echo "no libwgpu_native.dylib in $d" >&2; exit 2; }; done
OUT=${OUT:-$here/../../target/native-examples}
mkdir -p "$OUT" && OUT=$(cd "$OUT" && pwd) || exit 2
read -r -a run <<< "${GPU_RUN:-}"

tarball=${TARBALL:-$OUT/wgpu-native-$tag.tar.gz}
[ -f "$tarball" ] || curl -fsSL --connect-timeout 30 --max-time 120 -o "$tarball" "https://github.com/gfx-rs/wgpu-native/archive/refs/tags/$tag.tar.gz" || { echo "download failed" >&2; exit 2; }
[ "$(shasum -a 256 "$tarball" | cut -d' ' -f1)" = $sha256 ] || { echo "$tarball isn't the pinned release: wrong checksum" >&2; exit 2; }
src=$OUT/src
mkdir -p "$src" "$OUT/include/webgpu-headers" "$OUT/ref" "$OUT/test" || exit 2
tar -xzf "$tarball" -C "$src" --strip-components 1 || exit 2
# The archive leaves out the webgpu-headers submodule; the same header is in this repository.
cp "$here"/../../pkg/wgpu_native/include/webgpu/*.h "$OUT/include/webgpu-headers/" || exit 2

build() { # library directory, example, output
    # The flags of the examples' CMake files.
    cc -std=c99 -O2 -x objective-c -Wall -Wextra -DSTB_IMAGE_WRITE_IMPLEMENTATION -I "$src/ffi" -I "$OUT/include" -I "$OUT/include/webgpu-headers" -I "$src/examples/framework" \
        "$src/examples/$2/main.c" "$src/examples/framework/framework.c" -L"$1" -lwgpu_native \
        -framework Foundation -framework CoreFoundation -framework QuartzCore -framework Metal -o "$3"
}
# Addresses change from run to run; only null or not is compared. The queue is left out: the official library always
# returns null for it ("wgpu-hal does not expose the raw MTLCommandQueue"), this one the real queue.
steady() { sed -E 's/0x0([^0-9a-f]|$)/NULL\1/g; s/0x[0-9a-f]{6,}/ADDRESS/g; s/ native_queue=[A-Z]+//; /native_queue is not available/d'; }

failed=0
for x in "${examples[@]}"; do
    verdict=ok
    : > "$OUT/$x.diff"
    if ! build "$REF_LIB" "$x" "$OUT/ref/$x" 2> "$OUT/$x.build.log"; then verdict="FAIL does not build, see $OUT/$x.build.log"
    elif ! build "$TEST_LIB" "$x" "$OUT/test/$x" 2>> "$OUT/$x.build.log"; then verdict="FAIL does not link against the test library, see $OUT/$x.build.log"
    else
        for side in ref test; do
            [ $side = ref ] && lib=$REF_LIB || lib=$TEST_LIB
            # The examples read their shaders from, and write their pictures to, the current directory.
            dir=$(mktemp -d "$OUT/$side/$x.XXXXXX") && cp "$src/examples/$x"/* "$dir" || exit 2
            (cd "$dir" && ${run[@]+"${run[@]}"} /usr/bin/env DYLD_LIBRARY_PATH="$lib" "$OUT/ref/$x" 2> "$OUT/$side/$x.err") | steady > "$OUT/$side/$x.txt"
            code=${PIPESTATUS[0]}
            [ "$code" -eq 0 ] || verdict="FAIL the $side run exited $code, see $OUT/$side/$x.err"
            # A digest of the picture, or of nothing if there is none, goes with the text.
            [ $x != capture ] || echo "red.png $(shasum -a 256 "$dir/red.png" | cut -d' ' -f1)" >> "$OUT/$side/$x.txt"
        done
        [ "$verdict" != ok ] || diff "$OUT/ref/$x.txt" "$OUT/test/$x.txt" > "$OUT/$x.diff" || verdict="FAIL the output differs:"
    fi
    printf '%-20s %s\n' "$x" "$verdict"
    [ "$verdict" = ok ] || { failed=1; sed 's/^/    /' "$OUT/$x.diff"; }
done
echo "left out: triangle and texture_arrays, which need a window (GLFW)"
exit $failed
