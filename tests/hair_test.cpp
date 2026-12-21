// ============================================================================
// FM Engine — Hair / Fur Strand System Tests (Step 28u)
// ----------------------------------------------------------------------------
// Tests for the hair/fur strand system: config, materials, strands,
// segments, simulation, Verlet integration, distance constraints,
// bending constraints, wind, gravity, tangents, stats, and system.
// ============================================================================

#include "rendering/Hair.h"

#include <cstdio>
#include <cmath>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_passed++; } \
    else { g_failed++; std::printf("FAIL: %s\n", msg); } \
} while(0)

#define CHECK_NEAR(a, b, eps, msg) do { \
    float _d = std::fabs((float)(a) - (float)(b)); \
    if (_d < (eps)) { g_passed++; } \
    else { g_failed++; std::printf("FAIL: %s (got %f, expected %f, diff %f)\n", \
        msg, (float)(a), (float)(b), _d); } \
} while(0)

// ============================================================================
// Config tests
// ============================================================================

static void test_config_defaults() {
    fm::StrandConfig cfg;
    CHECK_NEAR(cfg.gravity.y, -9.81f, 0.01f, "config default gravity");
    CHECK_NEAR(cfg.wind.x, 0.0f, 0.001f, "config default wind x");
    CHECK_NEAR(cfg.damping, 0.98f, 0.001f, "config default damping");
    CHECK(cfg.constraintIterations == 3, "config default iterations");
    CHECK(cfg.defaultSegments == 8, "config default segments");
    CHECK_NEAR(cfg.defaultSegmentLength, 0.1f, 0.001f, "config default seg length");
    CHECK_NEAR(cfg.bendingStiffness, 0.5f, 0.001f, "config default bending stiffness");
    CHECK(cfg.enableBending, "config default bending enabled");
    CHECK(cfg.enableWind, "config default wind enabled");
    CHECK(cfg.enableGravity, "config default gravity enabled");
}

static void test_config_set() {
    fm::StrandConfig cfg;
    cfg.gravity = fm::Vec3(0, -5.0f, 0);
    cfg.wind = fm::Vec3(1, 0, 0);
    cfg.damping = 0.9f;
    cfg.constraintIterations = 5;
    cfg.enableBending = false;

    CHECK_NEAR(cfg.gravity.y, -5.0f, 0.001f, "config set gravity");
    CHECK_NEAR(cfg.wind.x, 1.0f, 0.001f, "config set wind x");
    CHECK_NEAR(cfg.damping, 0.9f, 0.001f, "config set damping");
    CHECK(cfg.constraintIterations == 5, "config set iterations");
    CHECK(!cfg.enableBending, "config set bending disabled");
}

// ============================================================================
// Material tests
// ============================================================================

static void test_material_defaults() {
    fm::HairMaterial mat;
    CHECK_NEAR(mat.color.x, 0.4f, 0.001f, "material default r");
    CHECK_NEAR(mat.color.y, 0.3f, 0.001f, "material default g");
    CHECK_NEAR(mat.color.z, 0.2f, 0.001f, "material default b");
    CHECK_NEAR(mat.anisotropy, 0.5f, 0.001f, "material default anisotropy");
    CHECK_NEAR(mat.roughness, 0.3f, 0.001f, "material default roughness");
    CHECK_NEAR(mat.opacity, 1.0f, 0.001f, "material default opacity");
    CHECK(mat.enabled, "material default enabled");
}

static void test_material_set() {
    fm::HairMaterial mat;
    mat.color = fm::Vec3(0.8f, 0.6f, 0.4f);
    mat.anisotropy = 0.8f;
    mat.roughness = 0.2f;
    mat.opacity = 0.9f;
    mat.enabled = false;

    CHECK_NEAR(mat.color.x, 0.8f, 0.001f, "material set r");
    CHECK_NEAR(mat.anisotropy, 0.8f, 0.001f, "material set anisotropy");
    CHECK_NEAR(mat.roughness, 0.2f, 0.001f, "material set roughness");
    CHECK_NEAR(mat.opacity, 0.9f, 0.001f, "material set opacity");
    CHECK(!mat.enabled, "material set disabled");
}

// ============================================================================
// Strand tests
// ============================================================================

static void test_strand_creation() {
    fm::Strand strand(5, 0.2f);
    CHECK(strand.segmentCount() == 5, "strand segment count");
    CHECK(strand.valid(), "strand valid");
}

static void test_strand_segment_positions() {
    fm::Strand strand(4, 0.1f);
    // Default: vertical strand going down.
    CHECK_NEAR(strand.segment(0).position.y, 0.0f, 0.001f, "strand seg 0 y");
    CHECK_NEAR(strand.segment(1).position.y, -0.1f, 0.001f, "strand seg 1 y");
    CHECK_NEAR(strand.segment(3).position.y, -0.3f, 0.001f, "strand seg 3 y");
}

static void test_strand_root_flag() {
    fm::Strand strand(3, 0.1f);
    CHECK(strand.segment(0).isRoot, "strand root isRoot");
    CHECK(!strand.segment(1).isRoot, "strand non-root isRoot");
    CHECK(!strand.segment(2).isRoot, "strand non-root isRoot");
}

static void test_strand_root_inv_mass() {
    fm::Strand strand(3, 0.1f);
    CHECK_NEAR(strand.segment(0).invMass, 0.0f, 0.001f, "strand root invMass");
    CHECK_NEAR(strand.segment(1).invMass, 1.0f, 0.001f, "strand non-root invMass");
}

static void test_strand_set_root_position() {
    fm::Strand strand(3, 0.1f);
    strand.setRootPosition(fm::Vec3(1.0f, 2.0f, 3.0f));
    CHECK_NEAR(strand.segment(0).position.x, 1.0f, 0.001f, "strand set root x");
    CHECK_NEAR(strand.segment(0).position.y, 2.0f, 0.001f, "strand set root y");
    CHECK_NEAR(strand.segment(0).position.z, 3.0f, 0.001f, "strand set root z");
}

static void test_strand_root_position() {
    fm::Strand strand(3, 0.1f);
    strand.setRootPosition(fm::Vec3(5.0f, 10.0f, 15.0f));
    fm::Vec3 root = strand.rootPosition();
    CHECK_NEAR(root.x, 5.0f, 0.001f, "strand rootPosition x");
    CHECK_NEAR(root.y, 10.0f, 0.001f, "strand rootPosition y");
    CHECK_NEAR(root.z, 15.0f, 0.001f, "strand rootPosition z");
}

static void test_strand_tip_position() {
    fm::Strand strand(3, 0.1f);
    // Tip should be at -0.2 in y.
    fm::Vec3 tip = strand.tipPosition();
    CHECK_NEAR(tip.y, -0.2f, 0.001f, "strand tip y");
}

static void test_strand_set_segment_length() {
    fm::Strand strand(3, 0.1f);
    strand.setSegmentLength(0.2f);
    CHECK_NEAR(strand.segment(0).restLength, 0.2f, 0.001f, "strand set seg len 0");
    CHECK_NEAR(strand.segment(1).restLength, 0.2f, 0.001f, "strand set seg len 1");
    CHECK_NEAR(strand.segment(2).restLength, 0.2f, 0.001f, "strand set seg len 2");
}

static void test_strand_total_length() {
    fm::Strand strand(4, 0.1f);
    // 3 segments * 0.1 = 0.3
    CHECK_NEAR(strand.totalLength(), 0.3f, 0.01f, "strand total length");
}

static void test_strand_direction() {
    fm::Strand strand(3, 0.1f);
    fm::Vec3 dir = strand.direction();
    // Should point down (0, -1, 0).
    CHECK_NEAR(dir.y, -1.0f, 0.01f, "strand direction y");
    CHECK_NEAR(dir.length(), 1.0f, 0.01f, "strand direction length");
}

static void test_strand_resize() {
    fm::Strand strand(3, 0.1f);
    strand.resize(5, 0.2f);
    CHECK(strand.segmentCount() == 5, "strand resize count");
    CHECK_NEAR(strand.segment(0).position.y, 0.0f, 0.001f, "strand resize root y");
    CHECK_NEAR(strand.segment(4).position.y, -0.8f, 0.001f, "strand resize tip y");
}

static void test_strand_empty() {
    fm::Strand strand(0, 0.1f);
    // resize clamps to at least 1 segment.
    CHECK(strand.segmentCount() >= 1, "strand empty count");
}

// ============================================================================
// Simulation tests
// ============================================================================

static void test_simulation_gravity() {
    fm::StrandConfig cfg;
    cfg.enableWind = false;  // disable wind
    cfg.enableBending = false;
    cfg.constraintIterations = 1;
    fm::StrandSimulation sim(cfg);

    fm::Strand strand(5, 0.1f);
    float prevTipY = strand.tipPosition().y;
    sim.simulate(strand, 0.016f);
    float newTipY = strand.tipPosition().y;
    // Gravity pulls strand down, tip should go lower.
    CHECK(newTipY < prevTipY, "simulation gravity pulls down");
}

static void test_simulation_root_pinned() {
    fm::StrandConfig cfg;
    fm::StrandSimulation sim(cfg);
    fm::Strand strand(5, 0.1f);
    strand.setRootPosition(fm::Vec3(0, 10, 0));

    fm::Vec3 rootBefore = strand.segment(0).position;
    sim.simulate(strand, 0.016f);
    fm::Vec3 rootAfter = strand.segment(0).position;
    CHECK_NEAR(rootAfter.x, rootBefore.x, 0.001f, "sim root pinned x");
    CHECK_NEAR(rootAfter.y, rootBefore.y, 0.001f, "sim root pinned y");
    CHECK_NEAR(rootAfter.z, rootBefore.z, 0.001f, "sim root pinned z");
}

static void test_simulation_distance_constraint() {
    fm::StrandConfig cfg;
    cfg.enableGravity = false;
    cfg.enableWind = false;
    cfg.enableBending = false;
    cfg.constraintIterations = 10;
    fm::StrandSimulation sim(cfg);

    fm::Strand strand(3, 0.1f);
    // Manually move segment 1 far away to stress the constraint.
    strand.segment(1).position = fm::Vec3(0.5f, 0.5f, 0.0f);
    strand.segment(2).position = fm::Vec3(1.0f, 1.0f, 0.0f);

    sim.simulate(strand, 0.016f);
    // After solving, distance should be near rest length.
    fm::Vec3 dir = strand.segment(2).position - strand.segment(1).position;
    float dist = dir.length();
    CHECK_NEAR(dist, 0.1f, 0.02f, "sim distance constraint");
}

static void test_simulation_damping() {
    fm::StrandConfig cfg;
    cfg.enableGravity = false;
    cfg.enableWind = false;
    cfg.enableBending = false;
    cfg.damping = 0.5f;  // heavy damping
    cfg.constraintIterations = 1;
    fm::StrandSimulation sim(cfg);

    fm::Strand strand(2, 0.1f);
    // Give a big initial velocity to segment 1.
    strand.segment(1).position = fm::Vec3(0.5f, 0.0f, 0.0f);
    strand.segment(1).prevPosition = fm::Vec3(0.0f, 0.0f, 0.0f);

    sim.simulate(strand, 0.016f);
    // With damping 0.5, the velocity is halved.
    // The new position should be less than 0.5.
    float x = strand.segment(1).position.x;
    CHECK(x < 0.5f, "sim damping reduces velocity");
}

static void test_simulation_no_gravity() {
    fm::StrandConfig cfg;
    cfg.enableGravity = false;
    cfg.enableWind = false;
    cfg.enableBending = false;
    cfg.constraintIterations = 1;
    fm::StrandSimulation sim(cfg);

    fm::Strand strand(3, 0.1f);
    fm::Vec3 tipBefore = strand.tipPosition();
    sim.simulate(strand, 0.016f);
    fm::Vec3 tipAfter = strand.tipPosition();
    // No gravity = no change.
    CHECK_NEAR(tipAfter.x, tipBefore.x, 0.001f, "sim no gravity x");
    CHECK_NEAR(tipAfter.y, tipBefore.y, 0.001f, "sim no gravity y");
}

static void test_simulation_wind() {
    fm::StrandConfig cfg;
    cfg.enableGravity = false;
    cfg.enableBending = false;
    cfg.constraintIterations = 1;
    cfg.wind = fm::Vec3(2.0f, 0.0f, 0.0f);
    fm::StrandSimulation sim(cfg);

    fm::Strand strand(5, 0.1f);
    float prevTipX = strand.tipPosition().x;
    sim.simulate(strand, 0.016f);
    float newTipX = strand.tipPosition().x;
    // Wind pushes strand in +x direction.
    CHECK(newTipX > prevTipX, "sim wind pushes +x");
}

static void test_simulation_bending_stability() {
    fm::StrandConfig cfg;
    cfg.enableGravity = false;
    cfg.enableWind = false;
    cfg.enableBending = true;
    cfg.bendingStiffness = 0.5f;
    cfg.constraintIterations = 5;
    fm::StrandSimulation sim(cfg);

    fm::Strand strand(5, 0.1f);
    // Straight strand, after simulation should stay roughly straight.
    sim.simulate(strand, 0.016f);
    sim.simulate(strand, 0.016f);
    sim.simulate(strand, 0.016f);

    // Check the strand is roughly straight by checking segment directions
    // are roughly parallel.
    fm::Vec3 dir0 = fm::StrandSimulation::segmentDirection(strand, 0);
    fm::Vec3 dir1 = fm::StrandSimulation::segmentDirection(strand, 1);
    float dot = dir0.x * dir1.x + dir0.y * dir1.y + dir0.z * dir1.z;
    CHECK(dot > 0.9f, "sim bending keeps strand straight");
}

// ============================================================================
// Tangent / direction tests
// ============================================================================

static void test_segment_direction() {
    fm::Strand strand(4, 0.1f);
    fm::Vec3 dir = fm::StrandSimulation::segmentDirection(strand, 0);
    CHECK_NEAR(dir.y, -1.0f, 0.01f, "segment direction y");
    CHECK_NEAR(dir.length(), 1.0f, 0.01f, "segment direction length");
}

static void test_segment_direction_invalid() {
    fm::Strand strand(3, 0.1f);
    // Index out of range should return default.
    fm::Vec3 dir = fm::StrandSimulation::segmentDirection(strand, 5);
    CHECK_NEAR(dir.y, -1.0f, 0.01f, "segment direction invalid default");
}

static void test_tangent_at_middle() {
    fm::Strand strand(5, 0.1f);
    fm::Vec3 tan = fm::StrandSimulation::tangentAt(strand, 2);
    // Should be roughly pointing down.
    CHECK_NEAR(tan.y, -1.0f, 0.05f, "tangent middle y");
    CHECK_NEAR(tan.length(), 1.0f, 0.05f, "tangent middle length");
}

static void test_tangent_at_end() {
    fm::Strand strand(5, 0.1f);
    fm::Vec3 tan = fm::StrandSimulation::tangentAt(strand, 0);
    CHECK_NEAR(tan.y, -1.0f, 0.05f, "tangent end y");
    tan = fm::StrandSimulation::tangentAt(strand, 4);
    CHECK_NEAR(tan.y, -1.0f, 0.05f, "tangent end y2");
}

// ============================================================================
// HairSystem tests
// ============================================================================

static void test_system_add_strand() {
    fm::HairSystem sys;
    int idx = sys.addStrand(fm::Vec3(0, 1, 0), 5, 0.1f);
    CHECK(idx == 0, "system add strand index");
    CHECK(sys.strandCount() == 1, "system strand count");
}

static void test_system_add_strand_with_material() {
    fm::HairSystem sys;
    fm::HairMaterial mat;
    mat.color = fm::Vec3(1.0f, 0.0f, 0.0f);
    sys.addStrand(fm::Vec3(0, 1, 0), 3, 0.1f, mat);
    CHECK_NEAR(sys.strand(0).material.color.x, 1.0f, 0.001f, "system material r");
}

static void test_system_add_strand_object() {
    fm::HairSystem sys;
    fm::Strand strand(4, 0.1f);
    strand.setRootPosition(fm::Vec3(1, 2, 3));
    sys.addStrand(strand);
    CHECK(sys.strandCount() == 1, "system add strand obj count");
    CHECK_NEAR(sys.strand(0).rootPosition().x, 1.0f, 0.001f, "system add strand obj root x");
}

static void test_system_remove_strand() {
    fm::HairSystem sys;
    sys.addStrand(fm::Vec3(0, 1, 0), 3);
    sys.addStrand(fm::Vec3(1, 1, 0), 3);
    sys.addStrand(fm::Vec3(2, 1, 0), 3);
    CHECK(sys.strandCount() == 3, "system remove before count");
    sys.removeStrand(1);
    CHECK(sys.strandCount() == 2, "system remove after count");
}

static void test_system_clear_strands() {
    fm::HairSystem sys;
    sys.addStrand(fm::Vec3(0, 1, 0), 3);
    sys.addStrand(fm::Vec3(1, 1, 0), 3);
    sys.clearStrands();
    CHECK(sys.strandCount() == 0, "system clear count");
}

static void test_system_simulate() {
    fm::HairSystem sys;
    sys.setGravity(fm::Vec3(0, -9.81f, 0));
    sys.setWind(fm::Vec3(0, 0, 0));
    sys.addStrand(fm::Vec3(0, 1, 0), 5, 0.1f);

    float tipBefore = sys.strand(0).tipPosition().y;
    sys.simulate(0.016f);
    float tipAfter = sys.strand(0).tipPosition().y;
    CHECK(tipAfter < tipBefore, "system simulate gravity");
}

static void test_system_wind() {
    fm::HairSystem sys;
    sys.addStrand(fm::Vec3(0, 0, 0), 5, 0.1f);
    sys.setWind(fm::Vec3(5.0f, 0, 0));
    sys.simulate(0.016f);
    float tipX = sys.strand(0).tipPosition().x;
    CHECK(tipX > 0.0f, "system wind pushes +x");
}

static void test_system_gravity_set() {
    fm::HairSystem sys;
    sys.setGravity(fm::Vec3(0, -5.0f, 0));
    CHECK_NEAR(sys.config().gravity.y, -5.0f, 0.001f, "system gravity set");
}

static void test_system_wind_set() {
    fm::HairSystem sys;
    sys.setWind(fm::Vec3(3.0f, 0, 0));
    CHECK_NEAR(sys.config().wind.x, 3.0f, 0.001f, "system wind set");
}

static void test_system_stats() {
    fm::HairSystem sys;
    sys.addStrand(fm::Vec3(0, 1, 0), 4, 0.1f);
    sys.addStrand(fm::Vec3(1, 1, 0), 6, 0.1f);
    CHECK(sys.stats().strandCount == 2, "system stats strand count");
    CHECK(sys.stats().totalSegments == 10, "system stats total segments");
}

static void test_system_stats_simulation() {
    fm::HairSystem sys;
    sys.addStrand(fm::Vec3(0, 1, 0), 4, 0.1f);
    sys.simulate(0.016f);
    CHECK(sys.stats().simulationSteps == 1, "system stats sim steps");
    sys.simulate(0.016f);
    CHECK(sys.stats().simulationSteps == 2, "system stats sim steps 2");
}

static void test_system_total_length() {
    fm::HairSystem sys;
    sys.addStrand(fm::Vec3(0, 1, 0), 4, 0.1f);
    // 3 segments * 0.1 = 0.3
    CHECK_NEAR(sys.totalLength(), 0.3f, 0.01f, "system total length");
}

static void test_system_tangent_at() {
    fm::HairSystem sys;
    sys.addStrand(fm::Vec3(0, 1, 0), 5, 0.1f);
    fm::Vec3 tan = sys.tangentAt(0, 2);
    CHECK_NEAR(tan.y, -1.0f, 0.05f, "system tangent y");
}

static void test_system_tangent_at_invalid() {
    fm::HairSystem sys;
    sys.addStrand(fm::Vec3(0, 1, 0), 3, 0.1f);
    fm::Vec3 tan = sys.tangentAt(5, 2);
    CHECK_NEAR(tan.y, -1.0f, 0.01f, "system tangent invalid default");
}

static void test_system_config_set() {
    fm::HairSystem sys;
    fm::StrandConfig cfg;
    cfg.damping = 0.9f;
    cfg.constraintIterations = 5;
    sys.setConfig(cfg);
    CHECK_NEAR(sys.config().damping, 0.9f, 0.001f, "system config set damping");
    CHECK(sys.config().constraintIterations == 5, "system config set iterations");
}

static void test_system_empty_simulate() {
    fm::HairSystem sys;
    sys.simulate(0.016f);
    CHECK(sys.strandCount() == 0, "system empty simulate");
}

static void test_system_reset_stats() {
    fm::HairSystem sys;
    sys.addStrand(fm::Vec3(0, 1, 0), 4, 0.1f);
    sys.simulate(0.016f);
    sys.resetStats();
    CHECK(sys.stats().simulationSteps == 0, "system reset stats steps");
    CHECK(sys.stats().strandCount == 1, "system reset stats strand count");
}

// ============================================================================
// Integrated pipeline test
// ============================================================================

static void test_full_pipeline() {
    fm::HairSystem sys;
    fm::StrandConfig cfg;
    cfg.enableGravity = true;
    cfg.enableWind = true;
    cfg.enableBending = true;
    cfg.constraintIterations = 3;
    sys.setConfig(cfg);

    // Add a hair strand.
    fm::HairMaterial mat;
    mat.color = fm::Vec3(0.5f, 0.3f, 0.1f);
    sys.addStrand(fm::Vec3(0.0f, 1.0f, 0.0f), 10, 0.05f, mat);

    float initialTipY = sys.strand(0).tipPosition().y;

    // Simulate many steps.
    for (int i = 0; i < 60; ++i) {
        sys.simulate(0.016f);
    }

    float finalTipY = sys.strand(0).tipPosition().y;
    // Gravity should pull the strand down.
    CHECK(finalTipY < initialTipY, "full pipeline gravity effect");

    // Stats should be updated.
    CHECK(sys.stats().simulationSteps == 60, "full pipeline sim steps");
    CHECK(sys.stats().strandCount == 1, "full pipeline strand count");

    // Strand should still be valid.
    CHECK(sys.strand(0).valid(), "full pipeline strand valid");
}

static void test_multiple_strands_independent() {
    fm::HairSystem sys;
    sys.addStrand(fm::Vec3(-1.0f, 1.0f, 0.0f), 5, 0.1f);
    sys.addStrand(fm::Vec3(1.0f, 1.0f, 0.0f), 5, 0.1f);

    // First strand tip x should not affect second.
    (void)sys.strand(0).tipPosition().x;
    (void)sys.strand(1).tipPosition().x;

    for (int i = 0; i < 30; ++i) {
        sys.simulate(0.016f);
    }

    // Roots should remain at their positions.
    CHECK_NEAR(sys.strand(0).rootPosition().x, -1.0f, 0.001f, "multi strand 0 root x");
    CHECK_NEAR(sys.strand(1).rootPosition().x, 1.0f, 0.001f, "multi strand 1 root x");
}

static void test_strand_convergence() {
    // Simulate a strand with gravity and check it settles toward
    // a downward hanging position.
    fm::HairSystem sys;
    sys.setGravity(fm::Vec3(0, -9.81f, 0));
    sys.setWind(fm::Vec3(0, 0, 0));
    sys.addStrand(fm::Vec3(0.0f, 2.0f, 0.0f), 8, 0.1f);

    fm::Vec3 tipBefore;
    for (int i = 0; i < 100; ++i) {
        sys.simulate(0.016f);
    }

    // Tip should be below the root.
    fm::Vec3 tip = sys.strand(0).tipPosition();
    CHECK(tip.y < sys.strand(0).rootPosition().y, "strand convergence tip below root");

    // Strand direction should point downward.
    fm::Vec3 dir = sys.strand(0).direction();
    CHECK(dir.y < 0.0f, "strand convergence direction down");
}

static void test_strand_under_wind_sway() {
    // A strand under wind should sway toward the wind direction.
    fm::HairSystem sys;
    sys.setGravity(fm::Vec3(0, -2.0f, 0));  // light gravity
    sys.setWind(fm::Vec3(3.0f, 0.0f, 0.0f));
    sys.addStrand(fm::Vec3(0.0f, 1.0f, 0.0f), 6, 0.1f);

    for (int i = 0; i < 50; ++i) {
        sys.simulate(0.016f);
    }

    fm::Vec3 tip = sys.strand(0).tipPosition();
    // Tip should have moved in the wind direction (+x).
    CHECK(tip.x > 0.0f, "strand wind sway +x");
}

static void test_strand_length_preservation() {
    // After simulation, strand total length should be close to
    // the sum of rest lengths.
    fm::HairSystem sys;
    sys.setGravity(fm::Vec3(0, -9.81f, 0));
    sys.setWind(fm::Vec3(2.0f, 0.0f, 0.0f));
    sys.addStrand(fm::Vec3(0.0f, 1.0f, 0.0f), 8, 0.1f);

    float expectedLen = 7.0f * 0.1f;  // 7 segments

    for (int i = 0; i < 30; ++i) {
        sys.simulate(0.016f);
    }

    float actualLen = sys.strand(0).totalLength();
    CHECK_NEAR(actualLen, expectedLen, 0.1f, "strand length preservation");
}

static void test_strand_root_mass_zero() {
    // Root segment should have zero invMass.
    fm::Strand strand(3, 0.1f);
    CHECK_NEAR(strand.segment(0).invMass, 0.0f, 0.001f, "root zero mass");
}

static void test_strand_material_per_strand() {
    fm::HairSystem sys;
    fm::HairMaterial mat1;
    mat1.color = fm::Vec3(1.0f, 0.0f, 0.0f);
    fm::HairMaterial mat2;
    mat2.color = fm::Vec3(0.0f, 1.0f, 0.0f);

    sys.addStrand(fm::Vec3(0, 1, 0), 3, 0.1f, mat1);
    sys.addStrand(fm::Vec3(1, 1, 0), 3, 0.1f, mat2);

    CHECK_NEAR(sys.strand(0).material.color.x, 1.0f, 0.001f, "strand 0 material r");
    CHECK_NEAR(sys.strand(1).material.color.y, 1.0f, 0.001f, "strand 1 material g");
}

static void test_strand_remove_invalid() {
    fm::HairSystem sys;
    sys.removeStrand(0);  // no strands yet
    sys.removeStrand(-1);
    CHECK(sys.strandCount() == 0, "strand remove invalid count");
}

static void test_strand_add_after_clear() {
    fm::HairSystem sys;
    sys.addStrand(fm::Vec3(0, 1, 0), 3);
    sys.clearStrands();
    sys.addStrand(fm::Vec3(0, 2, 0), 4);
    CHECK(sys.strandCount() == 1, "strand add after clear count");
    CHECK(sys.strand(0).segmentCount() == 4, "strand add after clear segments");
}

static void test_strand_simulation_config_change() {
    fm::StrandSimulation sim;
    fm::StrandConfig cfg;
    cfg.damping = 0.8f;
    cfg.constraintIterations = 10;
    sim.setConfig(cfg);

    CHECK_NEAR(sim.config().damping, 0.8f, 0.001f, "sim config change damping");
    CHECK(sim.config().constraintIterations == 10, "sim config change iterations");
}

static void test_strand_bending_disabled() {
    fm::StrandConfig cfg;
    cfg.enableBending = false;
    cfg.enableGravity = false;
    cfg.enableWind = false;
    cfg.constraintIterations = 3;
    fm::StrandSimulation sim(cfg);

    fm::Strand strand(5, 0.1f);
    // Introduce a bend.
    strand.segment(2).position = fm::Vec3(0.2f, -0.2f, 0.0f);
    strand.segment(3).position = fm::Vec3(0.2f, -0.3f, 0.0f);

    sim.simulate(strand, 0.016f);
    // With bending disabled, the bend should not be corrected.
    // The segment direction should still show the bend.
    fm::Vec3 dir0 = fm::StrandSimulation::segmentDirection(strand, 1);
    fm::Vec3 dir1 = fm::StrandSimulation::segmentDirection(strand, 2);
    // These should not be parallel (bend preserved).
    float dot = dir0.x * dir1.x + dir0.y * dir1.y + dir0.z * dir1.z;
    CHECK(dot < 0.99f, "bending disabled preserves bend");
}

static void test_strand_bending_enabled() {
    fm::StrandConfig cfg;
    cfg.enableBending = true;
    cfg.enableGravity = false;
    cfg.enableWind = false;
    cfg.bendingStiffness = 1.0f;
    cfg.constraintIterations = 10;
    fm::StrandSimulation sim(cfg);

    fm::Strand strand(5, 0.1f);
    // Introduce a bend.
    strand.segment(2).position = fm::Vec3(0.2f, -0.2f, 0.0f);
    strand.segment(3).position = fm::Vec3(0.2f, -0.3f, 0.0f);

    for (int i = 0; i < 10; ++i) {
        sim.simulate(strand, 0.016f);
    }

    // With bending enabled, the bend should be reduced.
    fm::Vec3 dir0 = fm::StrandSimulation::segmentDirection(strand, 1);
    fm::Vec3 dir1 = fm::StrandSimulation::segmentDirection(strand, 2);
    float dot = dir0.x * dir1.x + dir0.y * dir1.y + dir0.z * dir1.z;
    CHECK(dot > 0.95f, "bending enabled straightens strand");
}

static void test_strand_massive_simulation() {
    // Stress test: many strands, many iterations.
    fm::HairSystem sys;
    fm::StrandConfig config;
    for (int i = 0; i < 50; ++i) {
        sys.addStrand(fm::Vec3(i * 0.1f, 1.0f, 0.0f), 8, 0.05f);
    }

    for (int frame = 0; frame < 30; ++frame) {
        sys.simulate(0.016f);
    }

    CHECK(sys.strandCount() == 50, "massive sim strand count");
    CHECK(sys.stats().simulationSteps == 30, "massive sim steps");
    CHECK(sys.stats().totalSegments == 50 * 8, "massive sim segments");
}

static void test_strand_orientation_change() {
    // After gravity simulation, the strand should hang downward.
    fm::HairSystem sys;
    sys.setGravity(fm::Vec3(0, -9.81f, 0));
    sys.setWind(fm::Vec3(0, 0, 0));
    // Start with a horizontal strand.
    fm::Strand strand(4, 0.1f);
    strand.segment(1).position = fm::Vec3(0.1f, 0.0f, 0.0f);
    strand.segment(2).position = fm::Vec3(0.2f, 0.0f, 0.0f);
    strand.segment(3).position = fm::Vec3(0.3f, 0.0f, 0.0f);
    sys.addStrand(strand);

    for (int i = 0; i < 50; ++i) {
        sys.simulate(0.016f);
    }

    fm::Vec3 dir = sys.strand(0).direction();
    // After gravity, the strand should point downward.
    CHECK(dir.y < 0.0f, "strand orientation changes to down");
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::printf("=== Hair/Fur Strand System Tests ===\n\n");

    // Config
    std::printf("-- Config --\n");
    test_config_defaults();
    test_config_set();

    // Material
    std::printf("-- Material --\n");
    test_material_defaults();
    test_material_set();

    // Strand
    std::printf("-- Strand --\n");
    test_strand_creation();
    test_strand_segment_positions();
    test_strand_root_flag();
    test_strand_root_inv_mass();
    test_strand_set_root_position();
    test_strand_root_position();
    test_strand_tip_position();
    test_strand_set_segment_length();
    test_strand_total_length();
    test_strand_direction();
    test_strand_resize();
    test_strand_empty();

    // Simulation
    std::printf("-- Simulation --\n");
    test_simulation_gravity();
    test_simulation_root_pinned();
    test_simulation_distance_constraint();
    test_simulation_damping();
    test_simulation_no_gravity();
    test_simulation_wind();
    test_simulation_bending_stability();

    // Tangent / direction
    std::printf("-- Tangent/Direction --\n");
    test_segment_direction();
    test_segment_direction_invalid();
    test_tangent_at_middle();
    test_tangent_at_end();

    // HairSystem
    std::printf("-- HairSystem --\n");
    test_system_add_strand();
    test_system_add_strand_with_material();
    test_system_add_strand_object();
    test_system_remove_strand();
    test_system_clear_strands();
    test_system_simulate();
    test_system_wind();
    test_system_gravity_set();
    test_system_wind_set();
    test_system_stats();
    test_system_stats_simulation();
    test_system_total_length();
    test_system_tangent_at();
    test_system_tangent_at_invalid();
    test_system_config_set();
    test_system_empty_simulate();
    test_system_reset_stats();

    // Full pipeline
    std::printf("-- Full Pipeline --\n");
    test_full_pipeline();
    test_multiple_strands_independent();
    test_strand_convergence();
    test_strand_under_wind_sway();
    test_strand_length_preservation();
    test_strand_root_mass_zero();
    test_strand_material_per_strand();
    test_strand_remove_invalid();
    test_strand_add_after_clear();
    test_strand_simulation_config_change();
    test_strand_bending_disabled();
    test_strand_bending_enabled();
    test_strand_massive_simulation();
    test_strand_orientation_change();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
