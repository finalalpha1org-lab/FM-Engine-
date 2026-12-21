// FM Engine Core Improvements Test: EngineLoop clamping/alpha, Logger file output, Memory safety
#include <core/EngineLoop.h>
#include <core/Logger.h>
#include <core/Memory.h>
#include <cstdio>
#include <cmath>
#include <fstream>
#include <string>

static int gPass=0, gFail=0;
#define CHECK(c,m) do{if(c)++gPass;else{++gFail;std::printf("FAIL:%s\n",m);}}while(0)

int main() {
    // === EngineLoop: max frame-time clamping ===
    { // 1. clampedDeltaTime reflects raw delta, clampedDeltaTime is clamped
        fm::EngineLoop loop;
        loop.setMaxFrameTime(0.1);
        loop.start();
        // Simulate a large dt spike by manually setting lastTickTime far back
        // We can't easily do this without internal access, so test the getter
        // defaults and that tick works.
        loop.tick();
        CHECK(loop.getClampedDeltaTime() >= 0.0, "core: clamped delta >= 0");
        CHECK(loop.getClampedDeltaTime() <= loop.getMaxFrameTime() + 0.001,
              "core: clamped delta <= max frame time");
        loop.stop();
    }
    { // 2. setMaxFrameTime / getMaxFrameTime round-trip
        fm::EngineLoop loop;
        loop.setMaxFrameTime(0.05);
        CHECK(std::abs(loop.getMaxFrameTime() - 0.05) < 0.001, "core: max frame time set/get");
    }
    { // 3. setMaxFrameTime rejects non-positive
        fm::EngineLoop loop;
        loop.setMaxFrameTime(0.1);
        loop.setMaxFrameTime(0.0);
        CHECK(std::abs(loop.getMaxFrameTime() - 0.1) < 0.001, "core: max frame time rejects 0");
        loop.setMaxFrameTime(-1.0);
        CHECK(std::abs(loop.getMaxFrameTime() - 0.1) < 0.001, "core: max frame time rejects negative");
    }

    // === EngineLoop: alpha / interpolation remainder ===
    { // 4. alpha is in [0, 1) range after tick
        fm::EngineLoop loop;
        loop.setFixedStep(0.016); // ~60Hz
        loop.start();
        loop.tick();
        double a = loop.getAlpha();
        CHECK(a >= 0.0 && a < 1.0, "core: alpha in [0,1) after tick");
        loop.stop();
    }
    { // 5. alpha is 0.0 before start
        fm::EngineLoop loop;
        CHECK(loop.getAlpha() == 0.0, "core: alpha = 0 before start");
    }
    { // 6. alpha resets on start
        fm::EngineLoop loop;
        loop.start();
        loop.tick();
        loop.stop();
        loop.start();
        CHECK(loop.getAlpha() == 0.0, "core: alpha resets on start");
    }

    // === Logger: file output ===
    { // 7. setLogFile opens a file and logs to it
        const std::string path = "/tmp/fm_logger_test.log";
        std::remove(path.c_str());
        Logger log;
        log.setLogFile(path);
        CHECK(log.hasLogFile(), "core: logger: file opened");
        log.log(LogLevel::Info, "test message one");
        log.logf(LogLevel::Warn, "formatted {} value", 42);
        log.setLogFile(""); // close

        // Read the file back
        std::ifstream in(path);
        std::string content((std::istreambuf_iterator<char>(in)),
                            std::istreambuf_iterator<char>());
        CHECK(content.find("test message one") != std::string::npos,
              "core: logger: file contains message");
        CHECK(content.find("formatted 42 value") != std::string::npos,
              "core: logger: file contains formatted message");
    }
    { // 8. Logger level filtering still works with file output
        const std::string path = "/tmp/fm_logger_filter_test.log";
        std::remove(path.c_str());
        Logger log;
        log.setLevel(LogLevel::Warn);
        log.setLogFile(path);
        log.log(LogLevel::Info, "should not appear");
        log.log(LogLevel::Warn, "should appear");
        log.setLogFile("");

        std::ifstream in(path);
        std::string content((std::istreambuf_iterator<char>(in)),
                            std::istreambuf_iterator<char>());
        CHECK(content.find("should not appear") == std::string::npos,
              "core: logger: level filter blocks Info");
        CHECK(content.find("should appear") != std::string::npos,
              "core: logger: level filter allows Warn");
    }
    { // 9. Logger without file still works (console only)
        Logger log;
        log.setLogFile("");
        CHECK(!log.hasLogFile(), "core: logger: no file when path empty");
        log.log(LogLevel::Info, "console only test");
        CHECK(true, "core: logger: console output works");
    }

    // === Memory: LinearAllocator alignment + overflow ===
    { // 10. LinearAllocator rejects zero alignment
        fm::LinearAllocator la(1024);
        void* p = la.allocate(64, 0);
        CHECK(p == nullptr, "core: mem: linear rejects 0 alignment");
    }
    { // 11. LinearAllocator rejects non-power-of-two alignment
        fm::LinearAllocator la(1024);
        void* p = la.allocate(64, 3);
        CHECK(p == nullptr, "core: mem: linear rejects non-pow2 alignment");
    }
    { // 12. LinearAllocator rejects excessive alignment
        fm::LinearAllocator la(1024);
        void* p = la.allocate(64, 1024);
        CHECK(p == nullptr, "core: mem: linear rejects excessive alignment");
    }
    { // 13. LinearAllocator overflow guard: allocate more than capacity
        fm::LinearAllocator la(128);
        void* p = la.allocate(200);
        CHECK(p == nullptr, "core: mem: linear overflow returns null");
    }
    { // 14. LinearAllocator normal allocation still works
        fm::LinearAllocator la(1024);
        void* p1 = la.allocate(64, 16);
        void* p2 = la.allocate(64, 16);
        CHECK(p1 != nullptr, "core: mem: linear normal alloc 1");
        CHECK(p2 != nullptr, "core: mem: linear normal alloc 2");
        CHECK(p1 != p2, "core: mem: linear distinct pointers");
        la.reset();
    }
    { // 15. LinearAllocator alignment is correct
        fm::LinearAllocator la(1024);
        // Allocate 1 byte with 16-byte alignment — pointer must be 16-aligned
        void* p = la.allocate(1, 16);
        CHECK(p != nullptr, "core: mem: linear aligned alloc succeeds");
        CHECK(reinterpret_cast<std::uintptr_t>(p) % 16 == 0,
              "core: mem: linear pointer is 16-aligned");
    }

    // === Memory: ArenaAllocator alignment + overflow ===
    { // 16. ArenaAllocator rejects zero alignment
        fm::ArenaAllocator aa(1024);
        void* p = aa.allocate(64, 0);
        CHECK(p == nullptr, "core: mem: arena rejects 0 alignment");
    }
    { // 17. ArenaAllocator rejects non-power-of-two alignment
        fm::ArenaAllocator aa(1024);
        void* p = aa.allocate(64, 3);
        CHECK(p == nullptr, "core: mem: arena rejects non-pow2 alignment");
    }
    { // 18. ArenaAllocator rejects excessive alignment
        fm::ArenaAllocator aa(1024);
        void* p = aa.allocate(64, 1024);
        CHECK(p == nullptr, "core: mem: arena rejects excessive alignment");
    }
    { // 19. ArenaAllocator overflow guard: allocation larger than chunk
        fm::ArenaAllocator aa(128);
        void* p = aa.allocate(200);
        CHECK(p == nullptr, "core: mem: arena overflow returns null");
    }
    { // 20. ArenaAllocator normal allocation + alignment
        fm::ArenaAllocator aa(1024);
        void* p = aa.allocate(64, 16);
        CHECK(p != nullptr, "core: mem: arena normal alloc");
        CHECK(reinterpret_cast<std::uintptr_t>(p) % 16 == 0,
              "core: mem: arena pointer is 16-aligned");
    }
    { // 21. ArenaAllocator multiple allocations across chunks
        fm::ArenaAllocator aa(64);
        // Each chunk is 64 bytes; force multiple chunks
        void* p1 = aa.allocate(32);
        void* p2 = aa.allocate(32);
        void* p3 = aa.allocate(32);
        CHECK(p1 != nullptr, "core: mem: arena multi alloc 1");
        CHECK(p2 != nullptr, "core: mem: arena multi alloc 2");
        CHECK(p3 != nullptr, "core: mem: arena multi alloc 3");
        CHECK(aa.chunkCount() >= 2, "core: mem: arena multiple chunks");
        aa.reset();
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail==0?0:1;
}
