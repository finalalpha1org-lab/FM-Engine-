#!/usr/bin/env bash
# ============================================================================
# FM Engine — Emscripten Wasm Build Script
# ----------------------------------------------------------------------------
# Compiles the C++ engine bridge (web_main.cpp) into a WebAssembly module
# (fm_engine.wasm + fm_engine.js) that the browser loads.
#
# Prerequisites: Emscripten SDK installed (emsdk).
#   eval "$(emsdk env)"
#
# Output: web-preview/wasm/fm_engine.{wasm,js}
# ============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
OUT_DIR="$SCRIPT_DIR/wasm"

echo "[FM Engine] Building Wasm bridge..."
echo "  Repo root:  $REPO_ROOT"
echo "  Output:     $OUT_DIR"

mkdir -p "$OUT_DIR"

# Flags:
#   --no-entry            — no main() function; module exposes exported C functions
#   -s MODULARIZE=1       — export a JS module (ES6 default export)
#   -s EXPORT_NAME=FMEngine — module factory name
#   -s ALLOW_MEMORY_GROWTH=1 — let Wasm heap grow
#   -O2                   — optimize
#   -s EXPORTED_FUNCTIONS — list of C functions to export
#   -s EXPORTED_RUNTIME_METHODS — JS runtime helpers (cwrap, ccall, etc.)
#   -s ENVIRONMENT=web    — target browser only

emcc \
    --no-entry \
    "$REPO_ROOT/web_main.cpp" \
    -I "$REPO_ROOT" \
    -I "$REPO_ROOT/engine" \
    -I "$REPO_ROOT/engine/core" \
    -std=c++17 \
    -O2 \
    -s MODULARIZE=1 \
    -s EXPORT_NAME=FMEngine \
    -s ALLOW_MEMORY_GROWTH=1 \
    -s EXPORTED_FUNCTIONS='["_fm_engine_init","_fm_engine_update","_fm_engine_set_rotation","_fm_engine_set_zoom","_fm_engine_get_model_matrix","_fm_engine_get_view_matrix","_fm_engine_get_proj_matrix","_fm_engine_get_stats","_fm_engine_set_fps","_fm_engine_get_engine_version"]' \
    -s EXPORTED_RUNTIME_METHODS='["cwrap","ccall","getValue","setValue","UTF8ToString","stringToUTF8"]' \
    -s ENVIRONMENT=web \
    -o "$OUT_DIR/fm_engine.js" 2>&1 | tee "$OUT_DIR/build.log"

echo "[FM Engine] Wasm build complete."
echo "  $OUT_DIR/fm_engine.js"
echo "  $OUT_DIR/fm_engine.wasm"
