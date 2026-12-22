// ============================================================================
// FM Engine — Optimized Cloth Simulation Tests (Option AA)
// ============================================================================
#include "physics/ClothSimulation.h"

#include <cstdio>
#include <cmath>
#include <vector>

using namespace fm;

static int passCount = 0;
static int failCount = 0;

#define CHECK(cond) do { \
    if (cond) { ++passCount; } \
    else { ++failCount; printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _d = fabsf((float)(a) - (float)(b)); \
    if (_d < eps) { ++passCount; } \
    else { ++failCount; printf("FAIL: %s ~= %s (line %d, diff %.4f)\n", #a, #b, __LINE__, _d); } \
} while(0)

// --- Initialization ---

void testInit() {
    ClothConfig cfg;
    cfg.gridWidth = 10;
    cfg.gridHeight = 10;
    cfg.spacing = 0.5f;

    ClothSimulator cloth(cfg);
    CHECK(cloth.particleCount() == 100);
    CHECK(cloth.constraintCount() > 0);

    // Particles should be in a grid
    CHECK(cloth.particle(0).position.x == 0.0f);
    CHECK(cloth.particle(0).position.z == 0.0f);
    CHECK(cloth.particle(0).position.y == 0.0f);

    CHECK(cloth.particle(9).position.x == 9 * 0.5f);
    CHECK(cloth.particle(9).position.z == 0.0f);

    CHECK(cloth.particle(90).position.x == 0.0f);
    CHECK(cloth.particle(90).position.z == 9 * 0.5f);
}

void testConstraints() {
    ClothConfig cfg;
    cfg.gridWidth = 10;
    cfg.gridHeight = 10;
    cfg.spacing = 0.5f;

    ClothSimulator cloth(cfg);

    // Count expected constraints:
    // Structural: 9*10 + 10*9 = 180
    // Shear: 2 * 9*9 = 162
    // Bend: (10-2)*10 + 10*(10-2) = 80 + 80 = 160
    // Total = 502
    CHECK(cloth.constraintCount() == 180 + 162 + 160);

    // Check constraint types
    int structural = 0, shear = 0, bend = 0;
    for (std::size_t i = 0; i < cloth.constraintCount(); ++i) {
        switch (cloth.constraint(i).type) {
            case ConstraintType::Structural: ++structural; break;
            case ConstraintType::Shear: ++shear; break;
            case ConstraintType::Bend: ++bend; break;
        }
    }
    CHECK(structural == 180);
    CHECK(shear == 162);
    CHECK(bend == 160);
}

void testConstraintRestLengths() {
    ClothConfig cfg;
    cfg.gridWidth = 5;
    cfg.gridHeight = 5;
    cfg.spacing = 0.5f;

    ClothSimulator cloth(cfg);

    // Structural constraints should have rest length = spacing
    // Shear = spacing * sqrt(2)
    // Bend = 2 * spacing
    for (std::size_t i = 0; i < cloth.constraintCount(); ++i) {
        const auto& c = cloth.constraint(i);
        switch (c.type) {
            case ConstraintType::Structural:
                CHECK_NEAR(c.restLength, 0.5f, 1e-4f);
                break;
            case ConstraintType::Shear:
                CHECK_NEAR(c.restLength, 0.5f * std::sqrt(2.0f), 1e-4f);
                break;
            case ConstraintType::Bend:
                CHECK_NEAR(c.restLength, 1.0f, 1e-4f);
                break;
        }
    }
}

// --- Pinning ---

void testPinning() {
    ClothConfig cfg;
    cfg.gridWidth = 10;
    cfg.gridHeight = 10;

    ClothSimulator cloth(cfg);

    // Pin a particle
    cloth.pin(0);
    CHECK(cloth.particle(0).pinned == true);
    CHECK(cloth.particle(0).invMass == 0.0f);

    // Unpin
    cloth.unpin(0);
    CHECK(cloth.particle(0).pinned == false);
    CHECK(cloth.particle(0).invMass == 1.0f);

    // Pin corners
    cloth.pinCorners();
    CHECK(cloth.particle(0).pinned);
    CHECK(cloth.particle(9).pinned);
    CHECK(cloth.particle(90).pinned);
    CHECK(cloth.particle(99).pinned);
    CHECK(!cloth.particle(1).pinned);

    // Pin edge
    cloth.unpinAll();
    cloth.pinEdge(0); // top
    CHECK(cloth.particle(0).pinned);
    CHECK(cloth.particle(5).pinned);
    CHECK(cloth.particle(9).pinned);
    CHECK(!cloth.particle(10).pinned);
}

// --- Gravity simulation ---

void testGravity() {
    ClothConfig cfg;
    cfg.gridWidth = 5;
    cfg.gridHeight = 5;
    cfg.spacing = 0.5f;
    cfg.substeps = 4;
    cfg.iterations = 4;

    ClothSimulator cloth(cfg);
    Vec3 initialPos = cloth.particle(12).position;

    // Simulate with gravity
    cloth.simulate(0.016f);

    // Particle should have moved down (gravity)
    CHECK(cloth.particle(12).position.y < initialPos.y);
}

void testPinnedUnderGravity() {
    ClothConfig cfg;
    cfg.gridWidth = 5;
    cfg.gridHeight = 5;
    cfg.spacing = 0.5f;
    cfg.substeps = 4;
    cfg.iterations = 4;

    ClothSimulator cloth(cfg);
    cloth.pinCorners();

    // Capture all corner positions before simulation
    Vec3 c0 = cloth.particle(0).position;
    Vec3 c4 = cloth.particle(4).position;
    Vec3 c20 = cloth.particle(20).position;
    Vec3 c24 = cloth.particle(24).position;

    // Simulate — pinned corners should not move
    for (int i = 0; i < 10; ++i)
        cloth.simulate(0.016f);

    CHECK_NEAR(cloth.particle(0).position.x, c0.x, 1e-4f);
    CHECK_NEAR(cloth.particle(0).position.y, c0.y, 1e-4f);
    CHECK_NEAR(cloth.particle(4).position.x, c4.x, 1e-4f);
    CHECK_NEAR(cloth.particle(4).position.y, c4.y, 1e-4f);
    CHECK_NEAR(cloth.particle(20).position.x, c20.x, 1e-4f);
    CHECK_NEAR(cloth.particle(20).position.y, c20.y, 1e-4f);
    CHECK_NEAR(cloth.particle(24).position.x, c24.x, 1e-4f);
    CHECK_NEAR(cloth.particle(24).position.y, c24.y, 1e-4f);
}

// --- Constraint solving ---

void testConstraintStiffness() {
    ClothConfig cfg;
    cfg.gridWidth = 3;
    cfg.gridHeight = 3;
    cfg.spacing = 1.0f;
    cfg.substeps = 4;
    cfg.iterations = 8;
    cfg.structuralCompliance = 0.0f; // rigid

    ClothSimulator cloth(cfg);
    cloth.pin(0);
    cloth.pin(2);

    // Let gravity pull the cloth down; with rigid constraints and
    // corners pinned, the center should not stretch much
    for (int i = 0; i < 20; ++i)
        cloth.simulate(0.016f);

    // With rigid structural constraints, stretch should be minimal
    auto stats = cloth.computeStats();
    CHECK(stats.maxStretch < 2.0f);
}

void testConstraintSlack() {
    ClothConfig cfg;
    cfg.gridWidth = 3;
    cfg.gridHeight = 3;
    cfg.spacing = 1.0f;
    cfg.substeps = 4;
    cfg.iterations = 8;

    // High compliance = soft cloth
    cfg.structuralCompliance = 10.0f;
    cfg.substeps = 4;
    cfg.iterations = 2;

    ClothSimulator cloth(cfg);
    cloth.pin(0);
    cloth.pin(2);

    for (int i = 0; i < 50; ++i)
        cloth.simulate(0.016f);

    // Soft cloth should stretch more than rigid
    auto stats = cloth.computeStats();
    CHECK(stats.maxStretch > 1.003f);
}

// --- Wind ---

void testWindDirect() {
    ClothConfig cfg;
    cfg.gridWidth = 5;
    cfg.gridHeight = 5;
    cfg.spacing = 0.5f;
    cfg.substeps = 4;
    cfg.iterations = 4;

    ClothSimulator cloth(cfg);
    cloth.pinCorners();

    Vec3 pos = cloth.particle(12).position;

    // Enable strong wind in +X direction
    cloth.setWind(true, Vec3(1.0f, 0.0f, 0.0f), 500.0f);
    cfg.damping = 0.95f;

    for (int i = 0; i < 100; ++i)
        cloth.simulate(0.016f);

    // Cloth should move in +X direction
    CHECK(cloth.particle(12).position.x > pos.x + 0.01f);
}

void testWindDisabled() {
    ClothConfig cfg;
    cfg.gridWidth = 5;
    cfg.gridHeight = 5;
    cfg.spacing = 0.5f;
    cfg.substeps = 4;
    cfg.iterations = 4;

    ClothSimulator cloth(cfg);
    cloth.pinCorners();

    Vec3 pos = cloth.particle(12).position;

    // No wind — cloth should fall straight down
    cloth.simulate(0.016f);
    for (int i = 0; i < 10; ++i)
        cloth.simulate(0.016f);

    // X position should not change much (only gravity)
    float dx = cloth.particle(12).position.x - pos.x;
    CHECK(dx == dx); // no NaN
    CHECK(std::abs(dx) < 1.0f);
}

// --- Floor collision ---

void testFloorCollision() {
    ClothConfig cfg;
    cfg.gridWidth = 5;
    cfg.gridHeight = 5;
    cfg.spacing = 0.5f;
    cfg.substeps = 4;
    cfg.iterations = 4;
    cfg.floorEnabled = true;
    cfg.floorY = -2.0f;

    ClothSimulator cloth(cfg);

    // Drop cloth
    for (int i = 0; i < 100; ++i)
        cloth.simulate(0.016f);

    // All particles should be above the floor
    for (std::size_t i = 0; i < cloth.particleCount(); ++i) {
        CHECK(cloth.particle(i).position.y >= cfg.floorY - 0.01f);
    }
}

// --- Sphere collision ---

void testSphereCollision() {
    ClothConfig cfg;
    cfg.gridWidth = 10;
    cfg.gridHeight = 10;
    cfg.spacing = 0.3f;
    cfg.substeps = 4;
    cfg.iterations = 4;
    cfg.sphereCollisionEnabled = true;
    cfg.sphereCenter = Vec3(0.0f, -2.0f, 0.0f);
    cfg.sphereRadius = 2.0f;
    cfg.substeps = 8;
    cfg.iterations = 8;
    cfg.spacing = 0.2f;

    ClothSimulator cloth(cfg);

    // Drop cloth onto sphere
    for (int i = 0; i < 100; ++i)
        cloth.simulate(0.016f);

    // Check that particles are not inside the sphere
    for (std::size_t i = 0; i < cloth.particleCount(); ++i) {
        Vec3 delta = cloth.particle(i).position - cfg.sphereCenter;
        float dist = delta.length();
        // Particles should be at or outside sphere surface (+ collision radius)
        CHECK(dist >= cfg.sphereRadius - cfg.collisionRadius - 0.05f);
    }
}

// --- Self-collision ---

void testSelfCollision() {
    ClothConfig cfg;
    cfg.gridWidth = 8;
    cfg.gridHeight = 8;
    cfg.spacing = 0.3f;
    cfg.substeps = 4;
    cfg.iterations = 4;
    cfg.selfCollisionEnabled = true;
    cfg.collisionRadius = 0.1f;

    ClothSimulator cloth(cfg);
    cloth.pin(0);
    cloth.pin(7);
    cloth.pin(56);
    cloth.pin(63);

    // Let it fold
    for (int i = 0; i < 100; ++i)
        cloth.simulate(0.016f);

    // With self-collision, particles shouldn't be too close to each other
    // (unless they're neighbors)
    bool anyClose = false;
    for (std::size_t i = 0; i < cloth.particleCount() && !anyClose; ++i) {
        for (std::size_t j = i + 2; j < cloth.particleCount(); ++j) {
            if (cloth.particle(i).gridX == cloth.particle(j).gridX &&
                std::abs(cloth.particle(i).gridY - cloth.particle(j).gridY) <= 1)
                continue;
            if (cloth.particle(i).gridY == cloth.particle(j).gridY &&
                std::abs(cloth.particle(i).gridX - cloth.particle(j).gridX) <= 1)
                continue;
            // Diagonal neighbors also skip
            if (std::abs(cloth.particle(i).gridX - cloth.particle(j).gridX) <= 1 &&
                std::abs(cloth.particle(i).gridY - cloth.particle(j).gridY) <= 1)
                continue;

            Vec3 delta = cloth.particle(i).position - cloth.particle(j).position;
            float dist = delta.length();
            if (dist < cfg.collisionRadius * 0.5f) {
                anyClose = true;
                break;
            }
        }
    }
    CHECK(!anyClose);
}

// --- Tearing ---

void testTearing() {
    ClothConfig cfg;
    cfg.gridWidth = 5;
    cfg.gridHeight = 5;
    cfg.spacing = 0.5f;
    cfg.substeps = 4;
    cfg.iterations = 4;
    cfg.tearingEnabled = true;
    cfg.tearThreshold = 1.5f;

    ClothSimulator cloth(cfg);

    auto statsBefore = cloth.computeStats();
    CHECK(statsBefore.tornConstraintCount == 0);

    // Exaggerate stretch on a constraint to trigger tearing
    // Find a structural constraint and manually stretch it
    for (std::size_t i = 0; i < cloth.constraintCount(); ++i) {
        auto& c = cloth.constraint(i);
        if (c.type == ConstraintType::Structural) {
            // Move particle b far away from particle a
            cloth.particle(c.b).position = cloth.particle(c.a).position +
                Vec3(10.0f, 0.0f, 0.0f);
            break;
        }
    }

    cloth.simulate(0.016f);

    auto statsAfter = cloth.computeStats();
    CHECK(statsAfter.tornConstraintCount > 0);
}

void testNoTearingWhenDisabled() {
    ClothConfig cfg;
    cfg.gridWidth = 5;
    cfg.gridHeight = 5;
    cfg.spacing = 0.5f;
    cfg.substeps = 4;
    cfg.iterations = 4;
    cfg.tearingEnabled = false;

    ClothSimulator cloth(cfg);

    auto statsBefore = cloth.computeStats();

    // Stretch a constraint
    for (std::size_t i = 0; i < cloth.constraintCount(); ++i) {
        auto& c = cloth.constraint(i);
        if (c.type == ConstraintType::Structural) {
            cloth.particle(c.b).position = cloth.particle(c.a).position +
                Vec3(10.0f, 0.0f, 0.0f);
            break;
        }
    }

    cloth.simulate(0.016f);

    auto statsAfter = cloth.computeStats();
    CHECK(statsAfter.tornConstraintCount == 0);
}

// --- Triangles ---

void testTriangles() {
    ClothConfig cfg;
    cfg.gridWidth = 4;
    cfg.gridHeight = 4;
    cfg.spacing = 0.5f;

    ClothSimulator cloth(cfg);

    auto tris = cloth.buildTriangles();
    // (4-1)*(4-1)*2 = 18 triangles
    CHECK(tris.size() == 18);

    // Check triangle indices are valid
    for (const auto& t : tris) {
        CHECK(t.v0 >= 0 && t.v0 < 16);
        CHECK(t.v1 >= 0 && t.v1 < 16);
        CHECK(t.v2 >= 0 && t.v2 < 16);
    }
}

// --- Stats ---

void testStats() {
    ClothConfig cfg;
    cfg.gridWidth = 10;
    cfg.gridHeight = 10;
    cfg.spacing = 0.5f;

    ClothSimulator cloth(cfg);
    auto stats = cloth.computeStats();

    CHECK(stats.particleCount == 100);
    CHECK(stats.constraintCount == cloth.constraintCount());
    CHECK(stats.activeConstraintCount == cloth.constraintCount());
    CHECK(stats.tornConstraintCount == 0);
    CHECK_NEAR(stats.maxStretch, 1.0f, 1e-4f);

    // Bounds should cover the initial grid
    CHECK_NEAR(stats.boundsMin.x, 0.0f, 1e-4f);
    CHECK_NEAR(stats.boundsMin.z, 0.0f, 1e-4f);
    CHECK_NEAR(stats.boundsMax.x, 9 * 0.5f, 1e-4f);
    CHECK_NEAR(stats.boundsMax.z, 9 * 0.5f, 1e-4f);
}

void testStatsAfterSimulation() {
    ClothConfig cfg;
    cfg.gridWidth = 5;
    cfg.gridHeight = 5;
    cfg.spacing = 0.5f;
    cfg.substeps = 4;
    cfg.iterations = 4;
    cfg.floorEnabled = true;
    cfg.floorY = -2.0f;

    ClothSimulator cloth(cfg);
    cloth.simulate(0.016f);
    cloth.simulate(0.016f);

    auto stats = cloth.computeStats();
    // After simulation, bounds should have changed (y should be negative)
    CHECK(stats.boundsMin.y < 0.0f);
    CHECK(stats.maxStretch > 0.0f);
}

// --- Reset ---

void testReset() {
    ClothConfig cfg;
    cfg.gridWidth = 5;
    cfg.gridHeight = 5;
    cfg.spacing = 0.5f;
    cfg.substeps = 4;
    cfg.iterations = 4;

    ClothSimulator cloth(cfg);

    // Simulate
    cloth.simulate(0.016f);
    Vec3 movedPos = cloth.particle(12).position;
    CHECK(movedPos.y < 0.0f); // moved down

    // Reset
    cloth.reset();
    Vec3 resetPos = cloth.particle(12).position;
    CHECK(resetPos.y == 0.0f); // back to initial
    CHECK(resetPos.x == 1.0f); // grid position
}

// --- Edge Cases ---

void testEdgeCases() {
    // Small cloth
    ClothConfig cfg;
    cfg.gridWidth = 2;
    cfg.gridHeight = 2;
    cfg.spacing = 1.0f;
    ClothSimulator cloth(cfg);
    CHECK(cloth.particleCount() == 4);
    CHECK(cloth.constraintCount() > 0);

    // 1x1 cloth (single particle, no constraints)
    ClothConfig cfg2;
    cfg2.gridWidth = 1;
    cfg2.gridHeight = 1;
    cfg2.spacing = 1.0f;
    ClothSimulator cloth2(cfg2);
    CHECK(cloth2.particleCount() == 1);
    CHECK(cloth2.constraintCount() == 0);

    // Simulate 1x1
    cloth2.simulate(0.016f);
    CHECK(cloth2.particle(0).position.y < 0.0f); // gravity

    // Pin out of bounds (should not crash)
    cloth.pin(999);
    cloth.pin(-1);

    // Empty triangles for 1x1
    auto tris = cloth2.buildTriangles();
    CHECK(tris.empty());

    // Aerodynamic wind mode
    ClothConfig cfg3;
    cfg3.gridWidth = 5;
    cfg3.gridHeight = 5;
    cfg3.spacing = 0.5f;
    cfg3.substeps = 4;
    cfg3.iterations = 4;
    cfg3.aerodynamicMode = true;

    ClothSimulator cloth3(cfg3);
    cloth3.setWind(true, Vec3(1.0f, 0.0f, 0.0f), 10.0f);
    cloth3.simulate(0.016f);
    CHECK(true); // should not crash

    // All pinned
    ClothConfig cfg4;
    cfg4.gridWidth = 3;
    cfg4.gridHeight = 3;
    ClothSimulator cloth4(cfg4);
    for (std::size_t i = 0; i < cloth4.particleCount(); ++i)
        cloth4.pin(static_cast<int>(i));
    cloth4.simulate(0.016f);
    // All pinned → no movement
    auto stats = cloth4.computeStats();
    CHECK_NEAR(stats.maxStretch, 1.0f, 0.01f);

    // Large cloth performance sanity
    ClothConfig cfg5;
    cfg5.gridWidth = 30;
    cfg5.gridHeight = 30;
    cfg5.spacing = 0.2f;
    cfg5.substeps = 2;
    cfg5.iterations = 2;
    ClothSimulator cloth5(cfg5);
    CHECK(cloth5.particleCount() == 900);
    cloth5.simulate(0.016f);
    CHECK(true);
}

int main() {
    printf("=== Option AA: Optimized Cloth Simulation System ===\n");

    testInit();
    testConstraints();
    testConstraintRestLengths();

    testPinning();

    testGravity();
    testPinnedUnderGravity();

    testConstraintStiffness();
    testConstraintSlack();

    testWindDirect();
    testWindDisabled();

    testFloorCollision();
    testSphereCollision();
    testSelfCollision();

    testTearing();
    testNoTearingWhenDisabled();

    testTriangles();
    testStats();
    testStatsAfterSimulation();
    testReset();

    testEdgeCases();

    printf("\nPassed: %d, Failed: %d\n", passCount, failCount);
    return failCount > 0 ? 1 : 0;
}
