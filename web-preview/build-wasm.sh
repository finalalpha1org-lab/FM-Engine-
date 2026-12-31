#!/usr/bin/env bash
# ============================================================================
# FM Engine — Web Editor Wasm build
# ----------------------------------------------------------------------------
# Compiles the C++ web editor (web_main.cpp -> engine/editor/WebEditor.h and
# the engine headers it pulls in) into ONE standalone WebAssembly module:
#
#   web-preview/wasm/fm_editor.wasm   (WASI reactor: exports memory,
#                                      _initialize and the fm_* C ABI)
#   web-preview/wasm/fm_engine.js     (single-file artifact: the same module
#                                      base64-embedded + sha256 + ABI version;
#                                      this is what the page loads/deploys)
#
# web-preview/js/wasm.js instantiates it with WebAssembly.instantiate and a
# minimal WASI import object — no generated JS glue. Both toolchains below
# produce the same export names (export_name attributes in web_main.cpp).
# The export list and ABI version come from web-preview/js/abi.js (the same
# list the page's loader guard checks); any mismatch fails the build.
#
# Toolchain selection (FM_WASM_TOOLCHAIN=zig|emcc, default: zig if found):
#   zig  >= 0.14   pip install ziglang==0.14.1   (python -m ziglang)
#   emcc (emsdk)   eval "$(emsdk env)"
#
# Physics: FM_ENABLE_JOLT=1 (default) compiles Jolt Physics (third_party/Jolt,
# MIT) into the module as the "jolt" backend, the default for new projects.
# FM_ENABLE_JOLT=0 builds without it (projects can then only use "fm").
# Jolt runs single-threaded on the Web (JobSystemSingleThreaded), so
# JobSystemThreadPool.cpp, the GPU compute back ends and the debug renderer
# are not compiled. Jolt objects are cached in wasm/obj/jolt/ between builds.
#
# Usage: [FM_ENABLE_JOLT=0|1] web-preview/build-wasm.sh [--debug]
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
    "$REPO_ROOT/engine/scripting/ClassDB.cpp"
    "$REPO_ROOT/engine/scripting/ScriptServer.cpp"
    "$REPO_ROOT/engine/animation/AnimationClip.cpp"
    "$REPO_ROOT/engine/audio/AudioMixer.cpp"
)
# Subsystem guards: the AudioMixer export group is WebAudio-only.
DEFINES=(-DFM_WEBAUDIO=1)
FM_ENABLE_JOLT="${FM_ENABLE_JOLT:-1}"
JOLT_SOURCES=()
case "$FM_ENABLE_JOLT" in
    1)
        DEFINES+=(-DFM_ENABLE_JOLT=1)
        SOURCES+=("$REPO_ROOT/engine/physics/Backends/JoltPhysicsBackend.cpp")
        mapfile -t JOLT_SOURCES < <(cd "$REPO_ROOT/third_party" && find Jolt -name '*.cpp' \
            ! -path 'Jolt/Compute/DX12/*' ! -path 'Jolt/Compute/VK/*' ! -path 'Jolt/Compute/MTL/*' \
            ! -path 'Jolt/Renderer/*' ! -name 'JobSystemThreadPool.cpp' | sort)
        [ "${#JOLT_SOURCES[@]}" -gt 0 ] || { echo "::error::FM_ENABLE_JOLT=1 but third_party/Jolt has no sources" >&2; exit 1; }
        ;;
    0) ;;
    *) echo "::error::FM_ENABLE_JOLT must be 0 or 1 (got '$FM_ENABLE_JOLT')" >&2; exit 1 ;;
esac
INCLUDES=()
for d in . engine engine/core engine/ecs engine/physics engine/audio engine/platform engine/rendering \
         engine/animation engine/editor engine/debug engine/media engine/asset engine/scripting \
         engine/rhi shared third_party; do
    INCLUDES+=("-I" "$REPO_ROOT/$d")
done
# Single-threaded WASI: std::mutex & friends become no-ops (see the header).
COMPAT=(-include "$SCRIPT_DIR/wasi/fm_wasi_compat.h")
# Jolt (and the FM file that includes Jolt headers) also needs a std::thread::id
# stand-in; see the header.
JOLT_COMPAT=(-include "$SCRIPT_DIR/wasi/fm_wasi_jolt_compat.h")
# Every export the browser needs, parsed from js/abi.js (BEGIN/END EXPORTS);
# the build fails if one is missing or the ABI versions disagree.
ABI_JS="$SCRIPT_DIR/js/abi.js"
mapfile -t EXPORTS < <(sed -n '/BEGIN EXPORTS/,/END EXPORTS/p' "$ABI_JS" | grep -oE "'fm_[a-z0-9_]+'" | tr -d "'")
[ "${#EXPORTS[@]}" -gt 0 ] || { echo "::error::no exports parsed from $ABI_JS" >&2; exit 1; }
ABI_JS_VERSION="$(grep -oE 'version: [0-9]+' "$ABI_JS" | head -1 | grep -oE '[0-9]+')"
ABI_CPP_VERSION="$(grep -oE '^#define FM_ENGINE_ABI_VERSION [0-9]+' "$REPO_ROOT/web_main.cpp" | grep -oE '[0-9]+$')"
if [ "$ABI_JS_VERSION" != "$ABI_CPP_VERSION" ]; then
    echo "::error::ABI version mismatch: js/abi.js=$ABI_JS_VERSION web_main.cpp=$ABI_CPP_VERSION" >&2
    exit 1
fi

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
echo "[FM Engine] Building the web editor with $TOOLCHAIN ($OPT, FM_ENABLE_JOLT=$FM_ENABLE_JOLT) -> $OUT"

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
        inc=("${COMPAT[@]}")
        case "$src" in */JoltPhysicsBackend.cpp) inc=("${JOLT_COMPAT[@]}");; esac
        # shellcheck disable=SC2086
        $ZIGCMD c++ -target wasm32-wasi -std=c++20 $OPT "${inc[@]}" "${DEFINES[@]}" "${INCLUDES[@]}" \
            -c "$src" -o "$obj" >>"$LOG" 2>&1 || fail "compiling $(basename "$src")"
        OBJS+=("$obj")
    done
    if [ "${#JOLT_SOURCES[@]}" -gt 0 ]; then
        # Third-party code: compiled once and reused while the sources, the shim
        # and the flags are unchanged. JPH_DEBUG / JPH_ENABLE_ASSERTS stay unset
        # here and in JoltPhysicsBackend.cpp (they are part of JPH_VERSION_ID,
        # which RegisterTypes() verifies). NDEBUG does not affect them.
        JOLT_DIR="$OBJ_DIR/jolt"
        JFLAGS="-target wasm32-wasi -std=c++17 $OPT -DNDEBUG -fno-strict-aliasing -w"
        mkdir -p "$JOLT_DIR"
        stamp="$ZVER $JFLAGS $(cksum < "$SCRIPT_DIR/wasi/fm_wasi_jolt_compat.h") $(cksum < "$SCRIPT_DIR/wasi/fm_wasi_compat.h")"
        if [ "$(cat "$JOLT_DIR/flags" 2>/dev/null)" != "$stamp" ]; then rm -f "$JOLT_DIR"/*.o; echo "$stamp" > "$JOLT_DIR/flags"; fi
        built=0
        for rel in "${JOLT_SOURCES[@]}"; do
            src="$REPO_ROOT/third_party/$rel"
            obj="$JOLT_DIR/$(echo "${rel%.cpp}" | tr / _).o"
            if [ ! -f "$obj" ] || [ "$src" -nt "$obj" ]; then
                # shellcheck disable=SC2086
                $ZIGCMD c++ $JFLAGS "${JOLT_COMPAT[@]}" -I "$REPO_ROOT/third_party" -c "$src" -o "$obj" >>"$LOG" 2>&1 \
                    || fail "compiling third_party/$rel"
                built=$((built + 1))
            fi
            OBJS+=("$obj")
        done
        echo "  c++ Jolt Physics: ${#JOLT_SOURCES[@]} files ($built rebuilt)"
    fi
    echo "  link fm_editor.wasm"
    # shellcheck disable=SC2086
    $ZIGCMD c++ -target wasm32-wasi -mexec-model=reactor $OPT $STRIP "${OBJS[@]}" -o "$OUT" >>"$LOG" 2>&1 || fail "linking"
elif [ "$TOOLCHAIN" = emcc ]; then
    command -v emcc >/dev/null 2>&1 || fail "emcc not found (eval \"\$(emsdk env)\")"
    EXP_LIST="$(printf '"_%s",' "${EXPORTS[@]}")"
    JOLT_ABS=()
    for rel in "${JOLT_SOURCES[@]}"; do JOLT_ABS+=("$REPO_ROOT/third_party/$rel"); done
    # shellcheck disable=SC2086
    emcc "${SOURCES[@]}" ${JOLT_ABS[@]+"${JOLT_ABS[@]}"} "${COMPAT[@]}" "${DEFINES[@]}" "${INCLUDES[@]}" -std=c++20 $OPT $STRIP \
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
const extra = [...have].filter((n) => !need.includes(n) && n !== "_initialize");
console.log("  exports OK (" + need.length + " required incl. memory, " + have.size + " total" +
            (extra.length ? "; not in abi.js: " + extra.join(", ") : "") + ")");
console.log("  imports: " + imports.join(", "));
' "$OUT" "${EXPORTS[@]}" || fail "export check"
fi

# Single-file artifact: the module embedded as base64 in one JS file that
# also carries its ABI version, byte length and sha256 (checked by the
# loader). The payload line is plain JSON so the loader parses it without
# eval; the file is still valid JS (<script src> sets globalThis.FM_ENGINE_MODULE).
SINGLE="$OUT_DIR/fm_engine.js"
WASM_SHA="$(sha256sum "$OUT" | cut -d' ' -f1)"
WASM_LEN="$(wc -c < "$OUT")"
{
    echo "// FM Engine — single-file WebAssembly module (generated by web-preview/build-wasm.sh; do not edit)"
    echo "// toolchain: $TOOLCHAIN $OPT; abi: $ABI_CPP_VERSION; exports: ${#EXPORTS[@]}"
    printf 'globalThis.FM_ENGINE_MODULE = {"format":"fm-single-file-1","abi":%s,"toolchain":"%s","bytes":%s,"sha256":"%s","wasm":"' \
        "$ABI_CPP_VERSION" "$TOOLCHAIN" "$WASM_LEN" "$WASM_SHA"
    base64 -w0 "$OUT"
    echo '"};'
} > "$SINGLE"

echo "[FM Engine] Done: $OUT ($WASM_LEN bytes, sha256 $WASM_SHA)"
echo "[FM Engine] Single file: $SINGLE ($(wc -c < "$SINGLE") bytes, abi $ABI_CPP_VERSION, ${#EXPORTS[@]} exports)"
echo "  Serve:  cd web-preview && python3 -m http.server 8080 --bind 0.0.0.0"
