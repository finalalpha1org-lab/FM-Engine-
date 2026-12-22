// ============================================================================
// FM Engine — GPU Fluid Simulation Tests (Option AB)
// ============================================================================
#include "rendering/GPUFluidSimulation.h"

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

// --- Kernel Functions ---

void testKernels() {
    float h = 0.5f;

    // Poly6 kernel: zero at r = h, positive inside
    CHECK(poly6Kernel(0.0f, h) > 0.0f);
    CHECK(poly6Kernel(h, h) == 0.0f);
    CHECK(poly6Kernel(h * 2.0f, h) == 0.0f);
    CHECK(poly6Kernel(h * 0.5f, h) > 0.0f);

    // Poly6 is symmetric: W(r) = W(-r)
    // (r is always non-negative from length(), but kernel should be stable)
    CHECK(poly6Kernel(0.1f, h) > 0.0f);

    // Spiky gradient: zero at r >= h, positive inside
    CHECK(spikyGradientMag(0.0f, h) == 0.0f); // r=0 excluded
    CHECK(spikyGradientMag(h, h) == 0.0f);
    CHECK(spikyGradientMag(h * 2.0f, h) == 0.0f);
    CHECK(spikyGradientMag(h * 0.5f, h) > 0.0f);

    // Spiky Laplacian
    CHECK(spikyLaplacian(h, h) == 0.0f);
    CHECK(spikyLaplacian(h * 2.0f, h) == 0.0f);
    CHECK(spikyLaplacian(h * 0.5f, h) > 0.0f);

    // Wendland C2
    CHECK(wendlandC2Kernel(0.0f, h) > 0.0f);
    CHECK(wendlandC2Kernel(h, h) == 0.0f);
    CHECK(wendlandC2Kernel(h * 2.0f, h) == 0.0f);

    // Kernel monotonicity: Poly6 decreases with r
    float w1 = poly6Kernel(0.1f, h);
    float w2 = poly6Kernel(0.3f, h);
    CHECK(w1 > w2);
}

// --- Spatial Hash Grid ---

void testSpatialHashGrid() {
    SpatialHashGrid grid;
    grid.init(1.0f, Vec3(-5.0f, -5.0f, -5.0f), Vec3(5.0f, 5.0f, 5.0f));

    CHECK(grid.cellSize == 1.0f);
    CHECK(grid.dimX > 0);
    CHECK(grid.dimY > 0);
    CHECK(grid.dimZ > 0);

    // Insert particles
    grid.insert(0, Vec3(0.0f, 0.0f, 0.0f));
    grid.insert(1, Vec3(0.5f, 0.0f, 0.0f));
    grid.insert(2, Vec3(10.0f, 10.0f, 10.0f)); // outside

    CHECK(grid.cellCount() == 2);
    CHECK(grid.totalParticles() == 3);

    // Get neighbors of (0,0,0)
    auto neighbors = grid.getNeighbors(0, 0, 0);
    CHECK(neighbors.size() >= 2); // should find at least 0 and 1

    // Clear
    grid.clear();
    CHECK(grid.cellCount() == 0);
}

void testSpatialHashGridNeighbors() {
    SpatialHashGrid grid;
    grid.init(1.0f, Vec3(-5.0f, -5.0f, -5.0f), Vec3(5.0f, 5.0f, 5.0f));

    // Place particles in a 3x3x3 cluster
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            for (int z = -1; z <= 1; ++z) {
                grid.insert(x * 11 + y * 11 + z, Vec3(x, y, z));
            }
        }
    }

    // Center particle should find all 27 (including itself)
    auto neighbors = grid.getNeighbors(0, 0, 0);
    CHECK(neighbors.size() == 27);

    // Edge particle should find fewer
    auto edgeNeighbors = grid.getNeighbors(1, 0, 0);
    CHECK(edgeNeighbors.size() < 27);
    CHECK(edgeNeighbors.size() >= 8);
}

// --- FluidSimulator Initialization ---

void testFluidInit() {
    FluidConfig cfg;
    cfg.particleCount = 100;
    cfg.smoothingRadius = 0.5f;

    FluidSimulator fluid(cfg);
    CHECK(fluid.particleCount() == 100);

    // All particles should be alive
    for (std::size_t i = 0; i < fluid.particleCount(); ++i) {
        CHECK(fluid.particle(i).alive);
        CHECK(fluid.particle(i).density == cfg.restDensity);
        CHECK(fluid.particle(i).mass == cfg.particleMass);
    }

    // Particles should be within spawn bounds
    for (std::size_t i = 0; i < fluid.particleCount(); ++i) {
        const auto& p = fluid.particle(i);
        CHECK(p.position.x >= cfg.spawnBoundsMin.x);
        CHECK(p.position.x <= cfg.spawnBoundsMax.x);
        CHECK(p.position.y >= cfg.spawnBoundsMin.y);
        CHECK(p.position.y <= cfg.spawnBoundsMax.y);
        CHECK(p.position.z >= cfg.spawnBoundsMin.z);
        CHECK(p.position.z <= cfg.spawnBoundsMax.z);
    }
}

void testFluidConfig() {
    FluidConfig cfg;
    cfg.particleCount = 50;
    cfg.smoothingRadius = 0.3f;
    cfg.stiffness = 500.0f;
    cfg.viscosity = 5.0f;
    cfg.gravity = Vec3(0.0f, -5.0f, 0.0f);

    FluidSimulator fluid(cfg);
    CHECK(fluid.config.particleCount == 50);
    CHECK(fluid.config.smoothingRadius == 0.3f);
    CHECK(fluid.config.stiffness == 500.0f);
    CHECK(fluid.config.viscosity == 5.0f);
    CHECK(fluid.config.gravity.y == -5.0f);
}

// --- Simulation ---

void testGravity() {
    FluidConfig cfg;
    cfg.particleCount = 200;
    cfg.smoothingRadius = 0.3f;
    cfg.adaptiveTimeStep = false;

    FluidSimulator fluid(cfg);
    Vec3 initialPos = fluid.particle(0).position;

    // Simulate with gravity for multiple steps
    for (int i = 0; i < 10; ++i)
        fluid.simulate(0.016f);

    // Particles should have moved down
    CHECK(fluid.particle(0).position.y < initialPos.y);
}

void testFluidStaysInBounds() {
    FluidConfig cfg;
    cfg.particleCount = 500;
    cfg.smoothingRadius = 0.3f;
    cfg.boundaryEnabled = true;
    cfg.boundsMin = Vec3(-3.0f, -3.0f, -3.0f);
    cfg.boundsMax = Vec3(3.0f, 6.0f, 3.0f);

    FluidSimulator fluid(cfg);

    // Simulate for a while
    for (int i = 0; i < 50; ++i)
        fluid.simulate(0.016f);

    // All particles should be within bounds
    for (std::size_t i = 0; i < fluid.particleCount(); ++i) {
        const auto& p = fluid.particle(i);
        CHECK(p.position.x >= cfg.boundsMin.x - 0.01f);
        CHECK(p.position.x <= cfg.boundsMax.x + 0.01f);
        CHECK(p.position.y >= cfg.boundsMin.y - 0.01f);
        CHECK(p.position.y <= cfg.boundsMax.y + 0.01f);
        CHECK(p.position.z >= cfg.boundsMin.z - 0.01f);
        CHECK(p.position.z <= cfg.boundsMax.z + 0.01f);
    }
}

void testDensityPressure() {
    FluidConfig cfg;
    cfg.particleCount = 100;
    cfg.smoothingRadius = 0.5f;
    cfg.restDensity = 1000.0f;

    FluidSimulator fluid(cfg);
    fluid.rebuildGrid();
    fluid.computeDensityPressure();

    // After density computation, all particles should have density > 0
    for (std::size_t i = 0; i < fluid.particleCount(); ++i) {
        CHECK(fluid.particle(i).density > 0.0f);
        CHECK(fluid.particle(i).pressure != 0.0f);
        CHECK(fluid.particle(i).neighbourCount >= 0);
    }

    // At rest, density should be near rest density (approximately)
    auto stats = fluid.computeStats();
    CHECK(stats.avgDensity > 0.0f);
    CHECK(stats.maxDensity > stats.minDensity);
}

void testForces() {
    FluidConfig cfg;
    cfg.particleCount = 100;
    cfg.smoothingRadius = 0.5f;

    FluidSimulator fluid(cfg);
    fluid.rebuildGrid();
    fluid.computeDensityPressure();
    fluid.computeForces();

    // Gravity should contribute downward force on average
    float sumForceY = 0.0f;
    int count = 0;
    for (std::size_t i = 0; i < fluid.particleCount(); ++i) {
        sumForceY += fluid.particle(i).force.y;
        ++count;
    }
    float avgForceY = count > 0 ? sumForceY / count : 0.0f;
    CHECK(avgForceY < 0.0f); // gravity pulls down on average
}

void testWind() {
    FluidConfig cfg;
    cfg.particleCount = 100;
    cfg.smoothingRadius = 0.5f;
    cfg.windEnabled = true;
    cfg.windDirection = Vec3(1.0f, 0.0f, 0.0f);
    cfg.windStrength = 20.0f;

    FluidSimulator fluid(cfg);
    Vec3 initialPos = fluid.particle(0).position;

    fluid.simulate(0.016f);

    // With wind in +X, particles should have +X velocity component
    // (even with gravity, the X component should be positive)
    CHECK(fluid.particle(0).velocity.x > 0.0f);
}

void testAdaptiveTimeStep() {
    FluidConfig cfg;
    cfg.particleCount = 200;
    cfg.smoothingRadius = 0.3f;
    cfg.adaptiveTimeStep = true;

    FluidSimulator fluid(cfg);

    // With low velocity, adaptive dt should be close to max
    fluid.simulate(0.016f);
    CHECK(fluid.currentDt <= 0.016f);
    CHECK(fluid.currentDt > 0.0f);

    // Simulate more — timestep should adapt
    fluid.simulate(0.016f);
    CHECK(fluid.currentDt > 0.0f);
}

void testReset() {
    FluidConfig cfg;
    cfg.particleCount = 100;
    cfg.smoothingRadius = 0.5f;

    FluidSimulator fluid(cfg);
    Vec3 initialPos = fluid.particle(0).position;

    // Simulate for multiple steps so particles clearly move
    for (int i = 0; i < 10; ++i)
        fluid.simulate(0.016f);
    Vec3 movedPos = fluid.particle(0).position;
    CHECK(movedPos.x != initialPos.x || movedPos.y != initialPos.y);

    // Reset
    fluid.reset();
    Vec3 resetPos = fluid.particle(0).position;

    // Reset should restore initial position
    CHECK_NEAR(resetPos.x, initialPos.x, 0.001f);
    CHECK_NEAR(resetPos.y, initialPos.y, 0.001f);
    CHECK_NEAR(resetPos.z, initialPos.z, 0.001f);
    CHECK(fluid.currentTime == 0.0f);
}

void testApplyForce() {
    FluidConfig cfg;
    cfg.particleCount = 100;
    cfg.smoothingRadius = 0.5f;

    FluidSimulator fluid(cfg);
    Vec3 initialVel = fluid.particle(0).velocity;

    // Apply upward force to particles near center (large radius to cover all)
    fluid.applyForce(Vec3(0.0f, 2.0f, 0.0f), 10.0f, 50.0f,
                     Vec3(0.0f, 1.0f, 0.0f));

    // Particles near center should have gained upward velocity
    CHECK(fluid.particle(0).velocity.y > 0.0f);
}

void testLongSimulation() {
    FluidConfig cfg;
    cfg.particleCount = 1000;
    cfg.smoothingRadius = 0.3f;
    cfg.boundaryEnabled = true;

    FluidSimulator fluid(cfg);

    // Simulate for a long time
    for (int i = 0; i < 200; ++i)
        fluid.simulate(0.016f);

    // Check for NaN
    bool anyNaN = false;
    for (std::size_t i = 0; i < fluid.particleCount(); ++i) {
        if (std::isnan(fluid.particle(i).position.x) ||
            std::isnan(fluid.particle(i).velocity.x) ||
            std::isnan(fluid.particle(i).density)) {
            anyNaN = true;
            break;
        }
    }
    CHECK(!anyNaN);

    // All particles should still be alive
    int aliveCount = 0;
    for (std::size_t i = 0; i < fluid.particleCount(); ++i) {
        if (fluid.particle(i).alive) ++aliveCount;
    }
    CHECK(aliveCount == cfg.particleCount);

    // Stats should be valid
    auto stats = fluid.computeStats();
    CHECK(stats.maxDensity > 0.0f);
    CHECK(stats.maxVelocity > 0.0f);
    CHECK(stats.simulationTime > 0.0f);
}

// --- Stats ---

void testStats() {
    FluidConfig cfg;
    cfg.particleCount = 200;
    cfg.smoothingRadius = 0.5f;

    FluidSimulator fluid(cfg);
    auto stats = fluid.computeStats();

    CHECK(stats.particleCount == 200);
    CHECK(stats.aliveCount == 200);
    CHECK(stats.simulationTime == 0.0f);
    CHECK(stats.gridCells == 0);
    CHECK(stats.maxDensity >= 0.0f);

    // After simulation
    fluid.simulate(0.016f);
    auto stats2 = fluid.computeStats();
    CHECK(stats2.simulationTime > 0.0f);
    CHECK(stats2.gridCells > 0);
    CHECK(stats2.maxVelocity >= 0.0f);
}

// --- Edge Cases ---

void testEdgeCases() {
    // Small particle count
    FluidConfig cfg1;
    cfg1.particleCount = 1;
    cfg1.smoothingRadius = 0.5f;
    FluidSimulator fluid1(cfg1);
    fluid1.simulate(0.016f);
    CHECK(!std::isnan(fluid1.particle(0).position.x));

    // No gravity
    FluidConfig cfg2;
    cfg2.particleCount = 50;
    cfg2.smoothingRadius = 0.5f;
    cfg2.gravity = Vec3(0.0f, 0.0f, 0.0f);
    FluidSimulator fluid2(cfg2);
    fluid2.simulate(0.016f);
    // Without gravity, particles should not accelerate downward
    CHECK(fluid2.particle(0).velocity.y >= -0.01f);

    // No boundaries
    FluidConfig cfg3;
    cfg3.particleCount = 100;
    cfg3.smoothingRadius = 0.3f;
    cfg3.boundaryEnabled = false;
    cfg3.gravity = Vec3(0.0f, -100.0f, 0.0f); // strong gravity
    FluidSimulator fluid3(cfg3);
    for (int i = 0; i < 20; ++i)
        fluid3.simulate(0.016f);
    // Particles should fall freely (no boundary stop)
    CHECK(fluid3.particle(0).position.y < 0.0f);

    // High viscosity
    FluidConfig cfg4;
    cfg4.particleCount = 100;
    cfg4.smoothingRadius = 0.5f;
    cfg4.viscosity = 1000.0f;
    FluidSimulator fluid4(cfg4);
    fluid4.simulate(0.016f);
    CHECK(!std::isnan(fluid4.particle(0).position.x));

    // Large smoothing radius
    FluidConfig cfg5;
    cfg5.particleCount = 50;
    cfg5.smoothingRadius = 5.0f;
    FluidSimulator fluid5(cfg5);
    fluid5.simulate(0.016f);
    CHECK(!std::isnan(fluid5.particle(0).position.x));

    // Apply force outside any particle
    FluidConfig cfg6;
    cfg6.particleCount = 50;
    FluidSimulator fluid6(cfg6);
    fluid6.applyForce(Vec3(100.0f, 100.0f, 100.0f), 1.0f, 100.0f,
                      Vec3(1.0f, 0.0f, 0.0f));
    // No particles should be affected
    CHECK(fluid6.particle(0).velocity.x == 0.0f);

    // Zero particle count
    FluidConfig cfg7;
    cfg7.particleCount = 0;
    FluidSimulator fluid7(cfg7);
    fluid7.simulate(0.016f);
    auto stats = fluid7.computeStats();
    CHECK(stats.particleCount == 0);
}

int main() {
    printf("=== Option AB: GPU Fluid Simulation (SPH) ===\n");

    testKernels();
    testSpatialHashGrid();
    testSpatialHashGridNeighbors();

    testFluidInit();
    testFluidConfig();

    testGravity();
    testFluidStaysInBounds();
    testDensityPressure();
    testForces();
    testWind();
    testAdaptiveTimeStep();
    testReset();
    testApplyForce();
    testLongSimulation();

    testStats();
    testEdgeCases();

    printf("\nPassed: %d, Failed: %d\n", passCount, failCount);
    return failCount > 0 ? 1 : 0;
}
