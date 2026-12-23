#!/usr/bin/env bash
# ============================================================================
# FM Engine — Full Engine Wasm Build Script
# ----------------------------------------------------------------------------
# Compiles the full FM Engine core (Math, EngineLoop, ECS, Scene, Transform,
# Camera, Physics) plus the Wasm bridge (web_main.cpp) into a WebAssembly
# module (fm_engine.wasm + fm_engine.js) that the browser loads.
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

echo "[FM Engine] Building full engine Wasm bridge..."
echo "  Repo root:  $REPO_ROOT"
echo "  Output:     $OUT_DIR"

mkdir -p "$OUT_DIR"

emcc \
    "$REPO_ROOT/web_main.cpp" \
    -I "$REPO_ROOT" \
    -I "$REPO_ROOT/engine" \
    -I "$REPO_ROOT/engine/core" \
    -I "$REPO_ROOT/engine/ecs" \
    -I "$REPO_ROOT/engine/physics" \
    -std=c++17 \
    -O0 \
    -s USE_LIBCXX=1 \
    -s MODULARIZE=1 \
    -s EXPORT_NAME=FMEngine \
    -s EXPORTED_FUNCTIONS='["_fm_engine_init","_fm_engine_tick","_fm_engine_shutdown","_fm_engine_set_rotation","_fm_engine_set_zoom","_fm_engine_set_camera","_fm_engine_get_view_matrix","_fm_engine_get_proj_matrix","_fm_engine_get_entity_matrix","_fm_engine_get_entity_count","_fm_engine_get_stats","_fm_engine_set_fps","_fm_engine_get_engine_version","_fm_engine_is_initialized"]' \
    -s ENVIRONMENT=web \
    -s SINGLE_FILE=1 \
    -o "$OUT_DIR/fm_engine.js" 2>&1 | tee "$OUT_DIR/build.log"

echo "[FM Engine] Wasm build complete."
echo "  $OUT_DIR/fm_engine.js"
echo "  $OUT_DIR/fm_engine.wasm"
