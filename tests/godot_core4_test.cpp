// FM Engine test: Godot core ports batch 4 — DirAccess, UndoRedo.
#include <core/DirAccess.h>
#include <core/UndoRedo.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

static void testDirAccess() {
    // Create a temp directory for testing.
    const std::string testDir = "/tmp/fm_dir_access_test";
    std::system("rm -rf /tmp/fm_dir_access_test");
    std::system("mkdir -p /tmp/fm_dir_access_test/subdir");

    fm::DirAccess da;
    CHECK(da.dirExists(testDir), "dir exists");
    CHECK(!da.fileExists(testDir), "testDir is not a file");

    // Write a test file.
    std::ofstream testFile("/tmp/fm_dir_access_test/test.txt");
    testFile << "hello";
    testFile.close();
    CHECK(da.fileExists(testDir + "/test.txt"), "test.txt exists");

    // get_files_at
    auto files = fm::DirAccess::getFilesAt(testDir);
    CHECK(files.size() == 1, "1 file in testDir");
    CHECK(files[0] == "test.txt", "file is test.txt");

    // get_directories_at
    auto dirs = fm::DirAccess::getDirectoriesAt(testDir);
    CHECK(dirs.size() == 1, "1 dir in testDir");
    CHECK(dirs[0] == "subdir", "dir is subdir");

    // change_dir
    fm::DirAccess::Error err = da.changeDir(testDir);
    CHECK(err == fm::DirAccess::OK, "change_dir OK");
    CHECK(da.getCurrentDir() == testDir, "getCurrentDir correct");

    // list_dir_begin / get_next
    err = da.listDirBegin();
    CHECK(err == fm::DirAccess::OK, "list_dir_begin OK");
    int count = 0;
    std::string name;
    while (!(name = da.getNext()).empty()) {
        count++;
    }
    CHECK(count == 2, "2 entries in dir (file + subdir)");
    da.listDirEnd();

    // make_dir
    err = da.makeDir("newdir");
    CHECK(err == fm::DirAccess::OK, "makeDir OK");
    CHECK(da.dirExists(testDir + "/newdir"), "newdir exists");

    // make_dir_recursive
    err = da.makeDirRecursive("deep/nested/path");
    CHECK(err == fm::DirAccess::OK, "makeDirRecursive OK");
    CHECK(da.dirExists(testDir + "/deep/nested/path"), "deep path exists");

    // copy
    err = da.copy("test.txt", "test_copy.txt");
    CHECK(err == fm::DirAccess::OK, "copy OK");
    CHECK(da.fileExists(testDir + "/test_copy.txt"), "copy exists");

    // rename
    err = da.rename("test_copy.txt", "renamed.txt");
    CHECK(err == fm::DirAccess::OK, "rename OK");
    CHECK(da.fileExists(testDir + "/renamed.txt"), "renamed file exists");
    CHECK(!da.fileExists(testDir + "/test_copy.txt"), "old file gone after rename");

    // remove
    err = da.remove("renamed.txt");
    CHECK(err == fm::DirAccess::OK, "remove OK");
    CHECK(!da.fileExists(testDir + "/renamed.txt"), "file removed");

    // space_left
    uint64_t space = da.getSpaceLeft();
    CHECK(space > 0, "space_left > 0");

    // static helpers
    CHECK(fm::DirAccess::exists(testDir), "static exists works");
    CHECK(fm::DirAccess::dirExistsAbsolute(testDir), "dirExistsAbsolute works");

    // Cleanup
    std::system("rm -rf /tmp/fm_dir_access_test");
}

static void testUndoRedo() {
    fm::UndoRedo ur;
    CHECK(ur.getHistoryCount() == 0, "empty history initially");
    CHECK(ur.getActionLevel() == 0, "action level 0");

    // Create and commit an action with do/undo methods.
    int value = 0;
    ur.createAction("Set value", fm::UndoRedo::MERGE_DISABLE);
    ur.addDoMethod([&]() { value = 10; });
    ur.addUndoMethod([&]() { value = 0; });
    ur.commitAction();

    CHECK(ur.getHistoryCount() == 1, "1 action after commit");
    CHECK(ur.getCurrentAction() == 0, "current action 0");
    CHECK(value == 10, "do method executed");
    CHECK(ur.getCurrentActionName() == "Set value", "action name correct");

    // Undo
    CHECK(ur.undo(), "undo returns true");
    CHECK(value == 0, "undo method executed");
    CHECK(ur.getCurrentAction() == -1, "current action -1 after undo");

    // Redo
    CHECK(ur.redo(), "redo returns true");
    CHECK(value == 10, "redo executes do method");
    CHECK(ur.getCurrentAction() == 0, "current action 0 after redo");

    // Multiple actions
    ur.createAction("Increment", fm::UndoRedo::MERGE_DISABLE);
    ur.addDoMethod([&]() { value++; });
    ur.addUndoMethod([&]() { value--; });
    ur.commitAction();
    CHECK(ur.getHistoryCount() == 2, "2 actions after second commit");
    CHECK(ur.getCurrentAction() == 1, "current action 1");
    CHECK(value == 11, "increment executed");

    // Undo to first
    CHECK(ur.undo(), "undo to action 0");
    CHECK(value == 10, "undo increment");
    CHECK(ur.getCurrentAction() == 0, "at action 0");

    // Undo first
    CHECK(ur.undo(), "undo first action");
    CHECK(value == 0, "undo first do");
    CHECK(ur.getCurrentAction() == -1, "no current action");

    // Can't undo past beginning
    CHECK(!ur.undo(), "undo at beginning returns false");

    // Redo both
    CHECK(ur.redo(), "redo action 0");
    CHECK(ur.redo(), "redo action 1");
    CHECK(value == 11, "both redone");

    // Can't redo past end
    CHECK(!ur.redo(), "redo at end returns false");

    // Property operations
    std::string propValue = "old";
    ur.createAction("Set property");
    ur.addDoProperty("object1", "prop", "new");
    ur.addUndoProperty("object1", "prop", "old");
    ur.commitAction();
    CHECK(ur.getHistoryCount() == 3, "3 actions after property");

    // clear_history
    ur.clearHistory();
    CHECK(ur.getHistoryCount() == 0, "history cleared");
    CHECK(ur.getActionLevel() == 0, "action level 0 after clear");

    // max steps
    ur.setMaxSteps(2);
    for (int i = 0; i < 5; i++) {
        ur.createAction("Action " + std::to_string(i));
        ur.addDoMethod([]() {});
        ur.addUndoMethod([]() {});
        ur.commitAction();
    }
    CHECK(ur.getHistoryCount() == 2, "max steps trims to 2");

    // getActionName
    CHECK(ur.getActionName(0) == "Action 3", "first action is Action 3");
    CHECK(ur.getActionName(1) == "Action 4", "second action is Action 4");
}

int main() {
    testDirAccess();
    testUndoRedo();

    std::printf("\nGodot core batch 4 test: %d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
