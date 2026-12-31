#!/bin/bash
# Audit (read-only): which engine/shared files the SHIPPED product compiles (the Wasm editor/player
# sources listed in web-preview/build-wasm.sh — the desktop editor and exported games run the same
# module in a webview), versus everything under engine/ and shared/.
# Usage: bash tools/audit/product_reach.sh     (needs g++)
set -euo pipefail
cd "$(dirname "$0")/../.."
INCS="-I . -I engine -I engine/core -I engine/ecs -I engine/physics -I engine/audio -I engine/platform
      -I engine/rendering -I engine/animation -I engine/editor -I engine/debug -I engine/media -I engine/asset
      -I engine/scripting -I engine/rhi -I shared -I third_party -I web-preview/wasi"
SRCS=$(sed -n '/^SOURCES=(/,/^)/p' web-preview/build-wasm.sh | grep -oE 'REPO_ROOT/[^"]+\.cpp' | sed 's|REPO_ROOT/||')
[ -n "$SRCS" ] || { echo "could not read SOURCES=( ... ) from web-preview/build-wasm.sh" >&2; exit 1; }
{ for s in $SRCS; do g++ -std=c++20 -MM -DFM_WEBAUDIO=1 $INCS "$s"; echo "$s"; done; } | tr ' \\' '\n\n' |
    grep -E '(engine|shared)/' | xargs -n1 realpath --relative-to=. | grep -E '^(engine|shared)/' | sort -u > /tmp/fm_product_reach.txt
all=$(git ls-files engine shared | grep -cE '\.(h|hpp|cpp)$')
lines_all=$(git ls-files engine shared | grep -E '\.(h|hpp|cpp)$' | xargs cat | wc -l)
lines_used=$(xargs cat < /tmp/fm_product_reach.txt | wc -l)
echo "shipped product compiles $(wc -l < /tmp/fm_product_reach.txt) of $all engine/shared files ($lines_used of $lines_all lines); list: /tmp/fm_product_reach.txt"
