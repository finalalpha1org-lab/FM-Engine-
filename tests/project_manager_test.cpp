// FM Engine — PC & Web ProjectManager + Starter Template & WorldEnvironment Tests
#include "editor/ProjectManager.h"
#include "editor/WebEditor.h"
#include "shared/Json.h"

#include <cstdio>
#include <filesystem>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s (line %d)\n", m, __LINE__); } } while (0)

static void testProjectManagerCrudAndPersistence() {
    fm::ProjectManager pm;
    auto templates = fm::ProjectManager::builtInTemplates();
    CHECK(templates.size() == 4, "4 starter templates exist");
    CHECK(fm::ProjectManager::findTemplate("starter_3d") != nullptr, "starter_3d lookup");
    CHECK(fm::ProjectManager::findTemplate("platformer_2d") != nullptr, "platformer_2d lookup");
    CHECK(fm::ProjectManager::findTemplate("ui_showcase") != nullptr, "ui_showcase lookup");
    CHECK(fm::ProjectManager::findTemplate("missing") == nullptr, "unknown template returns null");

    fm::ProjectEntry a, b;
    CHECK(pm.createProject("Alpha 3D", "starter_3d", "", "three", "jolt", &a), "create Alpha 3D");
    CHECK(pm.createProject("Beta 2D", "platformer_2d", "", "babylon", "rapier", &b), "create Beta 2D");
    CHECK(pm.count() == 2, "two projects registered");
    CHECK(!pm.createProject("   ", "empty_3d"), "reject blank project name");

    CHECK(pm.toggleStar(b.id), "star Beta 2D");
    CHECK(pm.find(b.id)->starred, "Beta 2D marked starred");
    CHECK(pm.setBackends(b.id, "fm-rhi", "fm-ref"), "update backends");
    CHECK(pm.setSizeBytes(b.id, 4096), "update project size");
    CHECK(pm.renameProject(a.id, "Alpha Action"), "rename Alpha 3D");
    CHECK(pm.find(a.id)->name == "Alpha Action", "renamed stored");
    CHECK(pm.openProject(a.id, a.lastOpenedEpoch + 5000), "open bumps lastOpenedEpoch");

    fm::ProjectEntry dup;
    CHECK(pm.duplicateProject(a.id, "", &dup), "duplicate project");
    CHECK(dup.name == "Alpha Action Copy" && !dup.starred && pm.count() == 3, "duplicated project properties");

    auto starred = pm.query("", "starred", "recent");
    CHECK(starred.size() == 1 && starred[0].id == b.id, "filter starred works");

    auto only2d = pm.query("", "2d", "name");
    CHECK(only2d.size() == 1 && only2d[0].id == b.id, "filter 2d works");

    auto search = pm.query("copy", "all", "name");
    CHECK(search.size() == 1 && search[0].id == dup.id, "search filter works");

    // OS temp directory: "/tmp" does not exist on Windows.
    const std::string tmpPath = (std::filesystem::temp_directory_path() / "fm_pm_registry_test.json").string();
    CHECK(pm.saveRegistry(tmpPath), "save registry JSON");
    fm::ProjectManager loaded;
    CHECK(loaded.loadRegistry(tmpPath), "load registry JSON");
    CHECK(loaded.count() == 3, "registry round-trip keeps count");
    const auto* got = loaded.find(b.id);
    CHECK(got && got->starred && got->sizeBytes == 4096, "round-trip keeps fields");
    std::remove(tmpPath.c_str());

    CHECK(pm.deleteProject(dup.id) && pm.count() == 2, "delete project removes entry");
}

static void testWebEditorHostTemplatesAndWorldEnvironment() {
    fm::web::WebEditorHost host;

    std::string tplRes = host.executeCommand("project.templates", "{}");
    fm::JsonValue tplJson;
    CHECK(fm::parseJson(tplRes, tplJson) && tplJson.find("ok")->asBool(), "project.templates command ok");
    CHECK(tplJson.find("templates")->asArray().size() == 4, "project.templates returns 4 entries");

    std::string newRes = host.executeCommand("project.new_template",
        R"({"name":"Sunset Stage","templateId":"starter_3d"})");
    fm::JsonValue newJson;
    CHECK(fm::parseJson(newRes, newJson) && newJson.find("ok")->asBool(), "starter_3d creation ok");

    fm::JsonValue snap;
    CHECK(fm::parseJson(host.snapshot(), snap), "snapshot parses");
    CHECK(snap.find("mode")->asString() == "3d", "starter_3d sets 3d mode");

    std::uint64_t envId = 0;
    for (const auto& n : snap.find("nodes")->asArray()) {
        if (n.find("type")->asString() == "WorldEnvironment") {
            envId = static_cast<std::uint64_t>(n.find("id")->asNumber());
        }
    }
    CHECK(envId > 0, "starter_3d contains WorldEnvironment node");

    host.executeCommand("node.select", std::string(R"({"id":)") + std::to_string(envId) + "}");
    host.executeCommand("node.set_property",
        std::string(R"({"id":)") + std::to_string(envId) + R"(,"key":"skyPreset","value":"sunset"})");
    host.executeCommand("node.set_property",
        std::string(R"({"id":)") + std::to_string(envId) + R"(,"key":"bloomIntensity","value":0.75})");

    fm::JsonValue snap2;
    CHECK(fm::parseJson(host.snapshot(), snap2), "updated snapshot parses");
    const fm::JsonValue* insp = snap2.find("inspector");
    CHECK(insp && insp->find("skyPreset")->asString() == "sunset", "WorldEnvironment skyPreset updated");
    CHECK(insp && insp->find("bloomIntensity")->asNumber() > 0.7, "WorldEnvironment bloomIntensity updated");

    host.executeCommand("project.new_template", R"({"name":"2D Jump","templateId":"platformer_2d"})");
    fm::JsonValue snap2d;
    CHECK(fm::parseJson(host.snapshot(), snap2d) && snap2d.find("mode")->asString() == "2d", "platformer_2d sets 2d mode");

    host.executeCommand("project.new_template", R"({"name":"Menu UI","templateId":"ui_showcase"})");
    fm::JsonValue snapUi;
    CHECK(fm::parseJson(host.snapshot(), snapUi) && snapUi.find("mode")->asString() == "2d", "ui_showcase sets 2d mode");
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // keep output if a check crashes
    testProjectManagerCrudAndPersistence();
    testWebEditorHostTemplatesAndWorldEnvironment();
    std::printf("project_manager_test: %d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
