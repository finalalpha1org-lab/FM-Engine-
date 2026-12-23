#!/usr/bin/env bash
# ============================================================================
# FM Engine — Full Engine Wasm Build Script
# ----------------------------------------------------------------------------
# Compiles the full FM Engine core (Math, EngineLoop, ECS, Scene, Transform,
# Camera, Physics) plus the Wasm bridge (web_main.cpp) into a WebAssembly
# module that the browser loads.
#
# With -s SINGLE_FILE=1, the Wasm binary is embedded as base64 inside
# fm_engine.js — there is NO separate .wasm file. The browser loads a
# single self-contained file.
#
# Prerequisites: Emscripten SDK installed (emsdk).
#   eval "$(emsdk env)"
#
# Output: web-preview/wasm/fm_engine.js  (self-contained: JS glue + Wasm)
# ============================================================================
set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
OUT_DIR="$SCRIPT_DIR/wasm"

echo "[FM Engine] Building full engine Wasm bridge..."
echo "  Repo root:  $REPO_ROOT"
echo "  Output:     $OUT_DIR"

mkdir -p "$OUT_DIR"

# Optional: WebGPU backend compiled into the Wasm build (PlayCanvas-style
# "WebGPU and WebGL2" web rendering). Opt-in with FM_ENABLE_WEBGPU_WASM=1.
# The WebGPU C API symbols are left unresolved at link time
# (ALLOW_UNRESOLVED_SYMBOLS=1) and must be provided by a runtime JS shim;
# this path requires CI build verification before it is usable.
WEBGPU_FLAGS=""
if [ "${FM_ENABLE_WEBGPU_WASM:-0}" = "1" ]; then
    WEBGPU_FLAGS="-DFM_ENABLE_WEBGPU_WASM -I $REPO_ROOT/third_party/webgpu-headers -s ALLOW_UNRESOLVED_SYMBOLS=1"
    echo "[FM Engine] WebGPU-to-Wasm opt-in enabled (FM_ENABLE_WEBGPU_WASM=1)."
fi

# pipefail ensures emcc failures are not masked by tee's success.
emcc \
    "$REPO_ROOT/web_main.cpp" \
    -I "$REPO_ROOT" \
    -I "$REPO_ROOT/engine" \
    -I "$REPO_ROOT/engine/core" \
    -I "$REPO_ROOT/engine/ecs" \
    -I "$REPO_ROOT/engine/physics" \
    $WEBGPU_FLAGS \
    -std=c++17 \
    -O0 \
    -s MODULARIZE=1 \
    -s EXPORT_NAME=FMEngine \
    -s EXPORTED_FUNCTIONS='["_fm_engine_init","_fm_engine_tick","_fm_engine_shutdown","_fm_engine_set_rotation","_fm_engine_set_zoom","_fm_engine_set_camera","_fm_engine_get_view_matrix","_fm_engine_get_proj_matrix","_fm_engine_get_entity_matrix","_fm_engine_get_entity_count","_fm_engine_get_entity_position","_fm_engine_set_entity_position","_fm_engine_get_stats","_fm_engine_set_fps","_fm_engine_get_engine_version","_fm_engine_is_initialized","_fm_engine_webgpu_available"]' \
    -s ENVIRONMENT=web \
    -s SINGLE_FILE=1 \
    -o "$OUT_DIR/fm_engine.js" 2>&1 | tee "$OUT_DIR/build.log"

rc=${PIPESTATUS[0]}
if [ "$rc" -ne 0 ] || [ ! -s "$OUT_DIR/fm_engine.js" ]; then
    echo "::error::Wasm build failed (emcc exit $rc)"
    grep -iE "error|fatal|undefined reference|cannot find" "$OUT_DIR/build.log" | tail -15
    exit 1
fi

echo "[FM Engine] Wasm build complete."
echo "  $OUT_DIR/fm_engine.js  ($(wc -c < "$OUT_DIR/fm_engine.js") bytes, self-contained: JS glue + Wasm embedded as base64)"
