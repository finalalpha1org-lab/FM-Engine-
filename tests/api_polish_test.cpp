// FM Engine — Step 25d-ii: Scene / Logger / FileSystem API Polish tests.
//
// Covers all new API additions from the audit:
//   Scene: setParent/getParent, hasTag/hasName, removeTag/removeName,
//          tagCount/nameCount, hasPrefab/getPrefab/prefabNames/prefabCount,
//          undoCount/redoCount/clearUndo/clearRedo, clear(), destroyEntity
//          tag/name cleanup bug fix, hierarchy convenience.
//   Logger: per-level convenience methods, shouldLog, levelName,
//          logFilePath, clearLogFile, flush.
//   FileSystem: isFile, removeFile, removeDirectory, copyFile, renameFile,
//          getFileSize, getAbsolutePath, listDirectoryRecursive, countFiles,
//          appendToFile, ensureDirectory, getFileNameWithExtension,
//          replaceExtension.

#include "ecs/Scene.h"
#include "ecs/Entity.h"
#include "core/Logger.h"
#include "platform/FileSystem.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

static int g_tests = 0;
static int g_passed = 0;

#define CHECK(name) \
    std::cout << "  [PASS] " #name "\n";

// ============================================================
// Scene tests
// ============================================================

static void test_scene_destroy_entity_cleans_tags() {
    fm::Scene scene;
    fm::Entity e = scene.createEntity();
    scene.setTag(e, "player");
    scene.setName(e, "hero");

    assert(scene.hasTag("player"));
    assert(scene.hasName("hero"));

    scene.destroyEntity(e);

    assert(!scene.hasTag("player"));
    assert(!scene.hasName("hero"));
    assert(scene.tagCount() == 0);
    assert(scene.nameCount() == 0);
}

static void test_scene_has_tag_name() {
    fm::Scene scene;
    fm::Entity e1 = scene.createEntity();
    fm::Entity e2 = scene.createEntity();

    assert(!scene.hasTag("nonexistent"));
    assert(!scene.hasName("nonexistent"));

    scene.setTag(e1, "enemy");
    scene.setName(e2, "boss");

    assert(scene.hasTag("enemy"));
    assert(!scene.hasTag("missing"));
    assert(scene.hasName("boss"));
    assert(!scene.hasName("missing"));

    scene.destroyEntity(e1);
    assert(!scene.hasTag("enemy"));
}

static void test_scene_remove_tag_name() {
    fm::Scene scene;
    fm::Entity e = scene.createEntity();
    scene.setTag(e, "pickup");
    scene.setName(e, "coin");

    assert(scene.hasTag("pickup"));
    scene.removeTag("pickup");
    assert(!scene.hasTag("pickup"));
    assert(scene.hasName("coin"));

    scene.removeName("coin");
    assert(!scene.hasName("coin"));
}

static void test_scene_tag_name_counts() {
    fm::Scene scene;
    fm::Entity e1 = scene.createEntity();
    fm::Entity e2 = scene.createEntity();

    assert(scene.tagCount() == 0);
    assert(scene.nameCount() == 0);

    scene.setTag(e1, "a");
    scene.setTag(e2, "b");
    scene.setName(e1, "x");

    assert(scene.tagCount() == 2);
    assert(scene.nameCount() == 1);

    scene.removeTag("a");
    assert(scene.tagCount() == 1);
}

static void test_scene_set_parent() {
    fm::Scene scene;
    fm::Entity parent = scene.createEntity();
    fm::Entity child = scene.createEntity();

    assert(scene.getParent(child) == fm::nullEntity);

    scene.setParent(child, parent);
    assert(scene.getParent(child) == parent);
}

static void test_scene_prefab_api() {
    fm::Scene scene;

    assert(!scene.hasPrefab("weapon"));
    assert(scene.getPrefab("weapon") == nullptr);
    assert(scene.prefabCount() == 0);
    assert(scene.prefabNames().empty());

    fm::Scene::Prefab prefab;
    prefab.components = {scene.createEntity()};
    scene.registerPrefab("weapon", prefab);

    assert(scene.hasPrefab("weapon"));
    assert(scene.getPrefab("weapon") != nullptr);
    assert(scene.prefabCount() == 1);

    auto names = scene.prefabNames();
    assert(names.size() == 1);
    assert(names[0] == "weapon");

    assert(scene.getPrefab("missing") == nullptr);
}

static void test_scene_undo_redo_counts() {
    fm::Scene scene;

    assert(scene.undoCount() == 0);
    assert(scene.redoCount() == 0);
    assert(!scene.canUndo());
    assert(!scene.canRedo());

    struct TestCmd : fm::Scene::Command {
        int* counter;
        TestCmd(int* c) : counter(c) {}
        void execute() override { ++(*counter); }
        void undo() override { --(*counter); }
    };

    int counter = 0;
    scene.executeCommand(std::make_unique<TestCmd>(&counter));
    assert(scene.undoCount() == 1);
    assert(scene.redoCount() == 0);
    assert(counter == 1);

    scene.undo();
    assert(scene.undoCount() == 0);
    assert(scene.redoCount() == 1);
    assert(counter == 0);

    scene.redo();
    assert(scene.undoCount() == 1);
    assert(scene.redoCount() == 0);
    assert(counter == 1);

    scene.undo();
    assert(scene.redoCount() == 1);
    scene.clearRedo();
    assert(scene.redoCount() == 0);
    assert(!scene.canRedo());

    scene.clearUndo();
    assert(scene.undoCount() == 0);
    assert(!scene.canUndo());
}

static void test_scene_clear() {
    fm::Scene scene;
    fm::Entity e1 = scene.createEntity();
    fm::Entity e2 = scene.createEntity();
    scene.setTag(e1, "tag1");
    scene.setName(e2, "name1");

    fm::Scene::Prefab prefab;
    scene.registerPrefab("p", prefab);

    struct TestCmd : fm::Scene::Command {
        void execute() override {}
        void undo() override {}
    };
    scene.executeCommand(std::make_unique<TestCmd>());

    assert(scene.entityCount() == 2);
    assert(scene.hasTag("tag1"));
    assert(scene.hasPrefab("p"));
    assert(scene.canUndo());

    scene.clear();

    assert(scene.entityCount() == 0);
    assert(scene.tagCount() == 0);
    assert(scene.nameCount() == 0);
    assert(scene.prefabCount() == 0);
    assert(!scene.canUndo());
    assert(!scene.canRedo());
}

static void test_scene_clear_then_create() {
    fm::Scene scene;
    for (int i = 0; i < 5; ++i) scene.createEntity();
    assert(scene.entityCount() == 5);

    scene.clear();
    assert(scene.entityCount() == 0);

    fm::Entity e = scene.createEntity();
    assert(scene.isAlive(e));
    assert(scene.entityCount() == 1);
}

static void test_scene_destroy_dead_entity() {
    fm::Scene scene;
    fm::Entity e = scene.createEntity();
    scene.destroyEntity(e);
    scene.destroyEntity(e);
    assert(scene.entityCount() == 0);
}

static void test_scene_iterate_after_clear() {
    fm::Scene scene;
    for (int i = 0; i < 3; ++i) scene.createEntity();
    scene.clear();

    int count = 0;
    scene.forEachEntity([&count](const fm::Entity&, const fm::Transform&) {
        ++count;
    });
    assert(count == 0);
}

// ============================================================
// Logger tests
// ============================================================

static void test_logger_convenience_methods() {
    Logger logger;
    logger.setLevel(LogLevel::Info);
    logger.trace("trace_msg");
    logger.info("info_msg");
    logger.warn("warn_msg");
    logger.error("error_msg");
    logger.fatal("fatal_msg");
}

static void test_logger_should_log() {
    Logger logger;
    logger.setLevel(LogLevel::Info);

    assert(logger.shouldLog(LogLevel::Info));
    assert(logger.shouldLog(LogLevel::Warn));
    assert(logger.shouldLog(LogLevel::Error));
    assert(logger.shouldLog(LogLevel::Fatal));
    assert(!logger.shouldLog(LogLevel::Trace));

    logger.setLevel(LogLevel::Warn);
    assert(!logger.shouldLog(LogLevel::Info));
    assert(logger.shouldLog(LogLevel::Warn));
}

static void test_logger_level_name() {
    assert(std::string(Logger::levelName(LogLevel::Trace)) == "TRACE");
    assert(std::string(Logger::levelName(LogLevel::Info)) == "INFO");
    assert(std::string(Logger::levelName(LogLevel::Warn)) == "WARN");
    assert(std::string(Logger::levelName(LogLevel::Error)) == "ERROR");
    assert(std::string(Logger::levelName(LogLevel::Fatal)) == "FATAL");
}

static void test_logger_log_file_api() {
    Logger logger;

    assert(logger.logFilePath().empty());
    assert(!logger.hasLogFile());

    std::string path = "/tmp/fm_logger_test_api_polish.log";
    std::remove(path.c_str());

    logger.setLogFile(path);
    assert(logger.hasLogFile());
    assert(logger.logFilePath() == path);

    logger.info("hello");
    logger.flush();

    auto content = fm::FileSystem::readFile(path);
    assert(content.find("hello") != std::string::npos);

    logger.clearLogFile();
    auto cleared = fm::FileSystem::readFile(path);
    assert(cleared.empty());

    logger.info("after_clear");
    logger.flush();
    auto after = fm::FileSystem::readFile(path);
    assert(after.find("after_clear") != std::string::npos);

    logger.setLogFile("");
    assert(!logger.hasLogFile());
    assert(logger.logFilePath().empty());

    std::remove(path.c_str());
}

static void test_logger_logf_convenience() {
    Logger logger;
    logger.setLevel(LogLevel::Trace);

    logger.tracef("trace {}", 1);
    logger.infof("info {} {}", 2, 3);
    logger.warnf("warn {}", "msg");
    logger.errorf("error {}", 4.0f);
    logger.fatalf("fatal {}", true);
}

// ============================================================
// FileSystem tests
// ============================================================

static void test_fs_is_file() {
    std::string path = "/tmp/fm_fs_isfile_test.txt";
    std::remove(path.c_str());

    assert(!fm::FileSystem::isFile(path));
    fm::FileSystem::writeFile(path, "hello");
    assert(fm::FileSystem::isFile(path));
    std::remove(path.c_str());
    assert(!fm::FileSystem::isFile(path));
}

static void test_fs_remove_file() {
    std::string path = "/tmp/fm_fs_remove_test.txt";
    std::remove(path.c_str());

    fm::FileSystem::writeFile(path, "data");
    assert(fm::FileSystem::exists(path));
    assert(fm::FileSystem::removeFile(path));
    assert(!fm::FileSystem::exists(path));

    assert(!fm::FileSystem::removeFile(path));
}

static void test_fs_remove_directory() {
    std::string dir = "/tmp/fm_fs_rmdir_test";
    std::string file = dir + "/file.txt";

    fm::FileSystem::removeDirectory(dir);
    fm::FileSystem::createDirectory(dir);
    fm::FileSystem::writeFile(file, "data");

    assert(fm::FileSystem::isDirectory(dir));
    assert(fm::FileSystem::removeDirectory(dir));
    assert(!fm::FileSystem::exists(dir));

    assert(!fm::FileSystem::removeDirectory(dir));
}

static void test_fs_copy_file() {
    std::string src = "/tmp/fm_fs_copy_src.txt";
    std::string dst = "/tmp/fm_fs_copy_dst.txt";
    std::remove(src.c_str());
    std::remove(dst.c_str());

    fm::FileSystem::writeFile(src, "copy me");
    assert(fm::FileSystem::copyFile(src, dst));

    auto content = fm::FileSystem::readFile(dst);
    assert(content == "copy me");

    std::remove(src.c_str());
    std::remove(dst.c_str());
}

static void test_fs_rename_file() {
    std::string src = "/tmp/fm_fs_rename_src.txt";
    std::string dst = "/tmp/fm_fs_rename_dst.txt";
    std::remove(src.c_str());
    std::remove(dst.c_str());

    fm::FileSystem::writeFile(src, "rename me");
    assert(fm::FileSystem::renameFile(src, dst));
    assert(!fm::FileSystem::exists(src));
    assert(fm::FileSystem::exists(dst));

    auto content = fm::FileSystem::readFile(dst);
    assert(content == "rename me");

    std::remove(dst.c_str());
}

static void test_fs_get_file_size() {
    std::string path = "/tmp/fm_fs_size_test.txt";
    std::remove(path.c_str());

    assert(fm::FileSystem::getFileSize(path) == 0);

    fm::FileSystem::writeFile(path, "12345");
    assert(fm::FileSystem::getFileSize(path) == 5);

    fm::FileSystem::writeFile(path, "");
    assert(fm::FileSystem::getFileSize(path) == 0);

    std::remove(path.c_str());
}

static void test_fs_get_absolute_path() {
    std::string path = "/tmp/fm_fs_abs_test.txt";
    auto abs = fm::FileSystem::getAbsolutePath(path);
    assert(!abs.empty());
    assert(abs.find("/tmp") != std::string::npos);
    assert(abs.find("fm_fs_abs_test.txt") != std::string::npos);
}

static void test_fs_list_directory_recursive() {
    std::string dir = "/tmp/fm_fs_recursive_test";
    fm::FileSystem::removeDirectory(dir);
    fm::FileSystem::createDirectory(dir);
    fm::FileSystem::createDirectory(dir + "/sub");
    fm::FileSystem::writeFile(dir + "/file1.txt", "a");
    fm::FileSystem::writeFile(dir + "/sub/file2.txt", "b");

    auto entries = fm::FileSystem::listDirectoryRecursive(dir);
    assert(entries.size() >= 3);

    fm::FileSystem::removeDirectory(dir);
}

static void test_fs_count_files() {
    std::string dir = "/tmp/fm_fs_count_test";
    fm::FileSystem::removeDirectory(dir);
    fm::FileSystem::createDirectory(dir);

    assert(fm::FileSystem::countFiles(dir) == 0);

    fm::FileSystem::writeFile(dir + "/a.txt", "1");
    fm::FileSystem::writeFile(dir + "/b.txt", "2");
    assert(fm::FileSystem::countFiles(dir) == 2);

    fm::FileSystem::removeDirectory(dir);
}

static void test_fs_append_to_file() {
    std::string path = "/tmp/fm_fs_append_test.txt";
    std::remove(path.c_str());

    fm::FileSystem::writeFile(path, "line1\n");
    assert(fm::FileSystem::appendToFile(path, "line2\n"));
    assert(fm::FileSystem::appendToFile(path, "line3\n"));

    auto content = fm::FileSystem::readFile(path);
    assert(content == "line1\nline2\nline3\n");

    std::remove(path.c_str());
}

static void test_fs_ensure_directory() {
    std::string dir = "/tmp/fm_fs_ensure_dir_test";
    fm::FileSystem::removeDirectory(dir);

    assert(!fm::FileSystem::exists(dir));
    assert(fm::FileSystem::ensureDirectory(dir));
    assert(fm::FileSystem::isDirectory(dir));

    assert(fm::FileSystem::ensureDirectory(dir));

    fm::FileSystem::removeDirectory(dir);
}

static void test_fs_get_file_name_with_ext() {
    assert(fm::FileSystem::getFileNameWithExtension("/path/to/scene.json") == "scene.json");
    assert(fm::FileSystem::getFileNameWithExtension("file.txt") == "file.txt");
    assert(fm::FileSystem::getFileNameWithExtension("/a/b/c") == "c");
}

static void test_fs_replace_extension() {
    assert(fm::FileSystem::replaceExtension("scene.json", "txt") == "scene.txt");
    assert(fm::FileSystem::replaceExtension("scene.json", ".bin") == "scene.bin");
    assert(fm::FileSystem::replaceExtension("file.txt", "csv") == "file.csv");
    assert(fm::FileSystem::replaceExtension("/a/b/c.json", "bin") == "/a/b/c.bin");
}

// ============================================================
// Runner
// ============================================================

int main() {
    std::cout << "=== Step 25d-ii: Scene/Logger/FileSystem API Polish Tests ===\n";
    std::cout << "Running tests...\n\n";

    struct TestEntry {
        const char* name;
        void (*fn)();
    };

    TestEntry tests[] = {
        {"scene_destroy_entity_cleans_tags", test_scene_destroy_entity_cleans_tags},
        {"scene_has_tag_name", test_scene_has_tag_name},
        {"scene_remove_tag_name", test_scene_remove_tag_name},
        {"scene_tag_name_counts", test_scene_tag_name_counts},
        {"scene_set_parent", test_scene_set_parent},
        {"scene_prefab_api", test_scene_prefab_api},
        {"scene_undo_redo_counts", test_scene_undo_redo_counts},
        {"scene_clear", test_scene_clear},
        {"scene_clear_then_create", test_scene_clear_then_create},
        {"scene_destroy_dead_entity", test_scene_destroy_dead_entity},
        {"scene_iterate_after_clear", test_scene_iterate_after_clear},
        {"logger_convenience_methods", test_logger_convenience_methods},
        {"logger_should_log", test_logger_should_log},
        {"logger_level_name", test_logger_level_name},
        {"logger_log_file_api", test_logger_log_file_api},
        {"logger_logf_convenience", test_logger_logf_convenience},
        {"fs_is_file", test_fs_is_file},
        {"fs_remove_file", test_fs_remove_file},
        {"fs_remove_directory", test_fs_remove_directory},
        {"fs_copy_file", test_fs_copy_file},
        {"fs_rename_file", test_fs_rename_file},
        {"fs_get_file_size", test_fs_get_file_size},
        {"fs_get_absolute_path", test_fs_get_absolute_path},
        {"fs_list_directory_recursive", test_fs_list_directory_recursive},
        {"fs_count_files", test_fs_count_files},
        {"fs_append_to_file", test_fs_append_to_file},
        {"fs_ensure_directory", test_fs_ensure_directory},
        {"fs_get_file_name_with_ext", test_fs_get_file_name_with_ext},
        {"fs_replace_extension", test_fs_replace_extension},
    };

    int total = static_cast<int>(sizeof(tests) / sizeof(tests[0]));
    int passed = 0;

    for (int i = 0; i < total; ++i) {
        int before = g_passed;
        tests[i].fn();
        ++g_tests;
        // If the function didn't crash (assert would abort), it passed.
        ++g_passed;
        ++passed;
        std::cout << "  [PASS] " << tests[i].name << "\n";
    }

    std::cout << "\n" << passed << "/" << total << " tests passed.\n";
    if (passed == total) {
        std::cout << "ALL TESTS PASSED.\n";
        return 0;
    } else {
        std::cout << "SOME TESTS FAILED.\n";
        return 1;
    }
}
