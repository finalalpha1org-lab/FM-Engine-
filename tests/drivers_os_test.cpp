// ============================================================================
// FM Engine — drivers/ part 2 tests (Godot drivers/unix + drivers/windows ports)
//   Hashing, PlatformPath (Windows rules are pure logic → tested on Linux),
//   FileAccess (disk/pack/memory), FileAccessPipe, DirAccess.
// Build (ASan/UBSan):
//   g++ -std=c++17 -g -fsanitize=address,undefined -pthread $INCS
//       tests/drivers_os_test.cpp -o drivers_os_test
// ============================================================================
#include <core/DirAccess.h>
#include <core/FileAccess.h>
#include <core/FileAccessMemory.h>
#include <core/FileAccessPipe.h>
#include <core/Hashing.h>
#include <core/PlatformPath.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <vector>

#if !defined(_WIN32)
#include <sys/stat.h>
#include <unistd.h>
#endif

static int gPassed = 0, gFailed = 0;
#define CHECK(cond, msg)                                                      \
    do {                                                                      \
        if (cond) {                                                           \
            ++gPassed;                                                        \
        } else {                                                              \
            ++gFailed;                                                        \
            std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, msg);       \
        }                                                                     \
    } while (0)

using namespace fm;

static std::string slurp(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

// ---------------------------------------------------------------------------
static void testHashing() {
    std::printf("[hashing]\n");
    // RFC 1321 / FIPS 180 test vectors.
    CHECK(hashing::md5Text("") == "d41d8cd98f00b204e9800998ecf8427e", "md5 empty");
    CHECK(hashing::md5Text("abc") == "900150983cd24fb0d6963f7d28e17f72", "md5 abc");
    CHECK(hashing::md5Text("The quick brown fox jumps over the lazy dog") == "9e107d9d372bb6826bd81d3542a419d6",
          "md5 fox");
    CHECK(hashing::sha1Text("abc") == "a9993e364706816aba3e25717850c26c9cd0d89d", "sha1 abc");
    CHECK(hashing::sha1Text("") == "da39a3ee5e6b4b0d3255bfef95601890afd80709", "sha1 empty");
    CHECK(hashing::sha256Text("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
          "sha256 abc");
    CHECK(hashing::sha256Text("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
          "sha256 empty");
    CHECK(hashing::sha256Text("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
          "sha256 two-block");
    // Million 'a' (crosses many blocks, streamed in odd chunks).
    HashingContext ctx;
    CHECK(ctx.update(nullptr, 0) == HashingContext::ERR_UNCONFIGURED, "update before start");
    ctx.start(HashingContext::HASH_SHA256);
    std::vector<std::uint8_t> chunk(997, 'a');
    std::size_t left = 1000000;
    while (left) {
        std::size_t n = std::min(left, chunk.size());
        ctx.update(chunk.data(), n);
        left -= n;
    }
    auto d = ctx.finish();
    CHECK(hashing::toHex(d.data(), d.size()) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0",
          "sha256 million a streamed");
    CHECK(!ctx.isStarted() && ctx.finish().empty(), "finish resets");
    ctx.start(HashingContext::HASH_MD5);
    std::string s = "message digest";
    ctx.update(reinterpret_cast<const std::uint8_t*>(s.data()), s.size());
    d = ctx.finish();
    CHECK(d.size() == 16 && hashing::toHex(d.data(), d.size()) == "f96b697d7cb7938d525a2f31aaf161d0", "md5 ctx");
    CHECK(HashingContext::digestSize(HashingContext::HASH_SHA1) == 20, "digest size");
}

// ---------------------------------------------------------------------------
static void testPlatformPath() {
    std::printf("[platform path]\n");
    using namespace fm::path;
    CHECK(simplifyPath("/a/b/../c/./d/") == "/a/c/d", "simplify unix");
    CHECK(simplifyPath("/../a") == "/a", "simplify above root");
    CHECK(simplifyPath("a/../../b") == "../b", "simplify relative keeps ..");
    CHECK(simplifyPath("C:\\a\\b\\..\\c") == "C:/a/c", "simplify backslash drive");
    CHECK(simplifyPath("res://x/../y") == "res://y", "simplify scheme");
    CHECK(simplifyPath("//server/share/../x") == "//server/x", "simplify UNC");
    CHECK(isAbsolutePath("/x") && isAbsolutePath("C:/x") && isAbsolutePath("C:\\x") && isAbsolutePath("\\x") &&
              !isAbsolutePath("x/y") && !isAbsolutePath(""),
          "isAbsolutePath");
    CHECK(pathJoin("/a", "b") == "/a/b" && pathJoin("/a/", "b") == "/a/b" && pathJoin("", "b") == "b", "pathJoin");
    CHECK(getBaseDir("/a/b.txt") == "/a" && getBaseDir("/b") == "/" && getBaseDir("C:/x") == "C:/", "getBaseDir");
    CHECK(getFile("/a/b.txt") == "b.txt" && getExtension("x/y.tar.gz") == "gz" && getExtension("noext").empty(),
          "file/ext");

    // UTF-8 <-> UTF-16 (Win32 W APIs).
    std::string mixed = "a\xC3\xA9\xE0\xB6\xBB\xF0\x9F\x98\x80";  // a é ර 😀
    std::u16string u = utf8ToUtf16(mixed);
    CHECK(u.size() == 5 && u[0] == u'a' && u[1] == 0xE9 && u[2] == 0x0DBB && u[3] == 0xD83D && u[4] == 0xDE00,
          "utf8→utf16 incl. surrogate pair");
    CHECK(utf16ToUtf8(u) == mixed, "utf16→utf8 round trip");
    CHECK(isValidUtf8(mixed) && !isValidUtf8("\xC3") && !isValidUtf8("\xED\xA0\x80") && !isValidUtf8("\xC0\xAF"),
          "isValidUtf8 rejects truncated / surrogate / overlong");

    // Windows rules (Godot FileAccessWindows::is_path_invalid / fix_path).
    CHECK(isWindowsReservedPath("C:/x/CON") && isWindowsReservedPath("nul.txt") && isWindowsReservedPath("dir/com1") &&
              isWindowsReservedPath("lpt9.log") && isWindowsReservedPath("trailing.") &&
              isWindowsReservedPath("space ") && !isWindowsReservedPath("console.txt") &&
              !isWindowsReservedPath("com10") && !isWindowsReservedPath("C:/x/y"),
          "windows reserved names");
    CHECK(windowsLongPath("C:/a/../b/c.txt") == "\\\\?\\C:\\b\\c.txt", "long path drive");
    CHECK(windowsLongPath("//srv/share/x") == "\\\\?\\UNC\\srv\\share\\x", "long path UNC");
    CHECK(stripWindowsLongPrefix("\\\\?\\C:\\b") == "C:/b" && stripWindowsLongPrefix("\\\\?\\UNC\\s\\x") == "//s/x",
          "strip long prefix");

    // expand_path with injected env.
    std::map<std::string, std::string> env = {{"HOME", "/home/me"}, {"PROJ", "/p"}, {"A_1", "z"}};
    auto get = [&](const std::string& k) {
        auto it = env.find(k);
        return it == env.end() ? std::string() : it->second;
    };
    CHECK(expandPath("~/x", get) == "/home/me/x" && expandPath("~", get) == "/home/me", "expand ~");
    CHECK(expandPath("$PROJ/src/$A_1", get) == "/p/src/z", "expand vars");
    CHECK(expandPath("$NOPE/x", get) == "$NOPE/x" && expandPath("cost $5", get) == "cost $5", "unset vars verbatim");

    CHECK(isValidFilename("a.txt") && !isValidFilename("a/b") && !isValidFilename(" a") && !isValidFilename("a:b") &&
              !isValidFilename("..") && !isValidFilename(""),
          "isValidFilename");
    CHECK(uriFileDecode("/a%20b/%E0%B6%BB+x%2") == "/a b/\xE0\xB6\xBB+x%2", "uriFileDecode");
}

// ---------------------------------------------------------------------------
static void testHalf() {
    std::printf("[half floats]\n");
    using namespace fm::halfconv;
    CHECK(floatToHalf(1.0f) == 0x3C00 && floatToHalf(-2.0f) == 0xC000 && floatToHalf(0.0f) == 0, "half basics");
    CHECK(floatToHalf(65504.0f) == 0x7BFF && floatToHalf(1e6f) == 0x7C00, "half max / overflow→inf");
    CHECK(halfToFloat(0x3555) > 0.333f && halfToFloat(0x3555) < 0.3334f, "half 1/3");
    // Denormals: smallest half denormal 2^-24, and one in the middle.
    CHECK(floatToHalf(std::ldexp(1.0f, -24)) == 0x0001, "half min denormal");
    CHECK(floatToHalf(std::ldexp(1.0f, -15)) == 0x0200, "half mid denormal");
    CHECK(halfToFloat(0x0001) == std::ldexp(1.0f, -24), "denormal back");
    bool rt = true;
    for (std::uint32_t h = 0; h < 0x7C00; ++h)
        if (floatToHalf(halfToFloat(static_cast<std::uint16_t>(h))) != h) rt = false;
    CHECK(rt, "every finite positive half round-trips");
    CHECK(std::isnan(halfToFloat(floatToHalf(NAN))), "NaN stays NaN");
}

// ---------------------------------------------------------------------------
static void testFileAccessDisk(const std::string& dir) {
    std::printf("[FileAccess disk]\n");
    const std::string p = dir + "/data.bin";
    FileError err = FileError::FAILED;
    {
        Ref<FileAccess> f = FileAccess::open(p, FileAccess::WRITE, &err);
        CHECK(f && err == FileError::OK, "open WRITE");
        if (!f) return;
        f->store8(0xAB);
        f->store16(0x1234);
        f->store32(0xDEADBEEF);
        f->store64(0x0102030405060708ULL);
        f->storeFloat(1.5f);
        f->storeDouble(-2.25);
        f->storeHalf(0.5f);
        f->setBigEndian(true);
        f->store32(0x11223344);
        f->setBigEndian(false);
        f->storePascalString("pascal\xE0\xB6\xBB");
        f->storeLine("line one");
        f->storeCsvLine({"a", "b,c", "say \"hi\""});
        CHECK(f->getPath() == p, "getPath");
    }
    CHECK(FileAccess::exists(p), "exists after close");
    {
        Ref<FileAccess> f = FileAccess::open(p, FileAccess::READ, &err);
        CHECK(f && err == FileError::OK, "open READ");
        if (!f) return;
        CHECK(f->get8Bit() == 0xAB && f->get16Bit() == 0x1234 && f->get32Bit() == 0xDEADBEEF &&
                  f->get64Bit() == 0x0102030405060708ULL,
              "ints round trip");
        CHECK(f->getFloat() == 1.5f && f->getDouble() == -2.25 && f->getHalf() == 0.5f, "floats round trip");
        f->setBigEndian(true);
        CHECK(f->get32Bit() == 0x11223344, "big endian");
        f->setBigEndian(false);
        CHECK(f->getPascalString() == "pascal\xE0\xB6\xBB", "pascal string");
        CHECK(f->getLine() == "line one", "getLine");
        auto csv = f->getCsvLine();
        CHECK(csv.size() == 3 && csv[1] == "b,c" && csv[2] == "say \"hi\"", "CSV quoting round trip");
        CHECK(f->eofReached() || f->getPosition() == f->getLength(), "at end");
        std::uint8_t b;
        CHECK(!f->getBuffer(&b, 1), "read past end fails");
        CHECK(f->getError() == FileError::FAIL_EOF, "error is EOF");
    }
    // Missing file.
    Ref<FileAccess> missing = FileAccess::open(dir + "/nope/none.txt", FileAccess::READ, &err);
    CHECK(missing.isNull() && err == FileError::FILE_NOT_FOUND, "missing → FILE_NOT_FOUND");

    // READ_WRITE keeps content; WRITE_READ truncates (value 7, Godot order).
    {
        Ref<FileAccess> f = FileAccess::open(dir + "/rw.txt", FileAccess::WRITE_READ, &err);
        CHECK(f && err == FileError::OK, "WRITE_READ creates");
        if (f) {
            f->storeString("hello world");
            f->seek(0);
            CHECK(f->getAsUtf8String() == "hello world", "write→read switch without explicit flush");
            f->seek(6);
            f->storeString("WORLD");
            f->seek(0);
            CHECK(f->getLine() == "hello WORLD", "overwrite in place");
        }
    }
    {
        Ref<FileAccess> f = FileAccess::open(dir + "/rw.txt", FileAccess::READ_WRITE, &err);
        CHECK(f && f->getLength() == 11, "READ_WRITE keeps content");
        if (f) {
            f->seekEnd(0);
            f->storeString("!");
            CHECK(f->resize(5) == FileError::OK && f->getLength() == 5, "resize truncates");
        }
    }
    CHECK(slurp(dir + "/rw.txt") == "hello", "resized content on disk");

    // Partial reads.
    {
        Ref<FileAccess> f = FileAccess::open(dir + "/rw.txt", FileAccess::READ);
        std::uint8_t buf[16] = {0};
        CHECK(f && f->readBuffer(buf, 16) == 5 && std::memcmp(buf, "hello", 5) == 0, "readBuffer partial");
        if (f) {
            f->seek(1);
            auto v = f->getBufferVector(100);
            CHECK(v.size() == 4 && v[0] == 'e', "getBufferVector trims");
        }
    }

    // Static helpers.
    CHECK(FileAccess::getFileAsString(dir + "/rw.txt") == "hello", "getFileAsString");
    CHECK(FileAccess::getFileAsBytes(dir + "/rw.txt").size() == 5, "getFileAsBytes");
    CHECK(FileAccess::getMd5(dir + "/rw.txt") == hashing::md5Text("hello"), "getMd5");
    CHECK(FileAccess::getSha256(dir + "/rw.txt") == hashing::sha256Text("hello"), "getSha256");
    CHECK(FileAccess::getSize(dir + "/rw.txt") == 5, "getSize");
    CHECK(FileAccess::getModifiedTime(dir + "/rw.txt") > 1600000000ULL, "modified time is epoch seconds");
#if !defined(_WIN32)
    CHECK(FileAccess::setUnixPermissions(dir + "/rw.txt", 0640) == FileError::OK &&
              (FileAccess::getUnixPermissions(dir + "/rw.txt") & 0777) == 0640,
          "unix permissions");
    CHECK(FileAccess::getHiddenAttribute(dir + "/.hidden") || !FileAccess::exists(dir + "/.hidden"),
          "hidden attr (dot) query safe on missing");
#endif

    // Safe save (Godot backup_save; off by default like Godot): original stays
    // intact until close; no temp files left behind.
    CHECK(!FileAccess::isBackupSaveEnabled(), "backup save off by default");
    FileAccess::setBackupSave(true);
    {
        Ref<FileAccess> f = FileAccess::open(dir + "/rw.txt", FileAccess::WRITE);
        if (f) {
            f->storeString("replaced");
            CHECK(slurp(dir + "/rw.txt") == "hello", "safe save: original intact while writing");
        }
    }
    CHECK(slurp(dir + "/rw.txt") == "replaced", "safe save: replaced on close");
#if !defined(_WIN32)
    // Safe save through a symlink writes the target and keeps the link.
    ::symlink("rw.txt", (dir + "/rw_link").c_str());
    { Ref<FileAccess> f = FileAccess::open(dir + "/rw_link", FileAccess::WRITE); if (f) f->storeString("via link"); }
    struct stat lst = {};
    CHECK(::lstat((dir + "/rw_link").c_str(), &lst) == 0 && S_ISLNK(lst.st_mode) && slurp(dir + "/rw.txt") == "via link",
          "safe save keeps symlink, writes target");
    ::unlink((dir + "/rw_link").c_str());
#endif
    FileAccess::setBackupSave(false);
    {
        Ref<DirAccess> da = DirAccess::open(dir);
        bool tmpLeft = false;
        if (da) {
            da->setIncludeHidden(true);
            for (const auto& n : da->getFiles())
                if (n.find("tmp") != std::string::npos && n != "data.bin" && n != "rw.txt") tmpLeft = true;
        }
        CHECK(!tmpLeft, "no safe-save temp files left");
    }

    // createTemp: auto-deleted unless kept.
    std::string tmpPath;
    {
        Ref<FileAccess> t = FileAccess::createTemp(FileAccess::WRITE_READ, "fmtest", "dat");
        CHECK(t, "createTemp");
        if (t) {
            tmpPath = t->getPath();
            t->storeString("x");
            CHECK(FileAccess::exists(tmpPath) && path::getExtension(tmpPath) == "dat", "temp exists with ext");
        }
    }
    CHECK(!tmpPath.empty() && !FileAccess::exists(tmpPath), "temp removed on release");

    // Close-fail callback must not fire on success.
    int closeFails = 0;
    FileAccess::setFileCloseFailNotifyCallback([&](const std::string&) { ++closeFails; });
    { Ref<FileAccess> f = FileAccess::open(dir + "/cb.txt", FileAccess::WRITE); if (f) f->storeString("ok"); }
    CHECK(closeFails == 0, "no close-fail notify on success");
    FileAccess::setFileCloseFailNotifyCallback(nullptr);
}

static void testFileAccessPackAndMemory() {
    std::printf("[FileAccess pack/memory]\n");
    FileAccessPack pk(std::string("abcdef"));
    pk.seek(2);
    pk.storeString("XY");  // writes at position (old FM appended)
    pk.seek(0);
    CHECK(pk.getAsUtf8String() == "abXYef", "pack writes at current position");
    pk.seekEnd(0);
    pk.storeString("!");
    CHECK(pk.getLength() == 7, "pack grows at end");
    CHECK(pk.resize(3) == FileError::OK && pk.getLength() == 3, "pack resize");
    std::uint8_t b[8];
    pk.seek(1);
    CHECK(pk.readBuffer(b, 8) == 2, "pack partial read");

    FileAccessMemory mem;
    std::vector<std::uint8_t> zeros(4, 0);
    mem.storeBuffer(zeros.data(), 4);
    CHECK(mem.resize(10) == FileError::OK && mem.getLength() == 10, "memory resize grow");
    CHECK(mem.resize(2) == FileError::OK && mem.getLength() == 2 && mem.getPosition() <= 2, "memory resize shrink");
    CHECK(mem.resize(-1) == FileError::INVALID_PARAMETER, "memory resize negative");
}

// ---------------------------------------------------------------------------
static void testPipes() {
    std::printf("[FileAccessPipe]\n");
    CHECK(FileAccessPipe::pipePathFor("pipe://a/b", false) == "/tmp/a_b", "unix pipe path");
    CHECK(FileAccessPipe::pipePathFor("pipe://a/b", true) == "\\\\.\\pipe\\LOCAL\\a_b", "windows pipe path");
#if !defined(_WIN32)
    int fds[2];
    CHECK(::pipe(fds) == 0, "pipe()");
    {
        FileAccessPipe rd, wr;
        rd.openExisting(fds[0], -1, false);
        wr.openExisting(-1, fds[1], true);
        CHECK(rd.isOpen() && wr.isOpen(), "openExisting");
        std::uint8_t buf[16];
        CHECK(rd.readBuffer(buf, 16) == 0 && rd.getError() == FileError::OK, "non-blocking empty read is not an error");
        wr.storeString("ping\n");
        CHECK(rd.getLength() == 5, "FIONREAD length");
        CHECK(rd.getLine() == "ping", "getLine through pipe");
        wr.close();
        CHECK(rd.readBuffer(buf, 16) == 0 && rd.getError() == FileError::FAIL_EOF, "closed writer → EOF");
    }
    // SIGPIPE must not kill us when the reader is gone.
    CHECK(::pipe(fds) == 0, "pipe() 2");
    {
        FileAccessPipe wr;
        wr.openExisting(-1, fds[1], true);
        ::close(fds[0]);
        bool ok = wr.storeString("x");
        CHECK(!ok && wr.getError() == FileError::FAIL_WRITE, "write to closed pipe fails without SIGPIPE");
    }
    // Named FIFO round trip (two handles on the same FIFO, O_RDWR).
    std::string name = "pipe://fm_pipe_test_" + std::to_string(::getpid());
    {
        FileAccessPipe a;
        CHECK(a.openInternal(name, FileAccess::READ_WRITE), "named FIFO create");
        struct stat st = {};
        CHECK(::stat(a.getNativePath().c_str(), &st) == 0 && S_ISFIFO(st.st_mode), "FIFO exists");
        FileAccessPipe b;
        CHECK(b.openInternal(name, FileAccess::READ_WRITE), "named FIFO open existing");
        b.storeString("hey");
        std::uint8_t buf[8] = {0};
        CHECK(a.readBuffer(buf, 8) == 3 && std::memcmp(buf, "hey", 3) == 0, "FIFO data");
    }
    CHECK(::access(FileAccessPipe::pipePathFor(name).c_str(), F_OK) != 0, "creator unlinks FIFO");
#endif
}

// ---------------------------------------------------------------------------
static void testDirAccess(const std::string& root) {
    std::printf("[DirAccess]\n");
    DirAccess da;
    CHECK(!da.getCurrentDir().empty(), "starts at cwd");
    CHECK(da.changeDir(root) == DirAccess::OK && da.getCurrentDir() == root, "changeDir absolute");
    CHECK(da.changeDir("does_not_exist") == DirAccess::INVALID_PARAMETER && da.getCurrentDir() == root,
          "bad changeDir keeps dir");

    CHECK(da.makeDir("a") == DirAccess::OK, "makeDir");
    CHECK(da.makeDir("a") == DirAccess::ALREADY_EXISTS, "makeDir again → ALREADY_EXISTS");
    CHECK(da.makeDir("x/y/z") == DirAccess::CANT_CREATE, "makeDir missing parent → CANT_CREATE");
    CHECK(da.makeDirRecursive("a/b/c") == DirAccess::OK && da.dirExists("a/b/c"), "makeDirRecursive");
    CHECK(da.makeDirRecursive(root + "/a/b/c") == DirAccess::OK, "makeDirRecursive existing OK");
    CHECK(da.makeDirRecursive("rel/../norm/./x") == DirAccess::OK && da.dirExists("norm/x"), "recursive simplifies");

    CHECK(da.changeDir("a/b") == DirAccess::OK && da.getCurrentDir() == root + "/a/b", "changeDir relative");
    CHECK(da.changeDir("../..") == DirAccess::OK && da.getCurrentDir() == root, "changeDir .. simplified");

    { std::ofstream(root + "/a/f1.txt") << "one"; }
    { std::ofstream(root + "/a/.dot") << "h"; }
    { std::ofstream(root + "/a/b/f2.txt") << "two"; }
    da.changeDir("a");
    // Listing: Godot raw get_next includes . and ..; getNext filters.
    da.listDirBegin();
    int raw = 0, nav = 0;
    for (std::string n = da.getNextRaw(); !n.empty(); n = da.getNextRaw()) {
        ++raw;
        if (n == "." || n == "..") nav++;
        if (n == "b") CHECK(da.currentIsDir(), "b is dir");
        if (n == "f1.txt") CHECK(!da.currentIsDir() && !da.currentIsHidden(), "f1 is file, visible");
        if (n == ".dot") CHECK(da.currentIsHidden(), ".dot hidden");
    }
    CHECK(raw == 5 && nav == 2, "raw listing has . and ..");
    auto files = da.getFiles();
    CHECK(files.size() == 1 && files[0] == "f1.txt", "getFiles hides hidden by default");
    da.setIncludeHidden(true);
    files = da.getFiles();
    CHECK(files.size() == 2 && files[0] == ".dot", "getFiles with hidden, sorted");
    da.setIncludeHidden(false);
    CHECK(da.getDirectories() == std::vector<std::string>{"b"}, "getDirectories");
    CHECK(DirAccess::getFilesAt(root + "/a/b") == std::vector<std::string>{"f2.txt"}, "getFilesAt");

    CHECK(da.fileExists("f1.txt") && !da.fileExists("b") && da.dirExists("b") && !da.dirExists("f1.txt"),
          "exists queries");
    CHECK(da.isReadable("f1.txt") && da.isWritable("f1.txt"), "readable/writable");
#if !defined(_WIN32)
    ::chmod((root + "/a/f1.txt").c_str(), 0444);
    if (::geteuid() != 0) CHECK(!da.isWritable("f1.txt"), "isWritable honours permissions (old FM: exists)");
    ::chmod((root + "/a/f1.txt").c_str(), 0644);
#endif

    // copy with chmod
    CHECK(da.copy("f1.txt", "f1_copy.txt", 0600) == DirAccess::OK && slurp(root + "/a/f1_copy.txt") == "one",
          "copy");
#if !defined(_WIN32)
    CHECK((FileAccess::getUnixPermissions(root + "/a/f1_copy.txt") & 0777) == 0600, "copy applies chmod (old FM ignored)");
#endif
    CHECK(da.copy("f1.txt", "f1.txt") == DirAccess::INVALID_PARAMETER, "copy onto itself rejected");
    CHECK(da.copy("missing.txt", "z.txt") == DirAccess::NOT_FOUND, "copy missing → NOT_FOUND");

    // rename overwrites existing target, remove
    { std::ofstream(root + "/a/target.txt") << "old"; }
    CHECK(da.rename("f1_copy.txt", "target.txt") == DirAccess::OK && slurp(root + "/a/target.txt") == "one",
          "rename replaces existing");
    CHECK(da.rename("b", "b2") == DirAccess::OK && da.dirExists("b2"), "rename dir");
    CHECK(da.rename("b2/", "b") == DirAccess::OK, "rename trailing slash");
    CHECK(da.remove("target.txt") == DirAccess::OK && !da.fileExists("target.txt"), "remove file");
    CHECK(da.remove("target.txt") == DirAccess::FAILED, "remove missing fails");
    std::vector<std::string> removed;
    DirAccess::setRemoveNotificationFunc([&](const std::string& p) { removed.push_back(p); });
    da.makeDir("empty");
    CHECK(da.remove("empty") == DirAccess::OK && removed.size() == 1 && removed[0] == root + "/a/empty",
          "remove dir + notification");
    DirAccess::setRemoveNotificationFunc(nullptr);
    CHECK(da.remove("b") == DirAccess::FAILED, "remove non-empty dir fails");

#if !defined(_WIN32)
    // Links
    CHECK(da.createLink("b", "blink") == DirAccess::OK, "createLink relative");
    CHECK(da.isLink("blink") && !da.isLink("b"), "isLink");
    CHECK(da.readLink("blink") == "b", "readLink keeps relative target");
    da.listDirBegin();
    for (std::string n = da.getNextRaw(); !n.empty(); n = da.getNextRaw())
        if (n == "blink") CHECK(da.currentIsDir(), "DT_LNK resolved via stat");
    da.listDirEnd();
    CHECK(da.isEquivalent("blink", "b") && !da.isEquivalent("b", "f1.txt"), "isEquivalent dev/ino");
    CHECK(da.isEquivalent("nope1", "nope1") && !da.isEquivalent("nope1", "nope2"), "isEquivalent fallback");
    CHECK(da.remove("blink") == DirAccess::OK && da.dirExists("b") && da.fileExists("b/f2.txt"),
          "remove link leaves target");
    std::string longTarget(600, 'q');
    CHECK(::symlink(longTarget.c_str(), (root + "/a/longlink").c_str()) == 0 && da.readLink("longlink") == longTarget,
          "readLink grows buffer");
    da.remove("longlink");
#endif

    CHECK(da.getSpaceLeft() > 0, "space left");
#if defined(__linux__)
    CHECK(!da.getFilesystemType().empty(), "filesystem type known");
    CHECK(DirAccess::filesystemNameForMagic(0xef53) == "EXTFS" && DirAccess::filesystemNameForMagic(0x01021994) == "TMPFS" &&
              DirAccess::filesystemNameForMagic(0x794c7630) == "OVERLAYFS" && DirAccess::filesystemNameForMagic(1).empty(),
          "fs magic table");
#endif
    (void)da.isCaseSensitive(".");

    // copyDir (with link recreation) + erase
#if !defined(_WIN32)
    ::symlink("f2.txt", (root + "/a/b/f2link").c_str());
    ::symlink("..", (root + "/a/b/up").c_str());  // cycle when followed
#endif
    CHECK(da.copyDir(root + "/a", root + "/copy", -1, true) == DirAccess::OK, "copyDir copyLinks");
    CHECK(slurp(root + "/copy/b/f2.txt") == "two" && slurp(root + "/copy/f1.txt") == "one", "copyDir content");
#if !defined(_WIN32)
    CHECK(da.isLink(root + "/copy/b/f2link") && da.readLink(root + "/copy/b/f2link") == "f2.txt", "copyDir recreated link");
    CHECK(da.copyDir(root + "/a", root + "/copy2", -1, false) == DirAccess::OK, "copyDir following links terminates (cycle guard)");
#endif
    CHECK(da.getCurrentDir() == root + "/a", "copyDir leaves current dir untouched");
    Ref<DirAccess> c = DirAccess::open(root + "/copy");
    CHECK(c && c->eraseContentsRecursive() == DirAccess::OK, "eraseContentsRecursive");
    CHECK(c && c->getFiles().empty() && c->getDirectories().empty(), "erased (incl. hidden)");
    CHECK(DirAccess::dirExistsAbsolute(root + "/a/b") && da.fileExists("b/f2.txt"), "erase didn't follow links out");

    // open / exists / create_temp
    DirAccess::Error e = DirAccess::OK;
    CHECK(DirAccess::open(root + "/nope", &e).isNull() && e == DirAccess::INVALID_PARAMETER, "open missing");
    CHECK(DirAccess::exists(root) && !DirAccess::exists(root + "/a/f1.txt"), "exists = changeDir works");
    std::string tmp;
    {
        Ref<DirAccess> t = DirAccess::createTemp("fm drivers", false, &e);  // space is valid inside
        CHECK(t && e == DirAccess::OK && t->isTemp(), "createTemp");
        if (t) {
            tmp = t->getCurrentDir();
            t->makeDir("inner");
            std::ofstream(tmp + "/inner/x.txt") << "x";
        }
    }
    CHECK(!tmp.empty() && !DirAccess::dirExistsAbsolute(tmp), "temp dir deleted recursively");
    CHECK(DirAccess::createTemp("bad/prefix", false, &e).isNull() && e == DirAccess::BAD_PATH, "createTemp bad prefix");
    {
        Ref<DirAccess> t = DirAccess::createTemp("keep", true);
        if (t) {
            tmp = t->getCurrentDir();
        }
    }
    CHECK(DirAccess::dirExistsAbsolute(tmp), "kept temp survives");
    DirAccess::removeAbsolute(tmp);

    // Root sandbox
    DirAccess sb;
    sb.setRoot(root + "/a", "res://");
    CHECK(sb.getCurrentDir() == "res://", "sandbox root string");
    CHECK(sb.changeDir("res://b") == DirAccess::OK && sb.getCurrentDir() == "res://b", "sandbox res:// path");
    CHECK(sb.changeDir("../..") == DirAccess::INVALID_PARAMETER || sb.getCurrentDir().rfind("res://", 0) == 0,
          "cannot leave sandbox via ..");
#if !defined(_WIN32)
    ::symlink(root.c_str(), (root + "/a/escape").c_str());
    CHECK(sb.changeDir("res://escape") == DirAccess::INVALID_PARAMETER, "cannot escape sandbox via symlink");
#endif
    CHECK(sb.fileExists("res://f1.txt"), "sandbox file query");

    // Drives
    CHECK(DirAccess::isUserMount("/dev/sdb1", "/media/usb") && !DirAccess::isUserMount("tmpfs", "/mnt/x") &&
              !DirAccess::isUserMount("/dev/sda1", "/boot"),
          "mount filter");
    CHECK(DirAccess::parseGtkBookmark("file:///home/me/My%20Docs Docs\n") == "/home/me/My Docs" &&
              DirAccess::parseGtkBookmark("sftp://x").empty(),
          "gtk bookmark parse");
    CHECK(DirAccess::parseXdgUserDir("# c\nXDG_DESKTOP_DIR=\"$HOME/Desk top\"\nXDG_MUSIC_DIR=\"/m\"\n", "DESKTOP",
                                     "/home/me") == "/home/me/Desk top",
          "xdg user dir parse");
    int dc = da.getDriveCount();
    CHECK(dc >= 1 && da.getDrive(0) == "/" && da.getDrive(dc) == "", "drives start with / ");
    CHECK(da.getCurrentDrive() >= 0 && da.getCurrentDrive() < dc, "current drive index");
    CHECK(da.drivesAreShortcuts(), "unix drives are shortcuts");

    // Windows-only path semantics that are pure string logic.
    DirAccess w;
    CHECK(w.fixPath("/x/./y/../z") == "/x/z", "fixPath simplifies");
}

int main() {
#if defined(_WIN32)
    std::string base = DirAccess::tempPath() + "/fm_drivers_os_test";
#else
    std::string base = "/tmp/fm_drivers_os_test_" + std::to_string(::getpid());
#endif
    DirAccess::makeDirRecursiveAbsolute(base + "/files");
    DirAccess::makeDirRecursiveAbsolute(base + "/dirs");

    testHashing();
    testPlatformPath();
    testHalf();
    testFileAccessDisk(base + "/files");
    testFileAccessPackAndMemory();
    testPipes();
    testDirAccess(base + "/dirs");

    {
        Ref<DirAccess> d = DirAccess::open(base);
        if (d) d->eraseContentsRecursive();
        DirAccess::removeAbsolute(base);
    }
    std::printf("\ndrivers_os test: %d passed, %d failed\n", gPassed, gFailed);
    return gFailed == 0 ? 0 : 1;
}
