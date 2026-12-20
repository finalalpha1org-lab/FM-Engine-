// ============================================================================
// FM Engine — Hot-Reload System Test (Step 24a)
// ----------------------------------------------------------------------------
// Tests FileWatcher (file watching, poll for changes), HotReloadManager
// (callback registration, extension callbacks, auto-reload of assets/scripts),
// and ReloadableAsset/ReloadableScript interfaces.
// ============================================================================

#include "core/HotReload.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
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

// Create a temp file with given content.
static std::string makeTempFile(const std::string& name, const std::string& content) {
    std::string path = "/tmp/fm_hotreload_" + name;
    std::ofstream f(path);
    f << content;
    f.close();
    return path;
}

// Overwrite a file with new content (to trigger modification).
static void overwriteFile(const std::string& path, const std::string& content) {
    std::ofstream f(path);
    f << content;
    f.close();
}

// ---- Test asset ----
class TestAsset : public fm::ReloadableAsset {
public:
    explicit TestAsset(std::string path) : path_(std::move(path)) {
        reload();
    }
    std::string sourcePath() const override { return path_; }
    bool reload() override {
        std::ifstream f(path_);
        if (!f) return false;
        content_ = std::string(std::istreambuf_iterator<char>(f),
                               std::istreambuf_iterator<char>());
        valid_ = true;
        // Simulate a load time.
        lastLoad_ = static_cast<std::int64_t>(content_.size());
        return true;
    }
    bool isValid() const override { return valid_; }
    std::int64_t lastLoadTime() const override { return lastLoad_; }
    const std::string& content() const { return content_; }

private:
    std::string path_;
    std::string content_;
    bool valid_ = false;
    std::int64_t lastLoad_ = 0;
};

// ---- Test script ----
class TestScript : public fm::ReloadableScript {
public:
    explicit TestScript(std::string path) : path_(std::move(path)) {
        reload();
    }
    std::string sourcePath() const override { return path_; }
    bool reload() override {
        std::ifstream f(path_);
        if (!f) return false;
        content_ = std::string(std::istreambuf_iterator<char>(f),
                               std::istreambuf_iterator<char>());
        valid_ = true;
        compileCount_++;
        lastCompile_ = static_cast<std::int64_t>(content_.size());
        return true;
    }
    bool isValid() const override { return valid_; }
    std::int64_t lastCompileTime() const override { return lastCompile_; }
    const std::string& content() const { return content_; }
    int compileCount() const { return compileCount_; }

private:
    std::string path_;
    std::string content_;
    bool valid_ = false;
    std::int64_t lastCompile_ = 0;
    int compileCount_ = 0;
};

int main() {
    std::printf("=== Hot-Reload 24a ===\n");

    // ---- FileWatcher ----
    SECTION("FileWatcher");

    std::string f1 = makeTempFile("fw_test1.txt", "hello");
    std::string f2 = makeTempFile("fw_test2.txt", "world");

    fm::FileWatcher watcher;
    CHECK(watcher.watch(f1), "Watcher watches existing file 1");
    CHECK(watcher.watch(f2), "Watcher watches existing file 2");
    CHECK(watcher.watchCount() == 2, "Watcher watch count is 2");

    auto files = watcher.watchedFiles();
    CHECK(files.size() == 2, "Watcher returns 2 watched files");

    // No changes yet.
    auto changed = watcher.poll();
    CHECK(changed.empty(), "No changes detected on first poll");

    // Modify file 1.
    overwriteFile(f1, "modified content");
    changed = watcher.poll();
    CHECK(changed.size() == 1, "One file changed after modification");
    CHECK(changed[0] == f1, "Changed file is f1");

    // No more changes.
    changed = watcher.poll();
    CHECK(changed.empty(), "No changes on second poll after modification");

    // Modify file 2.
    overwriteFile(f2, "new content here");
    changed = watcher.poll();
    CHECK(changed.size() == 1, "One file changed (f2 modified)");
    CHECK(changed[0] == f2, "Changed file is f2");

    // Unwatch a file.
    watcher.unwatch(f1);
    CHECK(watcher.watchCount() == 1, "Watch count is 1 after unwatch");

    // Modify unwatched file — should not be reported.
    overwriteFile(f1, "should not be detected");
    changed = watcher.poll();
    CHECK(changed.empty(), "Unwatched file changes not detected");

    // Watch a nonexistent file.
    std::string f3 = "/tmp/fm_hotreload_fw_nonexistent.txt";
    std::remove(f3.c_str());
    CHECK(!watcher.watch(f3), "Watching nonexistent file returns false");

    // Create the file and watch it.
    makeTempFile("fw_nonexistent.txt", "created");
    CHECK(watcher.watch(f3), "Watching newly created file returns true");

    // Clear all.
    watcher.clear();
    CHECK(watcher.watchCount() == 0, "Watch count is 0 after clear");

    // Clean up.
    std::remove(f1.c_str());
    std::remove(f2.c_str());
    std::remove(f3.c_str());

    // ---- HotReloadManager: path callbacks ----
    SECTION("HotReloadManager: Path Callbacks");

    std::string cb1 = makeTempFile("hr_cb1.txt", "initial content here");
    std::string cb2 = makeTempFile("hr_cb2.txt", "initial data");

    fm::HotReloadManager mgr;
    int cb1Count = 0;
    int cb2Count = 0;
    std::string lastPath;
    fm::ReloadEvent lastEvent;

    mgr.registerCallback(cb1, [&](const std::string& path, fm::ReloadEvent ev) {
        cb1Count++;
        lastPath = path;
        lastEvent = ev;
    });
    mgr.registerCallback(cb2, [&](const std::string& path, fm::ReloadEvent ev) {
        cb2Count++;
    });

    CHECK(mgr.watchCount() == 2, "Manager watches 2 files");
    CHECK(mgr.callbackCount() == 2, "Manager has 2 callbacks");

    // No changes.
    CHECK(mgr.poll() == 0, "No changes on first poll");

    // Modify cb1.
    overwriteFile(cb1, "updated content much longer");
    CHECK(mgr.poll() == 1, "One change detected");
    CHECK(cb1Count == 1, "Callback 1 fired once");
    CHECK(cb2Count == 0, "Callback 2 did not fire");
    CHECK(lastPath == cb1, "Callback received correct path");
    CHECK(lastEvent == fm::ReloadEvent::Modified, "Callback received Modified event");

    // Modify cb2.
    overwriteFile(cb2, "updated too");
    CHECK(mgr.poll() == 1, "One change detected (cb2)");
    CHECK(cb2Count == 1, "Callback 2 fired once");

    // ---- Extension callbacks ----
    SECTION("HotReloadManager: Extension Callbacks");

    std::string script1 = makeTempFile("hr_script1.script", "print(1)");
    std::string script2 = makeTempFile("hr_script2.script", "print(2)");

    int extCount = 0;
    mgr.registerExtensionCallback(".script", [&](const std::string& path,
                                                 fm::ReloadEvent) {
        extCount++;
    });

    // Both scripts are already watched? No — extension callbacks don't
    // auto-watch. Need to watch them separately.
    mgr.watch(script1);
    mgr.watch(script2);

    CHECK(mgr.watchCount() == 4, "Manager watches 4 files total");

    // No changes yet.
    CHECK(mgr.poll() == 0, "No changes for extension callbacks yet");

    // Modify script1.
    overwriteFile(script1, "print(100)");
    mgr.poll();
    CHECK(extCount == 1, "Extension callback fired for .script file");

    // Modify script2.
    overwriteFile(script2, "print(200)");
    mgr.poll();
    CHECK(extCount == 2, "Extension callback fired for second .script file");

    // ---- Auto-reload assets ----
    SECTION("HotReloadManager: Auto-Reload Assets");

    std::string assetPath = makeTempFile("hr_asset.json", "{\"value\": 1}");
    TestAsset asset(assetPath);
    CHECK(asset.isValid(), "Asset loaded initially");
    CHECK(asset.content() == "{\"value\": 1}", "Asset content is correct");

    mgr.registerAsset(&asset);
    CHECK(mgr.assetCount() == 1, "Manager has 1 registered asset");
    CHECK(mgr.watchCount() == 5, "Manager watches 5 files");

    // No changes.
    CHECK(mgr.poll() == 0, "No asset changes yet");

    // Modify the asset file.
    overwriteFile(assetPath, "{\"value\": 999}");
    CHECK(mgr.poll() == 1, "Asset file change detected");
    CHECK(asset.content() == "{\"value\": 999}", "Asset auto-reloaded with new content");
    CHECK(asset.isValid(), "Asset still valid after reload");

    // ---- Auto-reload scripts ----
    SECTION("HotReloadManager: Auto-Reload Scripts");

    std::string scriptPath = makeTempFile("hr_autoscript.script", "x = 1");
    TestScript script(scriptPath);
    CHECK(script.isValid(), "Script compiled initially");
    CHECK(script.compileCount() == 1, "Script compiled once initially");

    mgr.registerScript(&script);
    CHECK(mgr.scriptCount() == 1, "Manager has 1 registered script");
    CHECK(mgr.watchCount() == 6, "Manager watches 6 files");

    // No changes.
    CHECK(mgr.poll() == 0, "No script changes yet");

    // Modify the script file.
    overwriteFile(scriptPath, "x = 42");
    CHECK(mgr.poll() == 1, "Script file change detected");
    CHECK(script.compileCount() == 2, "Script recompiled once after change");
    CHECK(script.content() == "x = 42", "Script content updated");
    CHECK(script.isValid(), "Script still valid after reload");

    // ---- Multiple changes in one poll ----
    SECTION("Multiple Changes in One Poll");

    overwriteFile(cb1, "change A much longer content");
    overwriteFile(cb2, "change B different size content");
    overwriteFile(assetPath, "{\"value\": 7777, \"extra\": true}");
    std::size_t changes = mgr.poll();
    CHECK(changes == 3, "Three changes detected in one poll");
    CHECK(cb1Count == 2, "Callback 1 fired again");
    CHECK(cb2Count == 2, "Callback 2 fired again");
    CHECK(asset.content() == "{\"value\": 7777, \"extra\": true}", "Asset reloaded again");

    // ---- Unregister ----
    SECTION("Unregister");

    mgr.unregister(cb1);
    CHECK(mgr.callbackCount() == 1, "Callback count is 1 after unregister");
    CHECK(mgr.watchCount() == 5, "Watch count decreased after unregister");

    // Changes to unregistered file should not trigger callback.
    overwriteFile(cb1, "should not fire");
    std::size_t c = mgr.poll();
    // cb1 is no longer watched, so it won't be in the changed list.
    CHECK(c == 0, "Unregistered file changes not detected");

    // ---- Clear ----
    SECTION("Clear");

    mgr.clear();
    CHECK(mgr.watchCount() == 0, "All watches cleared");
    CHECK(mgr.assetCount() == 0, "All assets cleared");
    CHECK(mgr.scriptCount() == 0, "All scripts cleared");
    CHECK(mgr.callbackCount() == 0, "All callbacks cleared");

    // ---- Cleanup ----
    std::remove(cb1.c_str());
    std::remove(cb2.c_str());
    std::remove(script1.c_str());
    std::remove(script2.c_str());
    std::remove(assetPath.c_str());
    std::remove(scriptPath.c_str());

    // ---- Summary ----
    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
