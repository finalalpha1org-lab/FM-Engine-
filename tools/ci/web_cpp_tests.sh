#!/usr/bin/env bash
# FM Engine — C++ tests for every module linked into the web runtime
# (web_main.cpp -> fm_editor.wasm). Each test is compiled with ASan/UBSan
# against exactly the translation units build-wasm.sh links, so a test that
# passes here exercises the same code the browser editor runs.
#
#   tools/ci/web_cpp_tests.sh            # all tests below, 2 parallel builds
#   tools/ci/web_cpp_tests.sh studio_test json_test
#
# Prints one RESULT line per test and a summary; exits 1 on any failure.
set -uo pipefail
cd "$(dirname "$0")/../.."

INCS="-I . -I engine -I engine/core -I engine/ecs -I engine/physics -I engine/audio
      -I engine/platform -I engine/rendering -I engine/animation -I engine/editor
      -I engine/debug -I engine/media -I engine/asset -I engine/scripting -I engine/rhi
      -I shared -I third_party"
# Same sources as web-preview/build-wasm.sh (minus web_main.cpp itself).
WEB_SOURCES="engine/rendering/PrimitiveMeshes.cpp engine/rhi/null/NullBackend.cpp
      engine/rhi/BackendFactory.cpp engine/scripting/ClassDB.cpp engine/scripting/ScriptServer.cpp
      engine/animation/AnimationClip.cpp engine/audio/AudioMixer.cpp"
FLAGS="-std=c++20 -O0 -g -fsanitize=address,undefined -fno-omit-frame-pointer -pthread -w"
OUT="${FM_TEST_OUT:-/tmp/fm-web-cpp-tests}"
mkdir -p "$OUT/obj" "$OUT/bin" "$OUT/log"

TESTS=("$@")
if [ ${#TESTS[@]} -eq 0 ]; then
    TESTS=(web_editor_test web_flow_test layered_material_test json_test
           studio_test studio_selection_test studio_actions_test studio_viewport_test
           classdb_test script_server_test
           animation_test gltf_animation_test audio_mixer_test
           rhi_backend_switch_test rhi_mesh_upload_test)
fi

# Compile the shared runtime objects once.
OBJS=""
for src in $WEB_SOURCES; do
    obj="$OUT/obj/$(echo "$src" | tr '/' '_').o"
    if ! g++ $FLAGS $INCS -c "$src" -o "$obj" 2>"$obj.log"; then
        echo "::error::runtime source failed to compile: $src"; cat "$obj.log"; exit 1
    fi
    OBJS="$OBJS $obj"
done
export FLAGS INCS OUT OBJS

one() {
    local t=$1 start rc
    start=$(date +%s)
    if ! g++ $FLAGS $INCS "tests/$t.cpp" $OBJS -o "$OUT/bin/$t" >"$OUT/log/$t.build" 2>&1; then
        echo "RESULT $t BUILD_FAIL"; sed 's/^/    /' "$OUT/log/$t.build" | grep -m20 -E 'error|undefined'; return
    fi
    ASAN_OPTIONS=detect_leaks=0 timeout 300 "$OUT/bin/$t" >"$OUT/log/$t.out" 2>&1; rc=$?
    local summary
    summary=$(grep -iE 'passed|failed|all .*ok|checks' "$OUT/log/$t.out" | tail -1 | cut -c1-100)
    if [ $rc -eq 0 ]; then
        echo "RESULT $t PASS ($(( $(date +%s) - start ))s) $summary"
    else
        echo "RESULT $t FAIL rc=$rc $summary"
        grep -m20 -E 'FAIL|ERROR|runtime error|AddressSanitizer' "$OUT/log/$t.out" | sed 's/^/    /'
    fi
}
export -f one

printf '%s\n' "${TESTS[@]}" | xargs -P "${FM_TEST_JOBS:-2}" -I{} bash -c 'one {}' | tee "$OUT/results.txt"

pass=$(grep -c ' PASS ' "$OUT/results.txt")
total=${#TESTS[@]}
echo "== web runtime C++ tests: $pass/$total passed"
[ "$pass" -eq "$total" ] || { grep -vE ' PASS ' "$OUT/results.txt" | grep '^RESULT' | sed 's/^/::error::/'; exit 1; }
