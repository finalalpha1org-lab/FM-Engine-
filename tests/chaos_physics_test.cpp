// ============================================================================
// FM Engine — Chaos Physics System Tests (Step 31kk)
// ----------------------------------------------------------------------------
// Tests for FracturedMesh, Damageable, Fragment, ChaosCloth,
// ChaosDestructionVolume, and ChaosSimulationManager.
//
// License: MIT / FM Engine.
// ============================================================================
#include "physics/ChaosPhysics.h"

#include <cmath>
#include <iostream>
#include <cstdio>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _a = (a), _b = (b); \
    if (std::fabs(_a - _b) < (eps)) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s (%.4f) vs %s (%.4f)\n", __FILE__, __LINE__, #a, _a, #b, _b); } \
} while(0)

using namespace fm;

static void resetMgr(ChaosSimulationManager& mgr) {
    mgr.reset();
}

// ============================================================================
// Test: fracture pattern names
// ============================================================================
static void test_fracture_pattern_names() {
    CHECK(std::string(fracturePatternName(FracturePattern::None)) == "None");
    CHECK(std::string(fracturePatternName(FracturePattern::Voxel)) == "Voxel");
    CHECK(std::string(fracturePatternName(FracturePattern::Voronoi)) == "Voronoi");
    CHECK(std::string(fracturePatternName(FracturePattern::Random)) == "Random");
    CHECK(std::string(fracturePatternName(FracturePattern::Convex)) == "Convex");
}

// ============================================================================
// Test: Damageable
// ============================================================================
static void test_damageable() {
    Damageable d(100.0f);
    CHECK_NEAR(d.health, 100.0f, 0.001f);
    CHECK_NEAR(d.maxHealth, 100.0f, 0.001f);
    CHECK(!d.destroyed);
    CHECK(d.damageable);

    // Apply damage but not enough to destroy.
    CHECK(!d.applyDamage(40.0f));
    CHECK_NEAR(d.health, 60.0f, 0.001f);
    CHECK(!d.destroyed);
    CHECK_NEAR(d.damagePercent(), 0.6f, 0.001f);

    // Apply damage to destroy.
    CHECK(d.applyDamage(60.0f));
    CHECK(d.destroyed);
    CHECK_NEAR(d.health, 0.0f, 0.001f);

    // Further damage has no effect.
    CHECK(!d.applyDamage(10.0f));
    CHECK_NEAR(d.health, 0.0f, 0.001f);

    // Reset.
    d.reset();
    CHECK_NEAR(d.health, 100.0f, 0.001f);
    CHECK(!d.destroyed);
    CHECK_NEAR(d.damagePercent(), 1.0f, 0.001f);

    // Zero/negative damage.
    CHECK(!d.applyDamage(0.0f));
    CHECK(!d.applyDamage(-5.0f));
    CHECK_NEAR(d.health, 100.0f, 0.001f);
}

// ============================================================================
// Test: FracturedMesh basic
// ============================================================================
static void test_mesh_basic() {
    FracturedMesh mesh("test", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));
    CHECK(mesh.isActive());
    CHECK(!mesh.isDestroyed());
    CHECK(!mesh.hasFragments());
    CHECK(mesh.fragmentCount() == 0);

    std::vector<Vec3> verts = {
        Vec3(-1, -1, -1), Vec3(1, -1, -1), Vec3(1, 1, -1),
        Vec3(-1, 1, -1), Vec3(-1, -1, 1), Vec3(1, -1, 1),
        Vec3(1, 1, 1), Vec3(-1, 1, 1)
    };
    mesh.setGeometry(verts, AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));
    CHECK(mesh.vertices().size() == 8);

    // Fracture with None pattern — single fragment.
    FractureOptions opts(FracturePattern::None);
    mesh.setFractureOptions(opts);
    std::size_t n = mesh.fracture();
    CHECK(n == 1);
    CHECK(mesh.hasFragments());
    CHECK(mesh.fragmentCount() == 1);
}

// ============================================================================
// Test: voxel fracture
// ============================================================================
static void test_voxel_fracture() {
    FracturedMesh mesh("voxel", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(2, 2, 2)));
    std::vector<Vec3> verts = {
        Vec3(-2, -2, -2), Vec3(2, -2, -2), Vec3(2, 2, -2),
        Vec3(-2, 2, -2), Vec3(-2, -2, 2), Vec3(2, -2, 2),
        Vec3(2, 2, 2), Vec3(-2, 2, 2)
    };
    mesh.setGeometry(verts, AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(2, 2, 2)));

    FractureOptions opts(FracturePattern::Voxel);
    opts.minShardSize = 1.0f;
    opts.maxFragments = 8;
    mesh.setFractureOptions(opts);

    std::size_t n = mesh.fracture();
    CHECK(n > 1);
    CHECK(n <= 8);
    CHECK(mesh.hasFragments());

    // All fragments should have valid positions and bounds.
    for (const auto& f : mesh.fragments()) {
        CHECK(f.mass > 0.0f);
        CHECK(f.invMass > 0.0f);
        CHECK(f.radius > 0.0f);
    }
}

// ============================================================================
// Test: voronoi fracture
// ============================================================================
static void test_voronoi_fracture() {
    FracturedMesh mesh("voronoi", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));
    std::vector<Vec3> verts = {
        Vec3(-1, -1, -1), Vec3(1, -1, -1), Vec3(1, 1, -1),
        Vec3(-1, 1, -1), Vec3(-1, -1, 1), Vec3(1, -1, 1),
        Vec3(1, 1, 1), Vec3(-1, 1, 1)
    };
    mesh.setGeometry(verts, AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));

    FractureOptions opts(FracturePattern::Voronoi);
    opts.maxFragments = 16;
    mesh.setFractureOptions(opts);

    std::size_t n = mesh.fracture();
    CHECK(n > 1);
    CHECK(n <= 16);
    CHECK(mesh.hasFragments());
}

// ============================================================================
// Test: random fracture
// ============================================================================
static void test_random_fracture() {
    FracturedMesh mesh("random", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));
    std::vector<Vec3> verts = {
        Vec3(-1, -1, -1), Vec3(1, -1, -1), Vec3(1, 1, -1),
        Vec3(-1, 1, -1), Vec3(-1, -1, 1), Vec3(1, -1, 1),
        Vec3(1, 1, 1), Vec3(-1, 1, 1)
    };
    mesh.setGeometry(verts, AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));

    FractureOptions opts(FracturePattern::Random);
    opts.maxFragments = 8;
    mesh.setFractureOptions(opts);

    std::size_t n = mesh.fracture();
    CHECK(n > 1);
    CHECK(n <= 8);
}

// ============================================================================
// Test: convex fracture
// ============================================================================
static void test_convex_fracture() {
    FracturedMesh mesh("convex", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(2, 2, 2)));
    std::vector<Vec3> verts = {
        Vec3(-2, -2, -2), Vec3(2, -2, -2), Vec3(2, 2, -2),
        Vec3(-2, 2, -2), Vec3(-2, -2, 2), Vec3(2, -2, 2),
        Vec3(2, 2, 2), Vec3(-2, 2, 2)
    };
    mesh.setGeometry(verts, AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(2, 2, 2)));

    FractureOptions opts(FracturePattern::Convex);
    opts.maxFragments = 8;
    mesh.setFractureOptions(opts);

    std::size_t n = mesh.fracture();
    CHECK(n > 1);
    CHECK(n <= 8);
}

// ============================================================================
// Test: fracture already-destroyed mesh
// ============================================================================
static void test_fracture_destroyed() {
    FracturedMesh mesh("dead", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));
    std::vector<Vec3> verts = { Vec3(0, 0, 0), Vec3(1, 0, 0), Vec3(0, 1, 0) };
    mesh.setGeometry(verts, AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));

    mesh.applyDamage(100.0f);
    CHECK(mesh.isDestroyed());

    // Fracture on destroyed mesh produces fragments (destruction triggers fracture).
    FractureOptions opts(FracturePattern::None);
    mesh.setFractureOptions(opts);
    std::size_t n = mesh.fracture();
    CHECK(n == 1);
    CHECK(mesh.hasFragments());
}

// ============================================================================
// Test: fragment integration
// ============================================================================
static void test_fragment_integration() {
    FracturedMesh mesh("int", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));
    std::vector<Vec3> verts = { Vec3(0, 0, 0) };
    mesh.setGeometry(verts, AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));

    FractureOptions opts(FracturePattern::None);
    mesh.setFractureOptions(opts);
    mesh.fracture();

    CHECK(mesh.fragmentCount() == 1);
    auto& frag = mesh.mutableFragments()[0];
    CHECK_NEAR(frag.position.y, 0.0f, 0.001f);

    // Apply gravity for 1 second.
    mesh.integrateFragments(Vec3(0, -9.81f, 0), 1.0f);

    // The fragment should have moved downward.
    CHECK(frag.position.y < 0.0f);
    CHECK(frag.velocity.y < 0.0f);
}

// ============================================================================
// Test: fragment impulse
// ============================================================================
static void test_fragment_impulse() {
    Fragment f;
    f.mass = 2.0f;
    f.invMass = 0.5f;
    f.velocity = Vec3(0, 0, 0);

    f.applyImpulse(Vec3(10, 0, 0));
    CHECK_NEAR(f.velocity.x, 5.0f, 0.001f);
}

// ============================================================================
// Test: fragment bounds
// ============================================================================
static void test_fragment_bounds() {
    FracturedMesh mesh("fb", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));
    std::vector<Vec3> verts = { Vec3(0, 0, 0) };
    mesh.setGeometry(verts, AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));

    FractureOptions opts(FracturePattern::None);
    mesh.setFractureOptions(opts);
    mesh.fracture();

    AABB fb = mesh.fragmentBounds();
    CHECK(fb.min.x <= 0.0f);
    CHECK(fb.max.x >= 0.0f);
}

// ============================================================================
// Test: Cloth creation
// ============================================================================
static void test_cloth_grid() {
    ChaosCloth cloth = ChaosCloth::createGrid("cloth", 5, 5, 1.0f);
    CHECK(cloth.particleCount() == 25);
    CHECK(cloth.constraintCount() > 0);

    // Top row should be pinned.
    for (int x = 0; x < 5; ++x) {
        CHECK(cloth.particles[x].pinned);
        CHECK_NEAR(cloth.particles[x].invMass, 0.0f, 0.001f);
    }
    // Other particles should not be pinned.
    CHECK(!cloth.particles[5].pinned);
}

// ============================================================================
// Test: Cloth stepping (no tearing)
// ============================================================================
static void test_cloth_step() {
    ChaosCloth cloth = ChaosCloth::createGrid("cloth", 5, 5, 1.0f, 10.0f);
    cloth.enableTearing = false;
    cloth.stiffness = 1.0f;
    cloth.damping = 0.0f;

    Vec3 startY = cloth.particles[10].position; // middle particle
    std::size_t torn = cloth.step(0.016f, Vec3(0, -9.81f, 0));
    CHECK(torn == 0);

    // Middle particle should have moved down (gravity).
    CHECK(cloth.particles[10].position.y < startY.y);
    CHECK(cloth.activeConstraints() == cloth.constraintCount());
}

// ============================================================================
// Test: Cloth tearing
// ============================================================================
static void test_cloth_tearing() {
    ChaosCloth cloth = ChaosCloth::createGrid("tear", 3, 3, 1.0f, 5.0f);
    cloth.enableTearing = true;
    cloth.tearThreshold = 0.01f; // Very low — tears immediately
    cloth.stiffness = 1.0f;
    cloth.damping = 0.0f;

    // Apply a large gravity for many steps — should tear.
    std::size_t totalTorn = 0;
    for (int i = 0; i < 100; ++i) {
        totalTorn += cloth.step(0.016f, Vec3(0, -50.0f, 0));
    }
    CHECK(totalTorn > 0);
    CHECK(cloth.activeConstraints() < cloth.constraintCount());
}

// ============================================================================
// Test: Destruction volume
// ============================================================================
static void test_destruction_volume() {
    FracturedMesh mesh("dv", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));
    std::vector<Vec3> verts = { Vec3(0, 0, 0) };
    mesh.setGeometry(verts, AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));

    FractureOptions opts(FracturePattern::Voronoi);
    opts.maxFragments = 8;
    mesh.setFractureOptions(opts);

    ChaosDestructionVolume vol("vol", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(2, 2, 2)));
    vol.damagePerSecond = 100.0f;
    vol.maxDamage = 100.0f;

    // Overlap check.
    CHECK(vol.overlaps(mesh.bounds()));

    // Apply damage for 1 second — should destroy.
    float dmg = vol.applyToMesh(mesh, 1.0f);
    CHECK(dmg > 0.0f);
    CHECK(mesh.isDestroyed());
    CHECK(mesh.hasFragments());

    // Volume exhausted.
    float dmg2 = vol.applyToMesh(mesh, 1.0f);
    CHECK(dmg2 == 0.0f);
}

// ============================================================================
// Test: Destruction volume no overlap
// ============================================================================
static void test_destruction_volume_no_overlap() {
    FracturedMesh mesh("far", AABB::fromCenterHalf(Vec3(100, 0, 0), Vec3(1, 1, 1)));
    std::vector<Vec3> verts = { Vec3(0, 0, 0) };
    mesh.setGeometry(verts, AABB::fromCenterHalf(Vec3(100, 0, 0), Vec3(1, 1, 1)));

    ChaosDestructionVolume vol("vol", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(2, 2, 2)));
    CHECK(!vol.overlaps(mesh.bounds()));

    float dmg = vol.applyToMesh(mesh, 1.0f);
    CHECK(dmg == 0.0f);
    CHECK(!mesh.isDestroyed());
}

// ============================================================================
// Test: Manager mesh management
// ============================================================================
static void test_manager_meshes() {
    ChaosSimulationManager mgr;
    CHECK(mgr.meshCount() == 0);

    FracturedMesh mesh("m1", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));
    std::uint32_t id = mgr.addMesh(mesh);
    CHECK(mgr.meshCount() == 1);
    CHECK(mgr.getMesh(id) != nullptr);
    CHECK(mgr.getMesh(id)->name() == "m1");

    // Remove.
    CHECK(mgr.removeMesh(id));
    CHECK(mgr.meshCount() == 0);
    CHECK(mgr.getMesh(id) == nullptr);
    CHECK(!mgr.removeMesh(id));
}

// ============================================================================
// Test: Manager cloth management
// ============================================================================
static void test_manager_cloth() {
    ChaosSimulationManager mgr;
    CHECK(mgr.clothCount() == 0);

    ChaosCloth cloth = ChaosCloth::createGrid("c1", 3, 3);
    std::uint32_t id = mgr.addCloth(cloth);
    CHECK(mgr.clothCount() == 1);
    CHECK(mgr.getCloth(id) != nullptr);
    CHECK(mgr.getCloth(id)->name == "c1");

    CHECK(mgr.removeCloth(id));
    CHECK(mgr.clothCount() == 0);
}

// ============================================================================
// Test: Manager volume management
// ============================================================================
static void test_manager_volumes() {
    ChaosSimulationManager mgr;
    CHECK(mgr.volumeCount() == 0);

    ChaosDestructionVolume vol("v1", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));
    std::uint32_t id = mgr.addVolume(vol);
    CHECK(mgr.volumeCount() == 1);
    CHECK(mgr.getVolume(id) != nullptr);

    CHECK(mgr.removeVolume(id));
    CHECK(mgr.volumeCount() == 0);
}

// ============================================================================
// Test: Manager update with volume
// ============================================================================
static void test_manager_update_volume() {
    ChaosSimulationManager mgr;

    FracturedMesh mesh("target", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));
    std::vector<Vec3> verts = { Vec3(0, 0, 0) };
    mesh.setGeometry(verts, AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));
    FractureOptions opts(FracturePattern::Voronoi);
    opts.maxFragments = 8;
    mesh.setFractureOptions(opts);
    std::uint32_t meshId = mgr.addMesh(mesh);

    ChaosDestructionVolume vol("blast", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(2, 2, 2)));
    vol.damagePerSecond = 100.0f;
    vol.maxDamage = 100.0f;
    mgr.addVolume(vol);

    // Update — should destroy the mesh.
    std::size_t destroyed = mgr.update(1.0f);
    CHECK(destroyed == 1);
    CHECK(mgr.getMesh(meshId)->isDestroyed());
    CHECK(mgr.getMesh(meshId)->hasFragments());
}

// ============================================================================
// Test: Manager destruction callback
// ============================================================================
static void test_manager_callback() {
    ChaosSimulationManager mgr;

    FracturedMesh mesh("cb", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));
    std::vector<Vec3> verts = { Vec3(0, 0, 0) };
    mesh.setGeometry(verts, AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));
    std::uint32_t meshId = mgr.addMesh(mesh);

    ChaosDestructionVolume vol("cbv", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(2, 2, 2)));
    vol.damagePerSecond = 100.0f;
    vol.maxDamage = 100.0f;
    mgr.addVolume(vol);

    int callbackCount = 0;
    DestructionEvent lastEvent;
    mgr.setDestructionCallback([&](const DestructionEvent& ev) {
        ++callbackCount;
        lastEvent = ev;
    });

    mgr.update(1.0f);
    CHECK(callbackCount == 1);
    CHECK(lastEvent.meshId == meshId);
    CHECK(lastEvent.meshName == "cb");
    CHECK(lastEvent.destroyed);
}

// ============================================================================
// Test: Manager stats
// ============================================================================
static void test_manager_stats() {
    ChaosSimulationManager mgr;

    FracturedMesh mesh("s1", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));
    std::vector<Vec3> verts = { Vec3(0, 0, 0) };
    mesh.setGeometry(verts, AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));
    FractureOptions opts(FracturePattern::Voxel);
    opts.maxFragments = 4;
    mesh.setFractureOptions(opts);
    mesh.fracture();
    std::uint32_t id = mgr.addMesh(mesh);

    ChaosCloth cloth = ChaosCloth::createGrid("sc", 3, 3);
    mgr.addCloth(cloth);

    ChaosDestructionVolume vol("sv", AABB::fromCenterHalf(Vec3(0, 0, 0), Vec3(1, 1, 1)));
    mgr.addVolume(vol);

    std::string s = mgr.stats();
    CHECK(s.find("Chaos Simulation Stats") != std::string::npos);
    CHECK(s.find("Meshes:") != std::string::npos);
    CHECK(s.find("Cloth:") != std::string::npos);
    CHECK(s.find("Volumes:") != std::string::npos);
    CHECK(s.find("Fragments:") != std::string::npos);
    CHECK(s.find("4") != std::string::npos); // fragment count
}

// ============================================================================
// Test: Manager update integrates fragments
// ============================================================================
static void test_manager_update_fragments() {
    ChaosSimulationManager mgr;

    FracturedMesh mesh("fint", AABB::fromCenterHalf(Vec3(0, 5, 0), Vec3(1, 1, 1)));
    std::vector<Vec3> verts = { Vec3(0, 0, 0) };
    mesh.setGeometry(verts, AABB::fromCenterHalf(Vec3(0, 5, 0), Vec3(1, 1, 1)));
    FractureOptions opts(FracturePattern::None);
    mesh.setFractureOptions(opts);
    std::uint32_t id = mgr.addMesh(mesh);

    // Manually fracture.
    mgr.getMesh(id)->fracture();
    Vec3 startY = mgr.getMesh(id)->fragments()[0].position;

    // Update with gravity — fragment should fall.
    mgr.update(1.0f);
    Vec3 endY = mgr.getMesh(id)->fragments()[0].position;
    CHECK(endY.y < startY.y);
}

// ============================================================================
// Test: Manager update steps cloth
// ============================================================================
static void test_manager_update_cloth() {
    ChaosSimulationManager mgr;

    ChaosCloth cloth = ChaosCloth::createGrid("mc", 3, 3, 1.0f, 10.0f);
    std::uint32_t id = mgr.addCloth(cloth);

    Vec3 startY = mgr.getCloth(id)->particles[4].position;
    mgr.update(0.5f);
    Vec3 endY = mgr.getCloth(id)->particles[4].position;
    CHECK(endY.y < startY.y);
}

// ============================================================================
// Test: Full pipeline
// ============================================================================
static void test_full_pipeline() {
    ChaosSimulationManager mgr;

    // Create multiple destructible meshes.
    for (int i = 0; i < 3; ++i) {
        FracturedMesh mesh("pipe" + std::to_string(i),
                           AABB::fromCenterHalf(Vec3(i * 4.0f, 2, 0), Vec3(1, 1, 1)));
        std::vector<Vec3> verts = { Vec3(0, 0, 0) };
        mesh.setGeometry(verts, AABB::fromCenterHalf(Vec3(i * 4.0f, 2, 0), Vec3(1, 1, 1)));
        FractureOptions opts(FracturePattern::Voronoi);
        opts.maxFragments = 8;
        mesh.setFractureOptions(opts);
        mgr.addMesh(mesh);
    }
    CHECK(mgr.meshCount() == 3);

    // Create a cloth.
    ChaosCloth cloth = ChaosCloth::createGrid("pipecloth", 4, 4, 1.0f, 8.0f);
    mgr.addCloth(cloth);

    // Create a large destruction volume covering all meshes.
    ChaosDestructionVolume vol("pipeblast", AABB::fromCenterHalf(Vec3(4, 2, 0), Vec3(10, 10, 10)));
    vol.damagePerSecond = 100.0f;
    vol.maxDamage = 1000.0f;
    mgr.addVolume(vol);

    // Track destruction events.
    int destroyedCount = 0;
    mgr.setDestructionCallback([&](const DestructionEvent& ev) {
        if (ev.destroyed) ++destroyedCount;
    });

    // Update — all meshes should be destroyed.
    std::size_t destroyed = mgr.update(1.0f);
    CHECK(destroyed == 3);
    CHECK(destroyedCount == 3);

    // All meshes should have fragments.
    for (auto id : mgr.meshIds()) {
        CHECK(mgr.getMesh(id)->isDestroyed());
        CHECK(mgr.getMesh(id)->hasFragments());
    }

    // Stats.
    std::string s = mgr.stats();
    CHECK(s.find("3") != std::string::npos);
}

// ============================================================================
// Test: Thread safety
// ============================================================================
#include <thread>

static void test_thread_safety() {
    ChaosSimulationManager mgr;

    for (int i = 0; i < 20; ++i) {
        FracturedMesh mesh("t" + std::to_string(i),
                           AABB::fromCenterHalf(Vec3(i, 0, 0), Vec3(1, 1, 1)));
        std::vector<Vec3> verts = { Vec3(0, 0, 0) };
        mesh.setGeometry(verts, AABB::fromCenterHalf(Vec3(i, 0, 0), Vec3(1, 1, 1)));
        mgr.addMesh(mesh);
    }

    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t) {
        threads.emplace_back([&mgr]() {
            for (int i = 0; i < 50; ++i) {
                mgr.update(0.016f);
                mgr.stats();
            }
        });
    }
    for (auto& t : threads) t.join();

    CHECK(mgr.meshCount() == 20);
}

// ============================================================================
// Main
// ============================================================================
int main() {
    test_fracture_pattern_names();
    test_damageable();
    test_mesh_basic();
    test_voxel_fracture();
    test_voronoi_fracture();
    test_random_fracture();
    test_convex_fracture();
    test_fracture_destroyed();
    test_fragment_integration();
    test_fragment_impulse();
    test_fragment_bounds();
    test_cloth_grid();
    test_cloth_step();
    test_cloth_tearing();
    test_destruction_volume();
    test_destruction_volume_no_overlap();
    test_manager_meshes();
    test_manager_cloth();
    test_manager_volumes();
    test_manager_update_volume();
    test_manager_callback();
    test_manager_stats();
    test_manager_update_fragments();
    test_manager_update_cloth();
    test_full_pipeline();
    test_thread_safety();

    std::cout << "\n=== Results: " << g_passed
              << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
