// ============================================================================
// FM Engine — Ragdoll & Destruction System Tests (Step 31w)
// ----------------------------------------------------------------------------
// Tests for Ragdoll, Fragment, DestructionVolume, and
// DestructionManager.
//
// License: MIT / FM Engine.
// ============================================================================
#include "physics/RagdollDestruction.h"

#include <cmath>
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

using fm::Ragdoll;
using fm::RagdollDefinition;
using fm::RagdollPart;
using fm::DestructionVolume;
using fm::DestructionManager;
using fm::Fragment;
using fm::PhysicsWorld;
using fm::Vec3;
using fm::Quat;

// ============================================================================
// Ragdoll Definition
// ============================================================================
static void test_ragdoll_definition() {
    std::printf("-- RagdollDefinition --\n");

    auto def = fm::createDefaultRagdoll();
    CHECK(def.name == "Humanoid");
    CHECK(def.parts.size() == 6);

    // Check root part.
    const auto* root = def.getRootPart();
    CHECK(root != nullptr);
    CHECK(root->name == "Torso");
    CHECK(root->parent.empty());

    // Check child parts.
    CHECK(def.getPart("Head") != nullptr);
    CHECK(def.getPart("Head")->parent == "Torso");
    CHECK(def.getPart("LeftArm") != nullptr);
    CHECK(def.getPart("RightArm") != nullptr);
    CHECK(def.getPart("LeftLeg") != nullptr);
    CHECK(def.getPart("RightLeg") != nullptr);

    // Non-existent part.
    CHECK(def.getPart("Nonexistent") == nullptr);
}

// ============================================================================
// Ragdoll Build
// ============================================================================
static void test_ragdoll_build() {
    std::printf("-- Ragdoll: Build --\n");

    PhysicsWorld world;
    auto def = fm::createDefaultRagdoll();
    Ragdoll ragdoll(def, &world);

    CHECK(ragdoll.getPartCount() == 6);
    CHECK(!ragdoll.isActive());

    // Check part names.
    auto names = ragdoll.getPartNames();
    CHECK(names.size() == 6);
    bool hasTorso = false;
    bool hasHead = false;
    for (const auto& n : names) {
        if (n == "Torso") hasTorso = true;
        if (n == "Head") hasHead = true;
    }
    CHECK(hasTorso);
    CHECK(hasHead);
}

// ============================================================================
// Ragdoll Activate / Deactivate
// ============================================================================
static void test_ragdoll_activate() {
    std::printf("-- Ragdoll: Activate/Deactivate --\n");

    PhysicsWorld world;
    auto def = fm::createDefaultRagdoll();
    Ragdoll ragdoll(def, &world);

    ragdoll.activate();
    CHECK(ragdoll.isActive());
    CHECK_NEAR(ragdoll.getBlendWeight(), 1.0f, 0.001f);

    ragdoll.deactivate();
    CHECK(!ragdoll.isActive());
    CHECK_NEAR(ragdoll.getBlendWeight(), 0.0f, 0.001f);
}

// ============================================================================
// Ragdoll Apply Impulse
// ============================================================================
static void test_ragdoll_impulse() {
    std::printf("-- Ragdoll: Apply Impulse --\n");

    PhysicsWorld world;
    auto def = fm::createDefaultRagdoll();
    Ragdoll ragdoll(def, &world);

    ragdoll.activate();

    // Apply large impulse to torso (30kg body, so 1000 N gives ~33 m/s).
    ragdoll.applyImpulse("Torso", Vec3(0.0f, 1000.0f, 0.0f));

    // Update the world to integrate.
    world.step(0.016f);

    // Check velocity is upward (impulse was applied).
    bool movingUp = false;
    for (const auto& b : world.bodies()) {
        if (b.position.y > 0.5f && b.position.y < 1.5f &&
            b.velocity.y > 0.0f) {
            movingUp = true;
            break;
        }
    }
    CHECK(movingUp);
}

// ============================================================================
// Ragdoll Get/Set Position
// ============================================================================
static void test_ragdoll_position() {
    std::printf("-- Ragdoll: Position --\n");

    PhysicsWorld world;
    auto def = fm::createDefaultRagdoll();
    Ragdoll ragdoll(def, &world);

    // Set torso position.
    ragdoll.setPartPosition("Torso", Vec3(5.0f, 2.0f, 3.0f));
    auto pos = ragdoll.getPartPosition("Torso");
    CHECK_NEAR(pos.x, 5.0f, 0.001f);
    CHECK_NEAR(pos.y, 2.0f, 0.001f);
    CHECK_NEAR(pos.z, 3.0f, 0.001f);

    // Non-existent part returns zero.
    auto invalid = ragdoll.getPartPosition("Nonexistent");
    CHECK_NEAR(invalid.x, 0.0f, 0.001f);
}

// ============================================================================
// Ragdoll Blend
// ============================================================================
static void test_ragdoll_blend() {
    std::printf("-- Ragdoll: Blend --\n");

    PhysicsWorld world;
    auto def = fm::createDefaultRagdoll();
    Ragdoll ragdoll(def, &world);

    ragdoll.setBlend(0.5f);
    CHECK(ragdoll.isBlending());
    CHECK_NEAR(ragdoll.getBlendWeight(), 0.5f, 0.001f);

    ragdoll.setBlend(1.0f);
    CHECK(!ragdoll.isBlending());

    ragdoll.setBlend(0.0f);
    CHECK(!ragdoll.isBlending());
}

// ============================================================================
// Ragdoll Reset
// ============================================================================
static void test_ragdoll_reset() {
    std::printf("-- Ragdoll: Reset --\n");

    PhysicsWorld world;
    auto def = fm::createDefaultRagdoll();
    Ragdoll ragdoll(def, &world);

    ragdoll.activate();

    // Move the torso.
    ragdoll.setPartPosition("Torso", Vec3(10.0f, 10.0f, 10.0f));

    // Reset.
    ragdoll.reset();
    auto pos = ragdoll.getPartPosition("Torso");
    CHECK_NEAR(pos.x, 0.0f, 0.001f);  // back to localOffset origin
    CHECK_NEAR(pos.y, 1.0f, 0.001f);  // torso localOffset.y = 1.0
}

// ============================================================================
// Ragdoll Destroy
// ============================================================================
static void test_ragdoll_destroy() {
    std::printf("-- Ragdoll: Destroy --\n");

    PhysicsWorld world;
    auto def = fm::createDefaultRagdoll();
    Ragdoll ragdoll(def, &world);

    ragdoll.activate();
    CHECK(ragdoll.isActive());

    ragdoll.destroy();
    CHECK(!ragdoll.isActive());
    CHECK(ragdoll.getPartCount() == 0);
}

// ============================================================================
// Fragment
// ============================================================================
static void test_fragment_create() {
    std::printf("-- Fragment: Create --\n");

    PhysicsWorld world;
    Vec3 pos(1.0f, 2.0f, 3.0f);
    Vec3 vel(0.0f, 1.0f, 0.0f);
    Vec3 half(0.3f, 0.3f, 0.3f);

    Fragment frag = Fragment::create(pos, vel, half, 1.0f, &world);
    CHECK(frag.alive);
    CHECK(frag.bodyId != 0);
    CHECK_NEAR(frag.position.x, 1.0f, 0.001f);
    CHECK_NEAR(frag.velocity.y, 1.0f, 0.001f);
}

static void test_fragment_update() {
    std::printf("-- Fragment: Update --\n");

    PhysicsWorld world;
    Fragment frag = Fragment::create(Vec3(), Vec3(), Vec3(0.1f, 0.1f, 0.1f),
                                     1.0f, &world);
    CHECK(frag.alive);

    // Update with lifetime.
    for (int i = 0; i < 11; ++i) {
        frag.update(1.0f);
    }
    CHECK(!frag.alive);
}

// ============================================================================
// DestructionVolume
// ============================================================================
static void test_destruction_volume() {
    std::printf("-- DestructionVolume --\n");

    DestructionVolume vol;
    vol.id = "wall";
    vol.name = "Destructible Wall";
    vol.useSphere = true;
    vol.center = Vec3(0.0f, 0.0f, 0.0f);
    vol.radius = 5.0f;
    vol.health = 100.0f;
    vol.damagePerImpact = 25.0f;
    vol.minImpactForce = 10.0f;

    // Contains check.
    CHECK(vol.contains(Vec3(0.0f, 0.0f, 0.0f)));
    CHECK(vol.contains(Vec3(4.0f, 0.0f, 0.0f)));
    CHECK(!vol.contains(Vec3(6.0f, 0.0f, 0.0f)));

    // Impact below minimum force: no damage.
    CHECK(!vol.applyImpact(Vec3(0.0f, 0.0f, 0.0f), 5.0f));
    CHECK_NEAR(vol.health, 100.0f, 0.001f);

    // Impact above minimum: damage.
    CHECK(!vol.applyImpact(Vec3(0.0f, 0.0f, 0.0f), 10.0f));
    CHECK_NEAR(vol.health, 75.0f, 0.001f);

    // Multiple impacts to destroy.
    vol.applyImpact(Vec3(0.0f, 0.0f, 0.0f), 10.0f);  // 50
    vol.applyImpact(Vec3(0.0f, 0.0f, 0.0f), 10.0f);  // 25
    bool destroyed = vol.applyImpact(Vec3(0.0f, 0.0f, 0.0f), 10.0f);  // 0
    CHECK(destroyed);
    CHECK(vol.destroyed);
    CHECK_NEAR(vol.health, 0.0f, 0.001f);

    // No further impacts after destruction.
    CHECK(!vol.applyImpact(Vec3(0.0f, 0.0f, 0.0f), 100.0f));
}

static void test_destruction_volume_box() {
    std::printf("-- DestructionVolume: Box --\n");

    DestructionVolume vol;
    vol.useSphere = false;
    vol.center = Vec3(0.0f, 0.0f, 0.0f);
    vol.boxHalf = Vec3(2.0f, 1.0f, 1.0f);

    CHECK(vol.contains(Vec3(0.0f, 0.0f, 0.0f)));
    CHECK(vol.contains(Vec3(1.9f, 0.9f, 0.9f)));
    CHECK(!vol.contains(Vec3(2.1f, 0.0f, 0.0f)));
    CHECK(!vol.contains(Vec3(0.0f, 1.1f, 0.0f)));
}

// ============================================================================
// DestructionManager
// ============================================================================
static void test_destruction_manager_basic() {
    std::printf("-- DestructionManager: Basic --\n");

    PhysicsWorld world;
    DestructionManager mgr(&world);

    DestructionVolume vol;
    vol.id = "test";
    vol.name = "Test Volume";
    vol.useSphere = true;
    vol.center = Vec3(0.0f, 0.0f, 0.0f);
    vol.radius = 3.0f;
    vol.maxFragments = 5;

    int idx = mgr.addVolume(vol);
    CHECK(idx == 0);
    CHECK(mgr.getVolumeCount() == 1);

    // Get by index.
    CHECK(mgr.getVolume(0) != nullptr);
    CHECK(mgr.getVolume(0)->id == "test");

    // Get by ID.
    CHECK(mgr.getVolume("test") != nullptr);
    CHECK(mgr.getVolume("nonexistent") == nullptr);

    // Get invalid index.
    CHECK(mgr.getVolume(99) == nullptr);
}

static void test_destruction_manager_impact() {
    std::printf("-- DestructionManager: Impact --\n");

    PhysicsWorld world;
    DestructionManager mgr(&world);

    DestructionVolume vol;
    vol.id = "wall";
    vol.useSphere = true;
    vol.center = Vec3(0.0f, 0.0f, 0.0f);
    vol.radius = 5.0f;
    vol.maxFragments = 10;
    mgr.addVolume(vol);

    // Impact below minimum: no destruction.
    CHECK(!mgr.applyImpact(0, Vec3(0.0f, 0.0f, 0.0f), 5.0f));
    CHECK(!mgr.getVolume(0)->destroyed);

    // Impact to destroy.
    bool destroyed = mgr.applyImpact(0, Vec3(0.0f, 0.0f, 0.0f), 100.0f);
    CHECK(destroyed);
    CHECK(mgr.getVolume(0)->destroyed);

    // Fragments should be spawned.
    CHECK(mgr.getFragmentCount() > 0);
    CHECK(mgr.getFragmentCount() <= 10);
}

static void test_destruction_manager_impact_by_id() {
    std::printf("-- DestructionManager: Impact by ID --\n");

    PhysicsWorld world;
    DestructionManager mgr(&world);

    DestructionVolume vol;
    vol.id = "target";
    vol.useSphere = true;
    vol.center = Vec3(0.0f, 0.0f, 0.0f);
    vol.radius = 5.0f;
    mgr.addVolume(vol);

    bool destroyed = mgr.applyImpact("target", Vec3(0.0f, 0.0f, 0.0f), 100.0f);
    CHECK(destroyed);
    CHECK(mgr.getVolume("target")->destroyed);
}

static void test_destruction_manager_damage_at_point() {
    std::printf("-- DestructionManager: Damage at Point --\n");

    PhysicsWorld world;
    DestructionManager mgr(&world);

    DestructionVolume vol;
    vol.id = "zone";
    vol.useSphere = true;
    vol.center = Vec3(0.0f, 0.0f, 0.0f);
    vol.radius = 5.0f;
    mgr.addVolume(vol);

    // Point inside volume.
    mgr.applyDamageAtPoint(Vec3(1.0f, 1.0f, 1.0f), 100.0f);
    CHECK(mgr.getVolume(0)->destroyed);
}

static void test_destruction_manager_update() {
    std::printf("-- DestructionManager: Update --\n");

    PhysicsWorld world;
    DestructionManager mgr(&world);

    DestructionVolume vol;
    vol.id = "test";
    vol.useSphere = true;
    vol.center = Vec3(0.0f, 0.0f, 0.0f);
    vol.radius = 5.0f;
    vol.maxFragments = 3;
    vol.fragmentHalfSize = Vec3(0.1f, 0.1f, 0.1f);
    mgr.addVolume(vol);

    // Destroy to spawn fragments.
    mgr.applyImpact(0, Vec3(0.0f, 0.0f, 0.0f), 100.0f);
    CHECK(mgr.getFragmentCount() > 0);

    // Update past fragment lifetime.
    for (int i = 0; i < 12; ++i) {
        mgr.update(1.0f);
    }
    CHECK(mgr.getFragmentCount() == 0);
}

static void test_destruction_manager_reset() {
    std::printf("-- DestructionManager: Reset --\n");

    PhysicsWorld world;
    DestructionManager mgr(&world);

    DestructionVolume vol;
    vol.id = "test";
    vol.useSphere = true;
    vol.center = Vec3(0.0f, 0.0f, 0.0f);
    vol.radius = 5.0f;
    mgr.addVolume(vol);

    mgr.applyImpact(0, Vec3(0.0f, 0.0f, 0.0f), 100.0f);
    CHECK(mgr.getVolume(0)->destroyed);
    CHECK(mgr.getFragmentCount() > 0);

    mgr.reset();
    CHECK(!mgr.getVolume(0)->destroyed);
    CHECK_NEAR(mgr.getVolume(0)->health, 100.0f, 0.001f);
    CHECK(mgr.getFragmentCount() == 0);
}

// ============================================================================
// Integration: ragdoll + destruction
// ============================================================================
static void test_integration_ragdoll_destruction() {
    std::printf("-- Integration: Ragdoll + Destruction --\n");

    PhysicsWorld world;

    // Create a ragdoll.
    auto def = fm::createDefaultRagdoll();
    Ragdoll ragdoll(def, &world);
    ragdoll.activate();

    // Create a destruction volume.
    DestructionManager dmgMgr(&world);
    DestructionVolume vol;
    vol.id = "environment";
    vol.useSphere = true;
    vol.center = Vec3(0.0f, 0.0f, 0.0f);
    vol.radius = 10.0f;
    vol.maxFragments = 5;
    vol.fragmentHalfSize = Vec3(0.2f, 0.2f, 0.2f);
    dmgMgr.addVolume(vol);

    // Apply large impulse to ragdoll torso.
    ragdoll.applyImpulse("Torso", Vec3(0.0f, 500.0f, 0.0f));

    // Step the world.
    for (int i = 0; i < 60; ++i) {
        world.step(0.016f);
        ragdoll.update(0.016f);
        dmgMgr.update(0.016f);
    }

    // Ragdoll torso should have moved.
    auto torsoPos = ragdoll.getPartPosition("Torso");
    CHECK(torsoPos.y > 0.5f);  // moved up from initial 1.0

    // Destroy the volume.
    bool destroyed = dmgMgr.applyImpact(0, Vec3(0.0f, 0.0f, 0.0f), 100.0f);
    CHECK(destroyed);
    CHECK(dmgMgr.getFragmentCount() > 0);

    // Fragments should spawn within the volume.
    for (const auto& frag : dmgMgr.getFragments()) {
        CHECK(vol.contains(frag.position));
    }
}

int main() {
    std::printf("=== Ragdoll & Destruction System Tests (Step 31w) ===\n\n");

    test_ragdoll_definition();
    test_ragdoll_build();
    test_ragdoll_activate();
    test_ragdoll_impulse();
    test_ragdoll_position();
    test_ragdoll_blend();
    test_ragdoll_reset();
    test_ragdoll_destroy();

    test_fragment_create();
    test_fragment_update();

    test_destruction_volume();
    test_destruction_volume_box();

    test_destruction_manager_basic();
    test_destruction_manager_impact();
    test_destruction_manager_impact_by_id();
    test_destruction_manager_damage_at_point();
    test_destruction_manager_update();
    test_destruction_manager_reset();

    test_integration_ragdoll_destruction();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
