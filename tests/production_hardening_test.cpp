// FM Engine — Step 24: Production Hardening test.
// Covers: Profiler frame timing, scope hierarchy, hot-spot detection, FPS,
// CVar types (int/float/bool/string), metadata, serialization, CVarDashboard.

#include <core/EngineLoop.h>
#include <cstdio>
#include <string>
#include <vector>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

int main() {
    using namespace fm;

    // =====================================================================
    // 1. Profiler — frame timing and scope timing
    // =====================================================================
    Profiler prof;

    prof.beginFrame();
    prof.beginScope("physics");
    volatile double x = 0;
    for (int i = 0; i < 100000; ++i) x += i * 0.5;
    prof.endScope();

    prof.beginScope("render");
    for (int i = 0; i < 50000; ++i) x += i * 0.3;
    prof.endScope();

    prof.beginScope("ui");
    for (int i = 0; i < 10000; ++i) x += i * 0.1;
    prof.endScope();
    prof.endFrame();

    CHECK(prof.frameTime() > 0.0, "profiler: frame time recorded");
    CHECK(prof.scopeTime("physics") > 0.0, "profiler: physics scope time");
    CHECK(prof.scopeTime("render") > 0.0, "profiler: render scope time");
    CHECK(prof.scopeTime("ui") > 0.0, "profiler: ui scope time");

    auto allTimes = prof.allScopeTimes();
    CHECK(allTimes.size() == 3, "profiler: all scope times count");
    CHECK(allTimes.find("physics") != allTimes.end(), "profiler: physics in all times");

    // =====================================================================
    // 2. Profiler — top scopes (hot-spot detection)
    // =====================================================================
    auto top = prof.topScopes(2);
    CHECK(top.size() == 2, "profiler: top 2 scopes returned");
    CHECK(top[0].first == "physics", "profiler: physics is hottest");

    // =====================================================================
    // 3. Profiler — nested scopes
    // =====================================================================
    Profiler prof2;
    prof2.beginFrame();
    prof2.beginScope("frame");
    prof2.beginScope("physics");
    prof2.beginScope("collision");
    prof2.endScope();
    prof2.endScope();
    prof2.endScope();
    prof2.endFrame();

    auto nested = prof2.allScopeTimes();
    CHECK(nested.find("frame") != nested.end(), "profiler: nested frame scope");
    CHECK(nested.find("physics") != nested.end(), "profiler: nested physics scope");
    CHECK(nested.find("collision") != nested.end(), "profiler: nested collision scope");

    // =====================================================================
    // 4. Profiler — FPS and average frame time
    // =====================================================================
    Profiler prof3;
    for (int i = 0; i < 5; ++i) {
        prof3.beginFrame();
        prof3.beginScope("work");
        for (int j = 0; j < 10000; ++j) { volatile double y = j * 0.1; }
        prof3.endScope();
        prof3.endFrame();
    }
    CHECK(prof3.frameCount() == 5, "profiler: frame count tracked");
    CHECK(prof3.averageFrameTime() > 0.0, "profiler: average frame time");
    CHECK(prof3.fps() > 0.0, "profiler: fps computed");

    // =====================================================================
    // 5. Profiler — reset
    // =====================================================================
    prof3.reset();
    CHECK(prof3.frameCount() == 0, "profiler: reset clears history");
    CHECK(prof3.allScopeTimes().empty(), "profiler: reset clears scopes");

    // =====================================================================
    // 6. CVar — typed registration and access
    // =====================================================================
    CVarRegistry& reg = CVarRegistry::instance();
    reg.clear();

    reg.registerInt("max_entities", 1000, "Maximum entities in scene");
    reg.registerFloat("gravity", 9.81, "Gravity acceleration");
    reg.registerBool("show_debug", true, "Show debug overlay");
    reg.registerString("player_name", "Hero", "Player display name");

    CHECK(reg.get("max_entities") != nullptr, "cvar: int registered");
    CHECK(reg.get("gravity") != nullptr, "cvar: float registered");
    CHECK(reg.get("show_debug") != nullptr, "cvar: bool registered");
    CHECK(reg.get("player_name") != nullptr, "cvar: string registered");

    // =====================================================================
    // 7. CVar — typed get/set
    // =====================================================================
    CHECK(reg.getValue("max_entities") == 1000.0, "cvar: int get");
    reg.set("max_entities", 2000.0);
    CHECK(reg.getValue("max_entities") == 2000.0, "cvar: int set");

    CHECK(reg.getValue("gravity") == 9.81, "cvar: float get");
    reg.set("gravity", 3.71);
    CHECK(reg.getValue("gravity") == 3.71, "cvar: float set");

    CHECK(reg.getBool("show_debug") == true, "cvar: bool get true");
    reg.set("show_debug", 0.0);
    CHECK(reg.getBool("show_debug") == false, "cvar: bool set false");

    CHECK(reg.getString("player_name") == "Hero", "cvar: string get");
    reg.setString("player_name", "Warrior");
    CHECK(reg.getString("player_name") == "Warrior", "cvar: string set");

    // =====================================================================
    // 8. CVar — descriptions and hidden
    // =====================================================================
    const CVar* cvar = reg.get("max_entities");
    CHECK(cvar && cvar->description() == "Maximum entities in scene", "cvar: description stored");
    CHECK(cvar && cvar->type() == CVarType::Int, "cvar: type stored");

    reg.registerFloat("internal_temp", 0.0, "hidden var", true);
    auto visible = reg.allCVars(false);
    CHECK(visible.size() == 4, "cvar: hidden excluded from visible list");
    auto all = reg.allCVars(true);
    CHECK(all.size() == 5, "cvar: hidden included in all list");

    // =====================================================================
    // 9. CVar — serialization (export/import)
    // =====================================================================
    auto config = reg.exportConfig();
    CHECK(config.size() == 5, "cvar: export config size");
    CHECK(config["max_entities"] == "2000", "cvar: export int value");
    CHECK(config["gravity"] == std::to_string(3.71), "cvar: export float value");
    CHECK(config["show_debug"] == "false", "cvar: export bool value");
    CHECK(config["player_name"] == "Warrior", "cvar: export string value");

    // Clear and re-import
    reg.clear();
    reg.registerInt("max_entities", 0, "");
    reg.registerFloat("gravity", 0.0, "");
    reg.registerBool("show_debug", false, "");
    reg.registerString("player_name", "", "");
    reg.registerFloat("internal_temp", 0.0, "", true);

    int imported = reg.importConfig(config);
    CHECK(imported == 5, "cvar: import config count");
    CHECK(reg.getValue("max_entities") == 2000.0, "cvar: import int restored");
    CHECK(reg.getValue("gravity") == 3.71, "cvar: import float restored");
    CHECK(reg.getBool("show_debug") == false, "cvar: import bool restored");
    CHECK(reg.getString("player_name") == "Warrior", "cvar: import string restored");

    // =====================================================================
    // 10. CVar — nonexistent CVar access
    // =====================================================================
    CHECK(reg.get("nonexistent") == nullptr, "cvar: nonexistent returns nullptr");
    CHECK(reg.getValue("nonexistent", 42.0) == 42.0, "cvar: fallback value");
    CHECK(reg.set("nonexistent", 1.0) == false, "cvar: set nonexistent returns false");

    // =====================================================================
    // 11. CVarDashboard — snapshot and table
    // =====================================================================
    CVarDashboard dashboard(&reg);
    auto snap = dashboard.snapshot();
    CHECK(snap.size() == 4, "dashboard: snapshot excludes hidden");

    bool foundMax = false;
    for (const auto& s : snap) {
        if (s.name == "max_entities") {
            foundMax = true;
            CHECK(s.valueStr == "2000", "dashboard: snapshot value correct");
        }
    }
    CHECK(foundMax, "dashboard: snapshot contains max_entities");

    std::string table = dashboard.formatTable();
    CHECK(table.find("CVar Dashboard") != std::string::npos, "dashboard: table header");
    CHECK(table.find("max_entities") != std::string::npos, "dashboard: table contains cvar");
    CHECK(table.find("Warrior") != std::string::npos, "dashboard: table contains string value");

    // =====================================================================
    // 12. EngineLoop — auto-profiling integration
    // =====================================================================
    EngineLoop loop;
    loop.setAutoProfile(true);
    loop.setProfileFixedSteps(true);
    loop.start();

    loop.setFixedUpdateCallback([](double dt) {
        (void)dt;
    });

    for (int i = 0; i < 10; ++i) {
        loop.tick();
    }

    loop.stop();
    CHECK(loop.getFrameCount() == 10, "engineloop: frame count");

    auto& profiler = loop.getProfiler();
    CHECK(profiler.frameTime() > 0.0, "engineloop: profiler frame time");
    CHECK(profiler.frameCount() > 0, "engineloop: profiler frame count");

    // =====================================================================
    // 13. EngineLoop — profiler scope access
    // =====================================================================
    EngineLoop loop2;
    loop2.setAutoProfile(true);
    loop2.start();
    loop2.setFixedUpdateCallback([](double dt) {
        (void)dt;
    });
    loop2.tick();
    loop2.stop();

    auto scopes = loop2.getProfiler().allScopeTimes();
    CHECK(scopes.find("FixedSteps") != scopes.end(), "engineloop: FixedSteps scope recorded");

    // =====================================================================
    // 14. EngineLoop — profiler disabled
    // =====================================================================
    EngineLoop loop3;
    loop3.setAutoProfile(false);
    loop3.start();
    loop3.tick();
    loop3.stop();
    CHECK(loop3.getProfiler().frameTime() == 0.0, "engineloop: profiler disabled = no frame time");

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
