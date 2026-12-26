#include "editor/EnvironmentState.h"

#include <cmath>
#include <iostream>
#include <string>

static int g_pass = 0;
static int g_fail = 0;

static void check(bool ok, const char* msg) {
    if (ok) {
        ++g_pass;
    } else {
        ++g_fail;
        std::cerr << "FAIL: " << msg << "\n";
    }
}

int main() {
    using namespace fm;

    WorldEnvironmentSettings env;
    check(env.skyPreset == "studio", "default preset is studio");
    check(env.giBounces == 3, "default GI bounces is 3");

    env.applyPreset("sunset");
    check(env.skyPreset == "sunset", "preset changed to sunset");
    check(env.sunElevation < 10.0f, "sunset sun elevation low");
    check(env.bloomIntensity > 0.35f, "sunset bloom lifted");

    Vec3 dir = env.sunDirection();
    float len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    check(std::abs(len - 1.0f) < 1e-4f, "sun direction is unit length");

    Vec3 euler = env.directionalLightEulerDeg();
    check(euler.x < 0.0f, "directional light pitches downward toward ground");

    env.giMode = "voxel_gi";
    env.giBounces = 4;
    env.giIntensity = 1.25f;
    GIKernelSummary gi = env.evaluateGI();
    check(gi.baked, "GI evaluate marks baked");
    check(gi.bounces == 4, "GI summary preserves bounce count");
    check(gi.totalIndirectEnergy > 0.0f, "GI indirect bounce energy positive");

    env.giMode = "disabled";
    GIKernelSummary giOff = env.evaluateGI();
    check(!giOff.baked && giOff.totalIndirectEnergy == 0.0f, "disabled GI gives 0 energy");

    env.giMode = "path_tracing";
    env.ptSamplesPerPixel = 16;
    env.ptDenoiser = true;
    auto ptCfg = env.toPathTracingConfig();
    check(ptCfg.samplesPerPixel == 16 && ptCfg.maxBounces == 4 && ptCfg.enableDenoising, "path tracing config synced");

    std::string json = env.toJson();
    JsonValue parsed;
    check(parseJson(json, parsed), "environment JSON parses");
    WorldEnvironmentSettings restored;
    check(WorldEnvironmentSettings::fromValue(parsed, restored), "environment JSON restores");
    check(restored.skyPreset == "sunset", "restored skyPreset");
    check(restored.ptSamplesPerPixel == 16, "restored ptSamplesPerPixel");
    check(restored.giBounces == 4, "restored giBounces");

    std::cout << "environment_state_test: " << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail ? 1 : 0;
}
