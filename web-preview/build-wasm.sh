#!/usr/bin/env bash
# ============================================================================
# FM Engine — Web Editor Wasm build
# ----------------------------------------------------------------------------
# Compiles the C++ web editor (web_main.cpp -> engine/editor/WebEditor.h and
# the engine headers it pulls in) into ONE standalone WebAssembly module:
#
#   web-preview/wasm/fm_editor.wasm   (WASI reactor: exports memory,
#                                      _initialize and the fm_* C ABI)
#
# web-preview/js/wasm.js loads it directly with WebAssembly.instantiate and a
# minimal WASI import object — no generated JS glue. Both toolchains below
# produce the same export names (export_name attributes in web_main.cpp).
#
# Toolchain selection (FM_WASM_TOOLCHAIN=zig|emcc, default: zig if found):
#   zig  >= 0.14   pip install ziglang==0.14.1   (python -m ziglang)
#   emcc (emsdk)   eval "$(emsdk env)"
#
# Usage: web-preview/build-wasm.sh [--debug]
# ============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
OUT_DIR="$SCRIPT_DIR/wasm"
OUT="$OUT_DIR/fm_editor.wasm"
OPT="-O2"
STRIP="-s"            # release: drop DWARF + name sections (~18 MB)
[ "${1:-}" = "--debug" ] && { OPT="-O0 -g"; STRIP=""; }

# Translation units (everything else is header-only).
SOURCES=(
    "$REPO_ROOT/web_main.cpp"
    "$REPO_ROOT/engine/rendering/PrimitiveMeshes.cpp"
    "$REPO_ROOT/engine/rhi/null/NullBackend.cpp"
    "$REPO_ROOT/engine/rhi/BackendFactory.cpp"
)
INCLUDES=()
for d in . engine engine/core engine/ecs engine/physics engine/audio engine/platform engine/rendering \
         engine/animation engine/editor engine/debug engine/media engine/asset engine/scripting \
         engine/rhi shared third_party; do
    INCLUDES+=("-I" "$REPO_ROOT/$d")
done
# Single-threaded WASI: std::mutex & friends become no-ops (see the header).
COMPAT=(-include "$SCRIPT_DIR/wasi/fm_wasi_compat.h")
# Every export the browser needs; the build fails if one is missing.
EXPORTS=(
    fm_alloc fm_free fm_out_ptr fm_out_len
    fm_editor_version fm_editor_state_version fm_editor_playing
    fm_editor_command fm_editor_snapshot fm_editor_palette fm_editor_drain_log
    fm_editor_project_new fm_editor_project_export fm_editor_project_import
    fm_editor_scene_export fm_editor_scene_import
    fm_editor_tick fm_editor_pointer fm_editor_wheel fm_editor_key
    fm_editor_render fm_editor_camera_ptr fm_editor_draw_ptr fm_editor_draw_count
    fm_editor_line_ptr fm_editor_line_count fm_editor_overlay_ptr fm_editor_overlay_count
    fm_editor_layout fm_editor_mesh_count fm_editor_mesh_name fm_editor_mesh_vertices
    fm_editor_mesh_vertex_count fm_editor_mesh_indices fm_editor_mesh_index_count
    fm_engine_init fm_engine_tick fm_engine_shutdown fm_engine_set_rotation fm_engine_set_zoom
    fm_engine_set_camera fm_engine_get_view_matrix fm_engine_get_proj_matrix fm_engine_get_entity_matrix
    fm_engine_get_entity_count fm_engine_get_entity_position fm_engine_set_entity_position
    fm_engine_get_stats fm_engine_set_fps fm_engine_get_engine_version fm_engine_is_initialized
    fm_engine_webgpu_available
)

find_zig() {
    if [ -n "${ZIG:-}" ]; then echo "$ZIG"; return 0; fi
    if command -v zig >/dev/null 2>&1; then echo zig; return 0; fi
    if python3 -c 'import ziglang' >/dev/null 2>&1; then echo "python3 -m ziglang"; return 0; fi
    return 1
}

TOOLCHAIN="${FM_WASM_TOOLCHAIN:-}"
if [ -z "$TOOLCHAIN" ]; then
    if find_zig >/dev/null; then TOOLCHAIN=zig
    elif command -v emcc >/dev/null 2>&1; then TOOLCHAIN=emcc
    else
        echo "::error::No Wasm toolchain found. Install zig (pip install ziglang==0.14.1) or activate emsdk." >&2
        exit 1
    fi
fi

mkdir -p "$OUT_DIR"
LOG="$OUT_DIR/build.log"
: > "$LOG"
echo "[FM Engine] Building the web editor with $TOOLCHAIN ($OPT) -> $OUT"

fail() {
    echo "::error::Wasm build failed: $1" >&2
    grep -iE "error|undefined|fatal" "$LOG" | head -20 >&2 || true
    exit 1
}

if [ "$TOOLCHAIN" = zig ]; then
    ZIGCMD="$(find_zig)" || fail "zig not found"
    # shellcheck disable=SC2086
    ZVER="$($ZIGCMD version)"
    case "$ZVER" in 0.1[0-3].*|0.[0-9].*) fail "zig $ZVER is too old (wasm32-wasi C++ needs >= 0.14)";; esac
    OBJ_DIR="$OUT_DIR/obj"
    mkdir -p "$OBJ_DIR"
    OBJS=()
    for src in "${SOURCES[@]}" "$SCRIPT_DIR/wasi/fm_wasi_runtime.cpp"; do
        obj="$OBJ_DIR/$(basename "${src%.cpp}").o"
        echo "  c++ $(basename "$src")"
        # shellcheck disable=SC2086
        $ZIGCMD c++ -target wasm32-wasi -std=c++17 $OPT "${COMPAT[@]}" "${INCLUDES[@]}" \
            -c "$src" -o "$obj" >>"$LOG" 2>&1 || fail "compiling $(basename "$src")"
        OBJS+=("$obj")
    done
    echo "  link fm_editor.wasm"
    # shellcheck disable=SC2086
    $ZIGCMD c++ -target wasm32-wasi -mexec-model=reactor $OPT $STRIP "${OBJS[@]}" -o "$OUT" >>"$LOG" 2>&1 || fail "linking"
elif [ "$TOOLCHAIN" = emcc ]; then
    command -v emcc >/dev/null 2>&1 || fail "emcc not found (eval \"\$(emsdk env)\")"
    EXP_LIST="$(printf '"_%s",' "${EXPORTS[@]}")"
    emcc "${SOURCES[@]}" "${COMPAT[@]}" "${INCLUDES[@]}" -std=c++17 $OPT $STRIP \
        -sSTANDALONE_WASM=1 --no-entry -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=33554432 \
        -sEXPORTED_FUNCTIONS="[${EXP_LIST%,}]" -sERROR_ON_UNDEFINED_SYMBOLS=1 \
        -o "$OUT" >>"$LOG" 2>&1 || fail "emcc"
else
    fail "unknown FM_WASM_TOOLCHAIN '$TOOLCHAIN' (use zig or emcc)"
fi

[ -s "$OUT" ] || fail "no output produced"

# Verify the export surface with node when available (CI has it).
if command -v node >/dev/null 2>&1; then
    node -e '
const fs = require("fs");
const m = new WebAssembly.Module(fs.readFileSync(process.argv[1]));
const have = new Set(WebAssembly.Module.exports(m).map((e) => e.name));
const need = ["memory", ...process.argv.slice(2)];
const missing = need.filter((n) => !have.has(n));
if (missing.length) { console.error("missing exports: " + missing.join(", ")); process.exit(1); }
const imports = WebAssembly.Module.imports(m).map((i) => i.module + "." + i.name);
console.log("  exports OK (" + need.length + "), imports: " + imports.join(", "));
' "$OUT" "${EXPORTS[@]}" || fail "export check"
fi

echo "[FM Engine] Done: $OUT ($(wc -c < "$OUT") bytes)"
echo "  Serve:  cd web-preview && python3 -m http.server 8080 --bind 0.0.0.0"
