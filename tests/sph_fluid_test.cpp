// ============================================================================
// FM Engine — SPH fluid tests (engine/rendering/SPHFluid3D.h)
// Kernel normalisation, rest density, boundedness, stability (no NaN, energy
// dissipates), determinism, transformed containers, foam lifecycle.
// ============================================================================
#include "rendering/SPHFluid3D.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace fm;
using namespace fm::sph;

static int passCount = 0;
static int failCount = 0;

#define CHECK(cond) do { \
    if (cond) { ++passCount; } \
    else { ++failCount; std::printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
} while (0)

#define CHECK_NEAR(a, b, eps) do { \
    double _a = (a), _b = (b), _d = std::fabs(_a - _b); \
    if (_d <= (eps)) { ++passCount; } \
    else { ++failCount; std::printf("FAIL: %s ~= %s (line %d: %g vs %g)\n", #a, #b, __LINE__, _a, _b); } \
} while (0)

// Numerical integral of a radial kernel over its support sphere.
template <class K>
static double integrate(K k, float h) {
    const int steps = 20000;
    double sum = 0.0;
    for (int i = 0; i < steps; ++i) {
        const double r = (i + 0.5) * h / steps;
        sum += k(float(r), h) * 4.0 * 3.14159265358979 * r * r * (h / steps);
    }
    return sum;
}

static void testKernels() {
    const float h = 0.2f;
    CHECK_NEAR(integrate(spikyPow2, h), 1.0, 1e-3);
    CHECK_NEAR(integrate(spikyPow3, h), 1.0, 1e-3);
    CHECK_NEAR(integrate(poly6, h), 1.0, 1e-3);
    CHECK(spikyPow2(h, h) == 0.0f && spikyPow3(h * 2, h) == 0.0f && poly6(h, h) == 0.0f);
    // Derivatives match finite differences.
    const float d = 0.07f, e = 1e-4f;
    CHECK_NEAR(derivativeSpikyPow2(d, h), (spikyPow2(d + e, h) - spikyPow2(d - e, h)) / (2 * e), 0.5);
    CHECK_NEAR(derivativeSpikyPow3(d, h), (spikyPow3(d + e, h) - spikyPow3(d - e, h)) / (2 * e), 2.0);
    CHECK(derivativeSpikyPow2(d, h) < 0.0f && derivativeSpikyPow3(d, h) < 0.0f);
}

static Mat4 boxMatrix(Vec3 centre, Vec3 size) { return Mat4::translation(centre) * Mat4::scale(size); }

static bool allFinite(const Simulation& s) {
    for (const auto& p : s.positions())
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return false;
    for (const auto& v : s.velocities())
        if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return false;
    return true;
}

static void testSpawn() {
    Settings st;
    st.particleCount = 2000;
    Simulation sim;
    sim.reset(st, boxMatrix(Vec3(1, 2, 3), Vec3(4, 3, 2)));
    CHECK(sim.particleCount() == 2000);
    bool inside = true;
    for (const auto& p : sim.positions()) inside = inside && sim.insideBox(p);
    CHECK(inside);
    // Spawn spacing matches the requested spawn density.
    CHECK_NEAR(sim.spawnSpacing(), std::cbrt(1.0 / 600.0), 0.01);
    CHECK(allFinite(sim));
}

static void testSettleAndDensity() {
    Settings st;
    st.particleCount = 3000;
    st.foamEnabled = false;
    Simulation sim;
    sim.reset(st, boxMatrix(Vec3(0, 0, 0), Vec3(1.6f, 2.5f, 1.6f)));
    StepStats s0 = sim.step(1.0f / 60.0f);
    CHECK(s0.substeps == 3);
    float maxEarly = 0.0f;
    StepStats last;
    for (int f = 0; f < 600; ++f) {
        last = sim.step(1.0f / 60.0f);
        if (f < 120) maxEarly = std::max(maxEarly, last.maxSpeed);
    }
    CHECK(allFinite(sim));
    bool inside = true;
    for (const auto& p : sim.positions()) inside = inside && sim.insideBox(p);
    CHECK(inside);
    // At rest: interior particles sit near the target density; the mean over
    // all particles (surface ones see fewer neighbours) stays in a band.
    double interior = 0.0;
    int nInterior = 0;
    for (std::size_t i = 0; i < sim.particleCount(); ++i) {
        // neighbours ~ full support sphere => interior
        if (sim.nearDensities()[i] > 0.0f && sim.densities()[i] > 0.75f * st.targetDensity) {
            interior += sim.densities()[i];
            ++nInterior;
        }
    }
    CHECK(nInterior > int(sim.particleCount() / 2));
    const double meanInterior = nInterior ? interior / nInterior : 0.0;
    std::printf("  settled: avgDensity=%.1f interior=%.1f (%d) maxSpeed=%.3f early=%.3f\n", last.averageDensity, meanInterior,
                nInterior, last.maxSpeed, maxEarly);
    CHECK_NEAR(meanInterior, st.targetDensity, 0.12 * st.targetDensity);
    CHECK(last.averageDensity > 0.5f * st.targetDensity && last.averageDensity < 1.3f * st.targetDensity);
    // Fluid came to rest (energy dissipated) — no explosion.
    CHECK(maxEarly > 0.3f);          // it actually fell/sloshed
    CHECK(last.maxSpeed < 0.6f * maxEarly + 0.3f);
    CHECK(last.maxSpeed < 2.0f);
    // Fluid fell to the floor: average height below the box centre.
    double ay = 0.0;
    for (const auto& p : sim.positions()) ay += p.y;
    ay /= double(sim.particleCount());
    CHECK(ay < -0.2);
}

static void testDeterminism() {
    Settings st;
    st.particleCount = 800;
    st.seed = 7;
    Simulation a, b;
    a.reset(st, boxMatrix(Vec3(), Vec3(2, 2, 2)));
    b.reset(st, boxMatrix(Vec3(), Vec3(2, 2, 2)));
    for (int f = 0; f < 90; ++f) {
        a.step(1.0f / 60.0f);
        b.step(1.0f / 60.0f);
    }
    CHECK(a.positions().size() == b.positions().size());
    CHECK(std::memcmp(a.positions().data(), b.positions().data(), a.positions().size() * sizeof(Vec3)) == 0);
    CHECK(std::memcmp(a.velocities().data(), b.velocities().data(), a.velocities().size() * sizeof(Vec3)) == 0);
    CHECK(a.foam().size() == b.foam().size());
    // A different seed gives a different (but valid) result.
    Settings st2 = st;
    st2.seed = 8;
    Simulation c;
    c.reset(st2, boxMatrix(Vec3(), Vec3(2, 2, 2)));
    for (int f = 0; f < 90; ++f) c.step(1.0f / 60.0f);
    CHECK(std::memcmp(a.positions().data(), c.positions().data(), a.positions().size() * sizeof(Vec3)) != 0);
    CHECK(allFinite(c));
}

static void testRotatedMovingBox() {
    Settings st;
    st.particleCount = 1500;
    Simulation sim;
    Mat4 m = Mat4::translation(Vec3(5, 1, -2)) * Mat4::rotation(Quat::fromAxisAngle(Vec3(0, 0, 1), 0.35f)) * Mat4::scale(Vec3(3, 2, 1.5f));
    sim.reset(st, m);
    for (int f = 0; f < 120; ++f) sim.step(1.0f / 60.0f);
    // Slide the container sideways: particles are dragged along by the walls.
    for (int f = 0; f < 120; ++f) {
        Mat4 mm = Mat4::translation(Vec3(5 + 0.01f * f, 1, -2)) * Mat4::rotation(Quat::fromAxisAngle(Vec3(0, 0, 1), 0.35f)) *
                  Mat4::scale(Vec3(3, 2, 1.5f));
        sim.setTransform(mm);
        sim.step(1.0f / 60.0f);
    }
    for (int f = 0; f < 30; ++f) sim.step(1.0f / 60.0f);
    CHECK(allFinite(sim));
    int outside = 0;
    for (const auto& p : sim.positions()) outside += sim.insideBox(p, 1e-2f) ? 0 : 1;
    CHECK(outside == 0);
}

static void testFoam() {
    Settings st;
    st.particleCount = 2500;
    st.foamEnabled = true;
    st.lifetimeMin = 0.5f;
    st.lifetimeMax = 1.0f;
    Simulation sim;
    // Tall drop into a wide tank => splashes => foam.
    st.spawnCentre = Vec3(-0.3f, 0.3f, 0.0f);
    sim.reset(st, boxMatrix(Vec3(), Vec3(4, 3, 1.5f)));
    int peak = 0;
    for (int f = 0; f < 240; ++f) {
        sim.step(1.0f / 60.0f);
        peak = std::max(peak, int(sim.foam().size()));
        for (const auto& fp : sim.foam()) {
            if (!std::isfinite(fp.position.x) || !sim.insideBox(fp.position, 1e-2f)) { CHECK(false); return; }
        }
    }
    std::printf("  foam peak=%d final=%zu\n", peak, sim.foam().size());
    CHECK(peak > 0);
    CHECK(peak <= st.maxFoamParticles);
    // Lifetimes expire once the fluid calms down.
    for (int f = 0; f < 600; ++f) sim.step(1.0f / 60.0f);
    CHECK(int(sim.foam().size()) < peak);
    // Foam disabled => none.
    Settings nf = st;
    nf.foamEnabled = false;
    Simulation s2;
    s2.reset(nf, boxMatrix(Vec3(), Vec3(4, 3, 1.5f)));
    for (int f = 0; f < 60; ++f) s2.step(1.0f / 60.0f);
    CHECK(s2.foam().empty());
}

static void testEdgeCases() {
    Settings st;
    st.particleCount = 1;
    Simulation one;
    one.reset(st, boxMatrix(Vec3(), Vec3(1, 1, 1)));
    for (int f = 0; f < 120; ++f) one.step(1.0f / 60.0f);
    CHECK(allFinite(one));
    CHECK(one.insideBox(one.positions()[0]));
    CHECK(one.positions()[0].y < -0.45f);  // fell to the floor
    // Bad dt is ignored; sanitize clamps nonsense.
    StepStats s = one.step(-1.0f);
    CHECK(s.substeps == 0);
    s = one.step(std::nanf(""));
    CHECK(s.substeps == 0);
    Settings bad;
    bad.particleCount = -5;
    bad.smoothingRadius = 0.0f;
    bad.iterationsPerFrame = 0;
    Settings ok = Simulation::sanitize(bad);
    CHECK(ok.particleCount == 1 && ok.smoothingRadius > 0.0f && ok.iterationsPerFrame == 1);
    // Uninitialised step is a no-op.
    Simulation none;
    CHECK(none.step(0.016f).substeps == 0);
}

static void testPerformance() {
    Settings st;
    st.particleCount = 4096;
    Simulation sim;
    sim.reset(st, boxMatrix(Vec3(), Vec3(4, 3, 2)));
    auto t0 = std::chrono::steady_clock::now();
    for (int f = 0; f < 30; ++f) sim.step(1.0f / 60.0f);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 30.0;
    std::printf("  4096 particles: %.2f ms/frame (3 substeps + foam)\n", ms);
    CHECK(allFinite(sim));
}

int main() {
    testKernels();
    testSpawn();
    testSettleAndDensity();
    testDeterminism();
    testRotatedMovingBox();
    testFoam();
    testEdgeCases();
    testPerformance();
    std::printf("\nPassed: %d, Failed: %d\n", passCount, failCount);
    return failCount > 0 ? 1 : 0;
}
