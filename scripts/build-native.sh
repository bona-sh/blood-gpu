#!/usr/bin/env bash
# Builds the drop-in replacement for libwgpu_native.dylib (macOS 15 or later, Apple silicon) into
#   dist/wgpu-native/include/webgpu/{webgpu.h,wgpu.h}
#   dist/wgpu-native/lib/libwgpu_native.dylib
# The shader compiler (Blood) is linked in statically, so the dylib has no companions.
#
# Environment variables:
#   BLOOD_BIN  - Path to the blood compiler binary (default: blood)
#   CC         - Clang (default: clang)
#   DIST_DIR   - Output directory (default: <repo>/dist/wgpu-native)
#   SANITIZE   - e.g. "address,undefined": instruments the runtime (default output: <repo>/dist/wgpu-native-sanitize)
#   SHADER_LIB - Use this static library instead of building the shader compiler
#   JOBS       - Files compiled at the same time (default: 4)
#   KEEP_SYMBOLS - Set: the dylib keeps the names of its internal functions, for debuggers and checkers

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SANITIZE="${SANITIZE:-}"
DIST_DIR="${DIST_DIR:-$ROOT/dist/wgpu-native${SANITIZE:+-sanitize}}"
BLOOD_BIN="${BLOOD_BIN:-blood}"
CC="${CC:-clang}"
SRC="$ROOT/pkg/wgpu_native/csrc"
OBJ="$DIST_DIR/obj"
LIB="$DIST_DIR/lib/libwgpu_native.dylib"

if [[ "$(uname -s)-$(uname -m)" != "Darwin-arm64" ]]; then
    echo "error: this library needs macOS on Apple silicon" >&2
    exit 1
fi
mkdir -p "$OBJ" "$DIST_DIR/lib" "$DIST_DIR/include/webgpu"

if [[ -z "${SHADER_LIB:-}" ]]; then
    SHADER_LIB="$OBJ/libbgn_shader.a"
    echo "==> [1/3] Building the shader compiler ($SHADER_LIB)"
    (cd "$ROOT" && "$BLOOD_BIN" build wgpu_native.main --release --emit staticlib -o "$SHADER_LIB")
else
    echo "==> [1/3] Using the shader compiler in $SHADER_LIB"
fi

echo "==> [2/3] Compiling the Metal runtime"
FLAGS=(-arch arm64 -mmacosx-version-min=15.0 -std=gnu17 -fobjc-arc -fvisibility=hidden -Wall -Wextra -Werror
    -I "$ROOT/pkg/wgpu_native/include" -g)
if [[ -n "$SANITIZE" ]]; then
    FLAGS+=(-O1 -fno-omit-frame-pointer "-fsanitize=$SANITIZE" -fno-sanitize-recover=undefined)
else
    FLAGS+=(-O3 -flto=thin)
fi
OBJECTS=()
PIDS=()
for f in "$SRC"/*.m; do
    o="$OBJ/$(basename "$f" .m).o"
    OBJECTS+=("$o")
    "$CC" "${FLAGS[@]}" -c "$f" -o "$o" &
    PIDS+=($!)
    if ((${#PIDS[@]} == ${JOBS:-4})); then
        wait "${PIDS[0]}"
        PIDS=("${PIDS[@]:1}")
    fi
done
for p in ${PIDS[@]+"${PIDS[@]}"}; do wait "$p"; done

echo "==> [3/3] Linking $LIB"
"$CC" "${FLAGS[@]}" -dynamiclib "${OBJECTS[@]}" "$SHADER_LIB" -o "$LIB" \
    -install_name @rpath/libwgpu_native.dylib -exported_symbols_list "$SRC/exported_symbols.txt" -Wl,-dead_strip \
    -framework Metal -framework QuartzCore -framework Foundation -framework CoreGraphics
if [[ -z "$SANITIZE" ]]; then
    [[ -n "${KEEP_SYMBOLS:-}" ]] || strip -x "$LIB"
    codesign --force --sign - "$LIB" 2>/dev/null
fi
cp "$ROOT"/pkg/wgpu_native/include/webgpu/{webgpu.h,wgpu.h} "$DIST_DIR/include/webgpu/"

if ! diff <(nm -gU "$LIB" | awk '{print $3}' | sort) <(sort "$SRC/exported_symbols.txt"); then
    echo "error: the exported names differ from exported_symbols.txt" >&2
    exit 1
fi
echo "built $LIB ($(wc -l < "$SRC/exported_symbols.txt" | tr -d ' ') functions, $(du -h "$LIB" | cut -f1 | tr -d ' '))"
