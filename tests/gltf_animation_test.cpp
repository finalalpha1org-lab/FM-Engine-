// ============================================================================
// FM Engine — glTF Animation Loading Test (Step 26j)
// ----------------------------------------------------------------------------
// Tests glTF animation parsing and conversion to FM Engine AnimationClips.
// Builds in-memory glTF JSON with animations, loads it, and verifies
// the parsed structures and converted AnimationClips.
// ============================================================================

#include "asset/GLTFLoader.h"
#include "animation/AnimationClip.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

// Builds a glTF JSON with 2 nodes, 1 mesh, and 1 animation with
// translation + rotation channels. The binary buffer contains:
//   - Positions (2 vertices, VEC3 float32)
//   - Time values (3 keyframes, SCALAR float32): 0.0, 1.0, 2.0
//   - Translation outputs (3 keyframes, VEC3 float32): (0,0,0), (1,0,0), (2,0,0)
//   - Rotation outputs (3 keyframes, VEC4 float32): identity, 90deg Y, 180deg Y
static std::string buildGLTFWithAnimation() {
    // Build binary buffer data.
    // Positions: 2 verts * 3 floats = 6 floats
    // Times: 3 floats
    // Translations: 3 verts * 3 floats = 9 floats
    // Rotations: 3 keyframes * 4 floats = 12 floats
    // Total: 6 + 3 + 9 + 12 = 30 floats = 120 bytes

    std::vector<float> positions = {
        0.0f, 0.0f, 0.0f,
        1.0f, 0.0f, 0.0f,
    };
    std::vector<float> times = {0.0f, 1.0f, 2.0f};
    std::vector<float> translations = {
        0.0f, 0.0f, 0.0f,
        1.0f, 0.0f, 0.0f,
        2.0f, 0.0f, 0.0f,
    };
    // Identity, 90deg Y, 180deg Y quaternions
    float rad90 = 3.14159265f * 0.5f;   // 90 degrees = π/2
    float rad180 = 3.14159265f;          // 180 degrees = π
    std::vector<float> rotations = {
        0.0f, 0.0f, 0.0f, 1.0f,
        0.0f, std::sin(rad90 / 2.0f), 0.0f, std::cos(rad90 / 2.0f),
        0.0f, std::sin(rad180 / 2.0f), 0.0f, std::cos(rad180 / 2.0f),
    };

    std::vector<float> allData;
    allData.insert(allData.end(), positions.begin(), positions.end());
    allData.insert(allData.end(), times.begin(), times.end());
    allData.insert(allData.end(), translations.begin(), translations.end());
    allData.insert(allData.end(), rotations.begin(), rotations.end());

    // Build JSON.
    // BufferViews:
    //   [0] positions: byteOffset 0, count 2, VEC3
    //   [1] times: byteOffset 24, count 3, SCALAR
    //   [2] translations: byteOffset 36, count 3, VEC3
    //   [3] rotations: byteOffset 60, count 3, VEC4
    // Accessors:
    //   [0] positions: bufferView 0, count 2, type VEC3, componentType 5126
    //   [1] times: bufferView 1, count 3, type SCALAR, componentType 5126
    //   [2] translations: bufferView 2, count 3, type VEC3, componentType 5126
    //   [3] rotations: bufferView 3, count 3, type VEC4, componentType 5126

    std::string json;
    json += "{\n";
    json += "  \"asset\": {\"version\": \"2.0\"},\n";
    json += "  \"buffers\": [{\"byteLength\": ";
    json += std::to_string(allData.size() * 4);
    json += "}],\n";

    json += "  \"bufferViews\": [\n";
    json += "    {\"buffer\": 0, \"byteOffset\": 0, \"byteLength\": 24},\n";   // positions
    json += "    {\"buffer\": 0, \"byteOffset\": 24, \"byteLength\": 12},\n";  // times
    json += "    {\"buffer\": 0, \"byteOffset\": 36, \"byteLength\": 36},\n";  // translations
    json += "    {\"buffer\": 0, \"byteOffset\": 72, \"byteLength\": 48}\n";   // rotations
    json += "  ],\n";

    json += "  \"accessors\": [\n";
    json += "    {\"bufferView\": 0, \"count\": 2, \"type\": \"VEC3\", \"componentType\": 5126},\n";
    json += "    {\"bufferView\": 1, \"count\": 3, \"type\": \"SCALAR\", \"componentType\": 5126},\n";
    json += "    {\"bufferView\": 2, \"count\": 3, \"type\": \"VEC3\", \"componentType\": 5126},\n";
    json += "    {\"bufferView\": 3, \"count\": 3, \"type\": \"VEC4\", \"componentType\": 5126}\n";
    json += "  ],\n";

    json += "  \"meshes\": [{\n";
    json += "    \"name\": \"TestMesh\",\n";
    json += "    \"primitives\": [{\n";
    json += "      \"attributes\": {\"POSITION\": 0},\n";
    json += "      \"indices\": [0, 1]\n";
    json += "    }]\n";
    json += "  }],\n";

    json += "  \"nodes\": [\n";
    json += "    {\"name\": \"Bone0\", \"mesh\": 0},\n";
    json += "    {\"name\": \"Bone1\"}\n";
    json += "  ],\n";

    json += "  \"animations\": [{\n";
    json += "    \"name\": \"TestAnim\",\n";
    json += "    \"samplers\": [\n";
    json += "      {\"input\": 1, \"output\": 2, \"interpolation\": \"LINEAR\"},\n";
    json += "      {\"input\": 1, \"output\": 3, \"interpolation\": \"LINEAR\"}\n";
    json += "    ],\n";
    json += "    \"channels\": [\n";
    json += "      {\"sampler\": 0, \"target\": {\"node\": 0, \"path\": \"translation\"}},\n";
    json += "      {\"sampler\": 1, \"target\": {\"node\": 0, \"path\": \"rotation\"}}\n";
    json += "    ]\n";
    json += "  }]\n";

    json += "}\n";

    // Build the buffer data as base64.
    std::vector<std::uint8_t> binData(allData.size() * 4);
    for (std::size_t i = 0; i < allData.size(); ++i) {
        float f = allData[i];
        std::memcpy(&binData[i * 4], &f, 4);
    }

    // Simple base64 encoder.
    static const char b64[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string b64str;
    for (std::size_t i = 0; i < binData.size(); i += 3) {
        std::uint32_t v = (static_cast<std::uint32_t>(binData[i]) << 16) |
                          ((i + 1 < binData.size() ? binData[i + 1] : 0) << 8) |
                          ((i + 2 < binData.size() ? binData[i + 2] : 0));
        b64str += b64[(v >> 18) & 63];
        b64str += b64[(v >> 12) & 63];
        b64str += (i + 1 < binData.size()) ? b64[(v >> 6) & 63] : '=';
        b64str += (i + 2 < binData.size()) ? b64[v & 63] : '=';
    }

    // Inject the base64 data URI into the buffer.
    std::string dataUri = "data:application/octet-stream;base64," + b64str;
    std::string result = json;
    std::string search = "{\"byteLength\":";
    std::size_t pos = result.find(search);
    if (pos != std::string::npos) {
        std::size_t end = result.find('}', pos);
        result.replace(pos, end - pos + 1, "{\"uri\":\"" + dataUri + "\",\"byteLength\":" + std::to_string(binData.size()) + "}");
    }

    return result;
}

int main() {
    std::printf("=== glTF Animation Loading 26j ===\n");

    // ---- Build and load glTF with animation ----
    SECTION("Load glTF with Animation");

    std::string gltfJson = buildGLTFWithAnimation();
    std::vector<std::uint8_t> data(gltfJson.begin(), gltfJson.end());

    fm::GLTFModel model;
    bool loaded = fm::GLTFLoader::loadMemory(
        data.data(), data.size(), "", model);

    CHECK(loaded, "glTF loaded successfully");
    CHECK(model.meshes.size() == 1, "Model has 1 mesh");
    CHECK(model.nodes.size() == 2, "Model has 2 nodes");

    // ---- Animation structure parsing ----
    SECTION("Animation Structure Parsing");

    CHECK(model.animations.size() == 1, "Model has 1 animation");
    if (!model.animations.empty()) {
        const auto& anim = model.animations[0];
        CHECK(anim.name == "TestAnim", "Animation name is 'TestAnim'");
        CHECK(anim.samplers.size() == 2, "Animation has 2 samplers");
        CHECK(anim.channels.size() == 2, "Animation has 2 channels");

        if (anim.samplers.size() == 2) {
            CHECK(anim.samplers[0].inputAccessor == 1, "Sampler 0 input accessor is 1");
            CHECK(anim.samplers[0].outputAccessor == 2, "Sampler 0 output accessor is 2");
            CHECK(anim.samplers[0].interpolation == "LINEAR", "Sampler 0 interpolation is LINEAR");
            CHECK(anim.samplers[1].inputAccessor == 1, "Sampler 1 input accessor is 1");
            CHECK(anim.samplers[1].outputAccessor == 3, "Sampler 1 output accessor is 3");
        }

        if (anim.channels.size() == 2) {
            CHECK(anim.channels[0].samplerIndex == 0, "Channel 0 sampler index is 0");
            CHECK(anim.channels[0].targetNode == 0, "Channel 0 target node is 0");
            CHECK(anim.channels[0].targetPath == "translation", "Channel 0 path is translation");
            CHECK(anim.channels[1].samplerIndex == 1, "Channel 1 sampler index is 1");
            CHECK(anim.channels[1].targetNode == 0, "Channel 1 target node is 0");
            CHECK(anim.channels[1].targetPath == "rotation", "Channel 1 path is rotation");
        }
    }

    // ---- AnimationClip conversion ----
    SECTION("AnimationClip Conversion");

    CHECK(model.animationClips.size() == 1, "Model has 1 converted AnimationClip");
    if (!model.animationClips.empty()) {
        const auto& clip = model.animationClips[0];
        CHECK(clip.name == "TestAnim", "Clip name is 'TestAnim'");
        CHECK(clip.tracks.size() == 2, "Clip has 2 tracks");

        if (clip.tracks.size() == 2) {
            // Track 0: translation
            CHECK(clip.tracks[0].boneIndex == 0, "Track 0 bone index is 0");
            CHECK(clip.tracks[0].keyframes.size() == 3, "Track 0 has 3 keyframes");

            if (clip.tracks[0].keyframes.size() == 3) {
                CHECK(std::abs(clip.tracks[0].keyframes[0].time - 0.0f) < 0.001f,
                      "KF 0 time is 0.0");
                CHECK(std::abs(clip.tracks[0].keyframes[0].position.x - 0.0f) < 0.001f,
                      "KF 0 position.x is 0.0");
                CHECK(std::abs(clip.tracks[0].keyframes[0].position.y - 0.0f) < 0.001f,
                      "KF 0 position.y is 0.0");
                CHECK(std::abs(clip.tracks[0].keyframes[0].position.z - 0.0f) < 0.001f,
                      "KF 0 position.z is 0.0");

                CHECK(std::abs(clip.tracks[0].keyframes[1].time - 1.0f) < 0.001f,
                      "KF 1 time is 1.0");
                CHECK(std::abs(clip.tracks[0].keyframes[1].position.x - 1.0f) < 0.001f,
                      "KF 1 position.x is 1.0");

                CHECK(std::abs(clip.tracks[0].keyframes[2].time - 2.0f) < 0.001f,
                      "KF 2 time is 2.0");
                CHECK(std::abs(clip.tracks[0].keyframes[2].position.x - 2.0f) < 0.001f,
                      "KF 2 position.x is 2.0");
            }

            // Track 1: rotation
            CHECK(clip.tracks[1].boneIndex == 0, "Track 1 bone index is 0");
            CHECK(clip.tracks[1].keyframes.size() == 3, "Track 1 has 3 keyframes");

            if (clip.tracks[1].keyframes.size() == 3) {
                // KF 0: identity rotation
                CHECK(std::abs(clip.tracks[1].keyframes[0].rotation.w - 1.0f) < 0.001f,
                      "KF 0 rotation.w is 1.0 (identity)");
                CHECK(std::abs(clip.tracks[1].keyframes[0].rotation.x) < 0.001f,
                      "KF 0 rotation.x is 0.0");

                // KF 2: 180deg Y rotation → w ≈ 0
                CHECK(std::abs(clip.tracks[1].keyframes[2].rotation.w) < 0.001f,
                      "KF 2 rotation.w is ~0 (180deg)");
            }
        }

        // Duration
        CHECK(clip.effectiveDuration() > 1.9f, "Clip duration is ~2.0");
        CHECK(clip.duration > 1.9f, "Clip computed duration is ~2.0");
    }

    // ---- convertAnimation public API ----
    SECTION("convertAnimation Public API");

    fm::AnimationClip clip = fm::GLTFLoader::convertAnimation(model, 0);
    CHECK(clip.name == "TestAnim", "convertAnimation returns clip with correct name");
    CHECK(clip.tracks.size() == 2, "convertAnimation returns clip with 2 tracks");

    // Invalid index
    fm::AnimationClip emptyClip = fm::GLTFLoader::convertAnimation(model, 99);
    CHECK(emptyClip.name.empty(), "convertAnimation with invalid index returns empty clip");

    // ---- glTF without animations ----
    SECTION("glTF without Animations");

    std::string noAnimJson =
        "{\"asset\":{\"version\":\"2.0\"},\"meshes\":[],\"nodes\":[{\"name\":\"Root\"}]}";
    std::vector<std::uint8_t> noAnimData(noAnimJson.begin(), noAnimJson.end());
    fm::GLTFModel noAnimModel;
    bool loaded2 = fm::GLTFLoader::loadMemory(
        noAnimData.data(), noAnimData.size(), "", noAnimModel);
    CHECK(loaded2, "glTF without animations loaded");
    CHECK(noAnimModel.animations.empty(), "No animations in model");
    CHECK(noAnimModel.animationClips.empty(), "No animation clips in model");

    // ---- Summary ----
    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
