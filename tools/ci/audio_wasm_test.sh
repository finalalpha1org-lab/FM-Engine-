#!/usr/bin/env bash
# FM Engine: builds audio_gltf_port_test for wasm32-wasi and runs it. The test covers
# AudioDecoder (WAV/AIFF, plus MP3, Ogg Vorbis and FLAC through engine/audio/AudioCodecs.cpp).
# It uses the same zig toolchain and WASI shims as web-preview/build-wasm.sh.
#
# Runs:
#   1. Node/V8 with JS WASI imports (tools/ci/run_wasi.mjs), like the browser loader.
#      This is the default fuzz budget plus a longer fuzz run.
#   2. wasmtime (tools/ci/run_wasmtime.py), an independent engine. Used if the Python
#      package is installed; required when FM_REQUIRE_WASMTIME=1.
#
#   tools/ci/audio_wasm_test.sh      # needs zig >= 0.14 (pip install ziglang==0.14.1) and node >= 20
#   FM_WASM_FUZZ_ITERS=40000 tools/ci/audio_wasm_test.sh
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT="${FM_TEST_OUT:-/tmp/fm-audio-wasm}"
LONG_ITERS="${FM_WASM_FUZZ_ITERS:-20000}"
mkdir -p "$OUT"
if command -v zig >/dev/null 2>&1; then ZIG=(zig); else ZIG=(python3 -m ziglang); fi
WASM="$OUT/audio_gltf_port_test.wasm"
echo "== zig $("${ZIG[@]}" version): building $WASM"
rm -f "$WASM"
if ! "${ZIG[@]}" c++ -target wasm32-wasi -std=c++20 -O2 \
        -include web-preview/wasi/fm_wasi_compat.h \
        -I . -I engine -I engine/audio -I shared \
        tests/audio_gltf_port_test.cpp engine/audio/AudioCodecs.cpp web-preview/wasi/fm_wasi_runtime.cpp \
        -o "$WASM" > "$OUT/build.log" 2>&1; then
    cat "$OUT/build.log"
    python3 tools/ci/annotate_log.py "$OUT/build.log" "audio_gltf_port_test wasm32-wasi build" || true
    exit 1
fi
echo "== built: $(wc -c < "$WASM") bytes"

run() {  # run <label> <log> <command...>
    local label="$1" log="$2"; shift 2
    echo "== $label"
    set +e
    "$@" > "$log" 2>&1
    local rc=$?
    set -e
    grep -E "^  (decoded|MP3|Ogg|FLAC|rejected|codec|output cap|input cap|maxChannels|[0-9]+ mutated)|Results" "$log" || true
    if [ "$rc" -ne 0 ] || ! grep -q -- "--- Results: [0-9]* passed, 0 failed ---" "$log"; then
        cat "$log"
        python3 tools/ci/annotate_log.py "$log" "audio_gltf_port_test wasm32-wasi ($label)" || true
        echo "::error::audio_gltf_port_test wasm32-wasi failed ($label), exit code $rc"
        exit 1
    fi
}

run "node $(node --version) (JS WASI)" "$OUT/node.log" node tools/ci/run_wasi.mjs "$WASM"
FM_FUZZ_ITERS="$LONG_ITERS" FM_FUZZ_SEED=20270102 \
    run "node, fuzz $LONG_ITERS iterations, seed 20270102" "$OUT/node-fuzz.log" node tools/ci/run_wasi.mjs "$WASM"

if python3 -c "import wasmtime" 2>/dev/null; then
    run "wasmtime $(python3 -c 'import importlib.metadata as m; print(m.version("wasmtime"))')" \
        "$OUT/wasmtime.log" python3 tools/ci/run_wasmtime.py "$WASM"
elif [ "${FM_REQUIRE_WASMTIME:-0}" = 1 ]; then
    echo "::error::wasmtime is required (FM_REQUIRE_WASMTIME=1) but the Python package is not installed"
    exit 1
else
    echo "== wasmtime: not installed, skipped (pip install wasmtime)"
fi
echo "== audio wasm32-wasi: OK"
