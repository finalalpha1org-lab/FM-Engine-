// FM Engine test: Godot-style Engine singleton + EngineLoop time scale /
// physics knobs (mirrors Godot's engine.cpp, MIT licensed).
//
// Covers: time scale system, physics ticks/steps/jitter, max fps, audio
// latency, frames-drawn/server-sync, frame delay, version/author/donor/
// copyright/license info, architecture name, GPU flags, print toggles,
// singleton registry, and the write-movie / shader-cache paths.
#include <core/Engine.h>
#include <core/EngineLoop.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

// ---------------------------------------------------------------------------
// EngineLoop — time scale + physics knobs
// ---------------------------------------------------------------------------
static void testEngineLoopTiming() {
    fm::EngineLoop loop;

    // Defaults.
    CHECK(loop.getPhysicsTicksPerSecond() == 60, "default ips is 60");
    CHECK(loop.getUserPhysicsTicksPerSecond() == 60, "default user ips is 60");
    CHECK(loop.getMaxPhysicsStepsPerFrame() == 5, "default max steps is 5");
    CHECK(loop.getUserMaxPhysicsStepsPerFrame() == 5, "default user max steps is 5");
    CHECK(loop.getPhysicsJitterFix() == 0.0, "default jitter fix is 0");
    CHECK(loop.getTimeScale() == 1.0, "default time scale is 1");
    CHECK(loop.getUserTimeScale() == 1.0, "default user time scale is 1");
    CHECK(loop.getEffectiveTimeScale() == 1.0, "default effective scale is 1");
    CHECK(!loop.isFreezeTimeScale(), "default not frozen");

    // Physics ticks per second also updates the fixed step size (1 / ips).
    loop.setPhysicsTicksPerSecond(120);
    CHECK(loop.getPhysicsTicksPerSecond() == 120, "ips set to 120");
    CHECK(std::fabs(loop.getFixedStep() - 1.0 / 120.0) < 1e-9,
          "fixed step follows 1/ips");

    // Invalid ips is ignored.
    loop.setPhysicsTicksPerSecond(0);
    CHECK(loop.getPhysicsTicksPerSecond() == 120, "invalid ips ignored");

    // User time scale drives user ips + user step cap + effective scale.
    loop.setUserTimeScale(2.0);
    CHECK(loop.getUserTimeScale() == 2.0, "user time scale set");
    CHECK(loop.getUserPhysicsTicksPerSecond() == 240, "user ips scales with user time scale");
    CHECK(loop.getUserMaxPhysicsStepsPerFrame() == 10, "user step cap scales");
    CHECK(loop.getEffectiveTimeScale() == 2.0, "effective scale = user * game");

    // Game time scale.
    loop.setTimeScale(0.5);
    CHECK(loop.getTimeScale() == 0.5, "time scale getter");
    CHECK(loop.getEffectiveTimeScale() == 1.0, "effective = 2 * 0.5");

    // Freeze forces time scale to 0 but keeps the unfrozen value.
    loop.setFreezeTimeScale(true);
    CHECK(loop.getTimeScale() == 0.0, "frozen time scale is 0");
    CHECK(loop.getEffectiveTimeScale() == 0.0, "frozen effective is 0");
    CHECK(loop.getUnfrozenTimeScale() == 1.0, "unfrozen keeps product");
    loop.setFreezeTimeScale(false);

    // Jitter fix clamps negatives to 0.
    loop.setPhysicsJitterFix(0.005);
    CHECK(loop.getPhysicsJitterFix() == 0.005, "jitter fix set");
    loop.setPhysicsJitterFix(-1.0);
    CHECK(loop.getPhysicsJitterFix() == 0.0, "negative jitter fix clamped");

    // Invalid max steps is ignored; valid updates user cap too.
    loop.setMaxPhysicsStepsPerFrame(0);
    CHECK(loop.getMaxPhysicsStepsPerFrame() == 5, "invalid max steps ignored");
    loop.setMaxPhysicsStepsPerFrame(8);
    CHECK(loop.getMaxPhysicsStepsPerFrame() == 8, "max steps set to 8");
    CHECK(loop.getUserMaxPhysicsStepsPerFrame() == 16, "user cap = max * user scale");

    // ---- Behavioral: steps run from real elapsed time ----
    // (a) Normal: a ~30 ms tick should run at least one fixed step.
    {
        fm::EngineLoop l2;
        int steps = 0;
        l2.setFixedUpdateCallback([&steps](double) { steps++; });
        l2.start();
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        l2.tick();
        CHECK(steps >= 1, "tick runs fixed steps from elapsed time");
        l2.stop();
    }

    // (b) Jitter fix: a remainder below the threshold is discarded.
    {
        fm::EngineLoop l2;
        int steps = 0;
        l2.setFixedUpdateCallback([&steps](double) { steps++; });
        l2.setPhysicsJitterFix(0.5); // 500 ms threshold > 30 ms tick
        l2.start();
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        l2.tick();
        CHECK(steps == 0, "sub-threshold remainder discarded by jitter fix");
        l2.stop();
    }

    // (c) Step cap: accumulated time beyond the cap is deferred.
    {
        fm::EngineLoop l2;
        int steps = 0;
        l2.setFixedUpdateCallback([&steps](double) { steps++; });
        l2.setMaxFrameTime(1.0); // no clamp interference
        l2.setMaxPhysicsStepsPerFrame(5);
        l2.setPhysicsJitterFix(0.0);
        l2.start();
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        l2.tick();
        CHECK(steps == 5, "per-frame step cap enforced");
        l2.stop();
    }
}

// ---------------------------------------------------------------------------
// Engine — singleton + engine-level API
// ---------------------------------------------------------------------------
static void testEngineSingleton() {
    fm::Engine* before = fm::Engine::getSingleton();
    {
        fm::Engine eng;
        CHECK(fm::Engine::getSingleton() == &eng, "ctor registers singleton");

        // ---- Max fps ----
        eng.setMaxFps(144);
        CHECK(eng.getMaxFps() == 144, "max fps set");
        eng.setMaxFps(0);
        CHECK(eng.getMaxFps() == 0, "max fps 0");
        eng.setMaxFps(-5);
        CHECK(eng.getMaxFps() == 0, "negative max fps clamped to 0");

        // ---- Audio output latency ----
        eng.setAudioOutputLatency(0);
        CHECK(eng.getAudioOutputLatency() == 1, "latency clamped to >= 1");
        eng.setAudioOutputLatency(25);
        CHECK(eng.getAudioOutputLatency() == 25, "latency set");

        // ---- Frames drawn + server sync warning ----
        for (int i = 0; i < 5; i++) {
            eng.incrementFramesDrawn();
        }
        CHECK(eng.getFramesDrawn() == 5, "frames drawn counted");
        bool warned = false;
        for (int i = 0; i < 6; i++) {
            eng.incrementFramesDrawn();
            warned = eng.notifyFrameServerSynced();
        }
        CHECK(warned, "server sync warning after > 4 unsynced frames");

        // ---- Frame delay ----
        eng.setFrameDelay(50);
        CHECK(eng.getFrameDelay() == 50, "frame delay set");

        // ---- Version info ----
        fm::JSONValue v = eng.getVersionInfo();
        const fm::JSONValue* major = v.find("major");
        CHECK(major != nullptr && major->is_number() && major->as_int() == FM_VERSION_MAJOR,
              "version info has major");
        const fm::JSONValue* s = v.find("string");
        CHECK(s != nullptr && s->as_string().find("1.") != std::string::npos,
              "version string built");
        CHECK(v.dump().find("\"major\"") != std::string::npos, "version info serializes");

        // ---- Author / donor / copyright info ----
        fm::JSONValue authors = eng.getAuthorInfo();
        const fm::JSONValue* devs = authors.find("developers");
        CHECK(devs != nullptr && devs->is_array() && devs->as_array().empty(),
              "author developers array present (empty)");
        fm::JSONValue donors = eng.getDonorInfo();
        CHECK(donors.find("patrons") != nullptr, "donor patrons key present");
        fm::JSONValue copyright = eng.getCopyrightInfo();
        CHECK(copyright.is_array() && copyright.size() == 0, "copyright table empty");

        // ---- License info ----
        fm::JSONValue licenses = eng.getLicenseInfo();
        CHECK(licenses.find("MIT") != nullptr, "MIT license listed");
        CHECK(eng.getLicenseText().find("MIT") != std::string::npos, "license text returned");

        // ---- Architecture ----
        std::string arch = eng.getArchitectureName();
        CHECK(!arch.empty(), "architecture name non-empty");

        // ---- GPU flags ----
        CHECK(!eng.isAbortOnGpuErrorsEnabled(), "abort_on_gpu_errors default off");
        eng.setAbortOnGpuErrors(true);
        CHECK(eng.isAbortOnGpuErrorsEnabled(), "abort_on_gpu_errors toggle");
        CHECK(eng.getGpuIndex() == 0, "gpu index default 0");
        eng.setGpuIndex(2);
        CHECK(eng.getGpuIndex() == 2, "gpu index set");
        eng.setValidationLayers(true);
        CHECK(eng.isValidationLayersEnabled(), "validation layers toggle");
        eng.setGenerateSpirvDebugInfo(true);
        CHECK(eng.isGenerateSpirvDebugInfoEnabled(), "spirv debug toggle");
        eng.setExtraGpuMemoryTracking(true);
        CHECK(eng.isExtraGpuMemoryTrackingEnabled(), "extra gpu memory tracking toggle");

        // ---- Print toggles ----
        eng.setPrintToStdout(false);
        CHECK(!eng.isPrintingToStdout(), "print to stdout off");
        eng.setPrintToStdout(true);
        CHECK(eng.isPrintingToStdout(), "print to stdout on");
        eng.setPrintErrorMessages(false);
        CHECK(!eng.isPrintingErrorMessages(), "print errors off");
        eng.setPrintErrorMessages(true);
        CHECK(eng.isPrintingErrorMessages(), "print errors on");
        // printHeader is a no-op while disabled; exercise both paths.
        eng.setPrintHeaderEnabled(false);
        eng.printHeader("should not print");
        eng.printHeaderRich("should not print");
        eng.setPrintHeaderEnabled(true);
        eng.printHeader("FM Engine header");
        eng.printHeaderRich("FM Engine rich header");

        // ---- Singleton registry ----
        int marker = 0;
        fm::Engine::Singleton s1("test_singleton", &marker, "TestClass");
        eng.addSingleton(s1);
        CHECK(eng.hasSingleton("test_singleton"), "singleton added");
        CHECK(eng.getSingletonObject("test_singleton") == &marker, "singleton retrieved");
        CHECK(!eng.isSingletonUserCreated("test_singleton"), "not user-created");
        CHECK(!eng.isSingletonEditorOnly("test_singleton"), "not editor-only");

        fm::Engine::Singleton s2("user_singleton", &marker, "UserClass");
        s2.user_created = true;
        eng.addSingleton(s2);
        CHECK(eng.isSingletonUserCreated("user_singleton"), "user-created flag");

        std::vector<fm::Engine::Singleton> all;
        eng.getSingletons(all);
        bool found = false;
        for (const auto& s : all) {
            if (s.name == "test_singleton") found = true;
        }
        CHECK(found, "getSingletons lists registered singleton");

        // Duplicate registration keeps the first entry.
        int other = 0;
        fm::Engine::Singleton dup("test_singleton", &other, "Dup");
        eng.addSingleton(dup);
        CHECK(eng.getSingletonObject("test_singleton") == &marker, "duplicate ignored");

        // Missing singleton returns nullptr.
        CHECK(eng.getSingletonObject("missing") == nullptr, "missing singleton -> nullptr");

        eng.removeSingleton("test_singleton");
        CHECK(!eng.hasSingleton("test_singleton"), "singleton removed");
        CHECK(eng.getSingletonObject("test_singleton") == nullptr, "removed -> nullptr");

        // ---- Paths ----
        eng.setWriteMoviePath("/tmp/movie.webm");
        CHECK(eng.getWriteMoviePath() == "/tmp/movie.webm", "write movie path");
        eng.setShaderCachePath("/tmp/shader_cache");
        CHECK(eng.getShaderCachePath() == "/tmp/shader_cache", "shader cache path");

        // ---- Editor ----
        eng.setEmbeddedInEditor(true);
        CHECK(eng.isEmbeddedInEditor(), "embedded in editor");
        CHECK(eng.isEditorHint(), "editor hint follows embedded");
        eng.setEmbeddedInEditor(false);
        CHECK(!eng.isEditorHint(), "editor hint cleared");
    }
    CHECK(fm::Engine::getSingleton() == before, "dtor clears singleton");
}

int main() {
    testEngineLoopTiming();
    testEngineSingleton();
    std::printf("\nEngine test: %d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
