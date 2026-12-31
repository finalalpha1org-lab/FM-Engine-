#!/usr/bin/env bash
# Builds third_party/Jolt into a static library for the native tests (g++ or clang++).
#   FM_JOLT_OUT   output dir (default /tmp/fm-jolt); writes $FM_JOLT_OUT/libJolt.a
#   FM_JOLT_JOBS  parallel compiles (default: nproc)
#   CXX           compiler (default g++)
# Objects are reused when the source is older than the object and the flags are
# unchanged. Every TU (Jolt and FM) must use the same JPH_* defines; FM defines
# none, so Jolt uses its defaults (single precision, asserts off with NDEBUG).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="${FM_JOLT_OUT:-/tmp/fm-jolt}"
JOBS="${FM_JOLT_JOBS:-$(nproc 2>/dev/null || echo 2)}"
CXX="${CXX:-g++}"
FLAGS="-std=c++17 -O2 -DNDEBUG -pthread -fno-strict-aliasing -I$ROOT/third_party"
mkdir -p "$OUT/obj"
if [ "$(cat "$OUT/flags" 2>/dev/null)" != "$CXX $FLAGS" ]; then rm -f "$OUT"/obj/*.o; echo "$CXX $FLAGS" > "$OUT/flags"; fi
# GPU compute back ends (DX12/Vulkan/Metal) and the debug renderer are not used.
mapfile -t SRCS < <(cd "$ROOT/third_party" && find Jolt -name '*.cpp' \
    ! -path 'Jolt/Compute/DX12/*' ! -path 'Jolt/Compute/VK/*' ! -path 'Jolt/Compute/MTL/*' ! -path 'Jolt/Renderer/*' | sort)
echo "[jolt] ${#SRCS[@]} sources, $JOBS jobs, $CXX"
export ROOT OUT CXX FLAGS
printf '%s\n' "${SRCS[@]}" | xargs -P "$JOBS" -I{} bash -c '
    src="$ROOT/third_party/{}"; obj="$OUT/obj/$(echo {} | tr / _).o"
    if [ ! -f "$obj" ] || [ "$src" -nt "$obj" ]; then $CXX $FLAGS -c "$src" -o "$obj" || { echo "[jolt] FAILED {}"; exit 255; }; fi'
rm -f "$OUT/libJolt.a"
ar rcs "$OUT/libJolt.a" "$OUT"/obj/*.o
echo "[jolt] $OUT/libJolt.a ($(stat -c %s "$OUT/libJolt.a") bytes)"
