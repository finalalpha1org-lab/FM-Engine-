// FM Engine test: LuaBridge + BulletBackend stub modes.
//
// Both subsystems are opt-in (-DFM_ENABLE_LUA / -DFM_ENABLE_BULLET). This
// test verifies the stub behavior: the engine builds and fails safely
// without the optional dependencies, and reports availability correctly.
#include <physics/BulletBackend.h>
#include <scripting/LuaBridge.h>

#include <cstdio>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

static void testLuaBridgeStub() {
    fm::LuaBridge& bridge = fm::LuaBridge::instance();

#if defined(FM_ENABLE_LUA)
    CHECK(fm::LuaBridge::isAvailable(), "lua available when compiled in");
    std::string error;
    CHECK(bridge.open(&error), "lua state opens");
    CHECK(bridge.isOpen(), "state open");
    CHECK(bridge.run("fm.log('hello from lua')"), "lua snippet runs");
    CHECK(bridge.run("error('boom')", &error) == false, "lua error reported");
    CHECK(!error.empty(), "error message captured");
    bridge.close();
    CHECK(!bridge.isOpen(), "state closed");
#else
    // Stub mode: reports unavailable and fails safely.
    CHECK(!fm::LuaBridge::isAvailable(), "lua unavailable without FM_ENABLE_LUA");
    CHECK(!bridge.isOpen(), "stub state not open");
    std::string error;
    CHECK(!bridge.open(&error), "stub open fails");
    CHECK(!error.empty(), "stub open reports reason");
    CHECK(!bridge.run("print('x')", &error), "stub run fails");
    CHECK(!bridge.runFile("/tmp/nonexistent.lua", &error), "stub runFile fails");
    CHECK(bridge.state() == nullptr, "stub state is null");
#endif
}

static void testBulletBackendStub() {
#if defined(FM_ENABLE_BULLET)
    CHECK(fm::BulletBackend::isAvailable(), "bullet available when compiled in");
    fm::Vec3 gravity(0.0f, -9.81f, 0.0f);
    auto world = fm::BulletBackend::createWorld(gravity);
    CHECK(world != nullptr, "bullet world created");
    fm::BulletBackend::step(world.get(), 1.0f / 60.0f);
    fm::Collider collider;
    collider.type = fm::Collider::Type::Sphere;
    collider.radius = 0.5f;
    void* shape = fm::BulletBackend::shapeFromCollider(collider);
    CHECK(shape != nullptr, "sphere shape created");
#else
    // Stub mode: reports unavailable and fails safely.
    CHECK(!fm::BulletBackend::isAvailable(),
          "bullet unavailable without FM_ENABLE_BULLET");
    CHECK(fm::BulletBackend::createWorld(fm::Vec3(0, -9.81f, 0)) == nullptr,
          "stub world creation fails");
    fm::Collider collider;
    collider.type = fm::Collider::Type::Box;
    CHECK(fm::BulletBackend::shapeFromCollider(collider) == nullptr,
          "stub shape creation fails");
    fm::BulletBackend::step(nullptr, 0.016f); // must be a safe no-op
#endif
}

int main() {
    testLuaBridgeStub();
    testBulletBackendStub();
    std::printf("\nLuaBridge + BulletBackend test: %d passed, %d failed\n",
                gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
