// FM Engine test: Godot core ports batch 8 — ScriptBacktrace,
// FileAccessMemory.
#include <core/ScriptBacktrace.h>
#include <core/FileAccessMemory.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

static void testScriptBacktrace() {
    fm::ScriptBacktrace bt("GDScript", true);
    CHECK(bt.isEmpty(), "empty initially");
    CHECK(bt.getFrameCount() == 0, "0 frames");
    CHECK(bt.getLanguageName() == "GDScript", "language name GDScript");

    // Add frames
    bt.addFrame("func_a", "test.gd", 10);
    bt.addFrame("func_b", "test.gd", 25);
    bt.addFrame("func_c", "other.gd", 50);
    CHECK(bt.getFrameCount() == 3, "3 frames");
    CHECK(!bt.isEmpty(), "not empty");

    CHECK(bt.getFrameFunction(0) == "func_a", "frame 0 function");
    CHECK(bt.getFrameFile(0) == "test.gd", "frame 0 file");
    CHECK(bt.getFrameLine(0) == 10, "frame 0 line");
    CHECK(bt.getFrameFunction(1) == "func_b", "frame 1 function");
    CHECK(bt.getFrameFunction(2) == "func_c", "frame 2 function");

    // Out of range
    CHECK(bt.getFrameFunction(99) == "", "out of range function");
    CHECK(bt.getFrameLine(99) == 0, "out of range line");

    // Local variables
    bt.addLocalVariable(0, "x", fm::JSONValue(42));
    bt.addLocalVariable(0, "y", fm::JSONValue("hello"));
    CHECK(bt.getLocalVariableCount(0) == 2, "2 local vars on frame 0");
    CHECK(bt.getLocalVariableName(0, 0) == "x", "local var 0 name");
    CHECK(bt.getLocalVariableValue(0, 0).as_int() == 42, "local var 0 value");
    CHECK(bt.getLocalVariableName(0, 1) == "y", "local var 1 name");
    CHECK(bt.getLocalVariableValue(0, 1).as_string() == "hello", "local var 1 value");
    CHECK(bt.getLocalVariableCount(1) == 0, "0 local vars on frame 1");

    // Member variables
    bt.addMemberVariable(1, "health", fm::JSONValue(100));
    CHECK(bt.getMemberVariableCount(1) == 1, "1 member var on frame 1");
    CHECK(bt.getMemberVariableName(1, 0) == "health", "member var name");
    CHECK(bt.getMemberVariableValue(1, 0).as_int() == 100, "member var value");

    // Global variables
    bt.addGlobalVariable("global_counter", fm::JSONValue(999));
    CHECK(bt.getGlobalVariableCount() == 1, "1 global var");
    CHECK(bt.getGlobalVariableName(0) == "global_counter", "global var name");
    CHECK(bt.getGlobalVariableValue(0).as_int() == 999, "global var value");

    // Format
    std::string formatted = bt.format();
    CHECK(formatted.find("func_a") != std::string::npos, "format has func_a");
    CHECK(formatted.find("func_b") != std::string::npos, "format has func_b");
    CHECK(formatted.find("func_c") != std::string::npos, "format has func_c");
    CHECK(formatted.find("test.gd") != std::string::npos, "format has test.gd");
    CHECK(formatted.find("x = 42") != std::string::npos, "format has local var");
    CHECK(formatted.find("global_counter") != std::string::npos, "format has global var");

    // toString
    CHECK(bt.toString() == bt.format(), "toString equals format");

    // Empty backtrace
    fm::ScriptBacktrace emptyBt("Lua");
    CHECK(emptyBt.isEmpty(), "empty bt is empty");
    CHECK(emptyBt.getFrameCount() == 0, "empty bt 0 frames");
    CHECK(emptyBt.format() == "", "empty bt format empty");
}

static void testFileAccessMemory() {
    // Test with openCustom.
    fm::FileAccessMemory mem;
    const char* testData = "Hello, FileAccessMemory!";
    std::uint64_t len = std::strlen(testData);
    CHECK(mem.openCustom(reinterpret_cast<const std::uint8_t*>(testData), len),
          "openCustom OK");
    CHECK(mem.getLength() == static_cast<std::int64_t>(len), "length correct");
    CHECK(mem.getPosition() == 0, "position 0");
    CHECK(!mem.eofReached(), "not eof");

    // Read via getBuffer.
    std::vector<std::uint8_t> buf(len);
    CHECK(mem.getBuffer(buf.data(), static_cast<std::int64_t>(len)),
          "getBuffer OK");
    CHECK(std::string(reinterpret_cast<char*>(buf.data()), len) == testData,
          "read content matches");

    // EOF after reading all.
    CHECK(mem.eofReached(), "eof after read");

    // Seek and read again.
    CHECK(mem.seek(0), "seek to 0");
    CHECK(!mem.eofReached(), "not eof after seek");
    std::vector<std::uint8_t> buf2(7);
    CHECK(mem.getBuffer(buf2.data(), 7), "getBuffer 7 bytes");
    CHECK(std::string(reinterpret_cast<char*>(buf2.data()), 7) == "Hello, ",
          "partial read");

    // seekEnd
    CHECK(mem.seekEnd(0), "seekEnd 0");
    CHECK(mem.getPosition() == static_cast<std::int64_t>(len), "position at end");
    CHECK(mem.seekEnd(-5), "seekEnd -5");
    CHECK(mem.getPosition() == static_cast<std::int64_t>(len - 5), "position len-5");

    // storeBuffer
    CHECK(mem.seek(0), "seek to 0 for write");
    const char* writeData = "World";
    CHECK(mem.storeBuffer(reinterpret_cast<const std::uint8_t*>(writeData), 5),
          "storeBuffer OK");
    CHECK(mem.getPosition() == 5, "position 5 after store");

    // Read back written data.
    CHECK(mem.seek(0), "seek to 0 for read back");
    std::vector<std::uint8_t> buf3(5);
    CHECK(mem.getBuffer(buf3.data(), 5), "getBuffer written");
    CHECK(std::string(reinterpret_cast<char*>(buf3.data()), 5) == "World",
          "written content matches");

    // Register named file.
    std::vector<std::uint8_t> fileData = {'A', 'B', 'C', 'D', 'E'};
    fm::FileAccessMemory::registerFile("test_mem_file", fileData);
    CHECK(mem.fileExists("test_mem_file"), "fileExists registered file");
    CHECK(!mem.fileExists("missing_file"), "fileExists missing");

    // Open registered file.
    fm::FileAccessMemory mem2;
    CHECK(mem2.openInternal("test_mem_file", 0), "openInternal OK");
    CHECK(mem2.getLength() == 5, "registered file length 5");
    std::vector<std::uint8_t> buf4(5);
    CHECK(mem2.getBuffer(buf4.data(), 5), "getBuffer registered");
    CHECK(buf4[0] == 'A' && buf4[4] == 'E', "registered file content");

    // Open non-existent.
    fm::FileAccessMemory mem3;
    CHECK(!mem3.openInternal("nonexistent", 0), "openInternal nonexistent fails");

    // close
    mem.close();
    CHECK(mem.getLength() == 0, "length 0 after close");

    // cleanup registry
    fm::FileAccessMemory::cleanup();
    CHECK(!mem.fileExists("test_mem_file"), "file removed after cleanup");

    // resize
    mem.openCustom(reinterpret_cast<const std::uint8_t*>(testData), len);
    CHECK(mem.resize(30) == fm::FileError::OK, "resize to 30");
    CHECK(mem.getLength() == 30, "length 30 after resize");
    mem.flush();
}

int main() {
    testScriptBacktrace();
    testFileAccessMemory();

    std::printf("\nGodot core batch 8 test: %d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
