// ============================================================================
// FM Engine — Motion Matching Tests (Step 31f)
// ----------------------------------------------------------------------------
// Unit tests for FeatureVector, FeatureExtractor, MotionDatabase,
// MotionMatchingPlayer, and MotionMatchingAnimator.
//
// License: MIT / FM Engine.
// ============================================================================
#include "animation/MotionMatching.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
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

// ---- Helper: create a simple clip with N bone tracks ----
static fm::AnimationClip makeClip(const std::string& name, float duration,
                                   int32_t boneCount = 2) {
    fm::AnimationClip clip;
    clip.name = name;
    clip.duration = duration;
    for (int32_t b = 0; b < boneCount; ++b) {
        fm::AnimationTrack track;
        track.boneIndex = b;
        fm::AnimKeyframe kf0;
        kf0.time = 0.0f;
        kf0.position = fm::Vec3(0.0f, 0.0f, static_cast<float>(b));
        kf0.rotation = fm::Quat::identity();
        kf0.scale = fm::Vec3(1, 1, 1);
        track.keyframes.push_back(kf0);
        fm::AnimKeyframe kf1;
        kf1.time = duration;
        kf1.position = fm::Vec3(1.0f, 0.0f, static_cast<float>(b));
        kf1.rotation = fm::Quat::identity();
        kf1.scale = fm::Vec3(1, 1, 1);
        track.keyframes.push_back(kf1);
        clip.tracks.push_back(track);
    }
    return clip;
}

// ============================================================================
// FeatureVector
// ============================================================================
static void test_feature_vector() {
    std::printf("-- FeatureVector --\n");

    fm::FeatureVector a, b;
    a.push(1.0f); a.push(2.0f); a.push(3.0f);
    b.push(1.0f); b.push(2.0f); b.push(3.0f);

    CHECK(a.size() == 3);
    CHECK_NEAR(a.distanceTo(b), 0.0f, 0.001f);

    b.set(0, 4.0f);
    CHECK(a.distanceTo(b) > 0.0f);
    // dist = (1-4)^2 + (2-2)^2 + (3-3)^2 = 9
    CHECK_NEAR(a.distanceTo(b), 9.0f, 0.001f);

    // Size mismatch returns max.
    b.push(5.0f);
    CHECK(a.distanceTo(b) == std::numeric_limits<float>::max());

    // Empty.
    fm::FeatureVector empty;
    CHECK(empty.empty());
    CHECK_NEAR(a.distanceTo(empty), std::numeric_limits<float>::max(), 0.001f);
}

// ============================================================================
// FeatureExtractor
// ============================================================================
static void test_feature_extractor() {
    std::printf("-- FeatureExtractor --\n");

    fm::FeatureExtractor ext;
    // Default: velocity on → 10 floats per bone.
    CHECK(ext.floatsPerBone() == 10);

    ext.includeVelocity = false;
    CHECK(ext.floatsPerBone() == 7);

    // Extract from a PoseSample.
    fm::PoseSample sample;
    sample.positions = {fm::Vec3(1, 2, 3), fm::Vec3(4, 5, 6)};
    sample.rotations = {fm::Quat::identity(), fm::Quat::identity()};
    sample.scales = {fm::Vec3(1, 1, 1), fm::Vec3(1, 1, 1)};

    ext.includeVelocity = true;
    auto fv = ext.extract(sample, 2);
    CHECK(fv.size() == 20);  // 2 bones * 10 floats
    CHECK_NEAR(fv.at(0), 1.0f, 0.001f);  // bone 0 pos x
    CHECK_NEAR(fv.at(1), 2.0f, 0.001f);
    CHECK_NEAR(fv.at(2), 3.0f, 0.001f);

    // Extract from raw pose.
    auto fv2 = ext.extractFromPose(
        {fm::Vec3(1, 2, 3), fm::Vec3(4, 5, 6)},
        {fm::Quat::identity(), fm::Quat::identity()},
        2);
    CHECK(fv2.size() == 20);
    CHECK_NEAR(fv2.at(0), 1.0f, 0.001f);
}

// ============================================================================
// MotionDatabase: add clips
// ============================================================================
static void test_database_add_clip() {
    std::printf("-- MotionDatabase: Add Clip --\n");

    fm::MotionDatabase db;
    auto clip = makeClip("Walk", 1.0f, 2);

    std::size_t added = db.addClip(clip);
    CHECK(added > 0);
    CHECK(db.sampleCount() == added);
    CHECK(db.boneCount() == 2);
    CHECK(db.featureDimension() == 2 * 10);  // 2 bones * 10 floats

    // Samples have correct clip references.
    const auto& samples = db.samples();
    for (const auto& s : samples) {
        CHECK(s.clip == &clip);
        CHECK(s.positions.size() == 2);
        CHECK(s.rotations.size() == 2);
        CHECK(s.scales.size() == 2);
        CHECK(s.features.size() == 20);
    }

    // First sample at t=0, last sample near clip end.
    CHECK_NEAR(samples.front().clipTime, 0.0f, 0.001f);
    CHECK(samples.back().clipTime > 0.5f);
}

// ============================================================================
// MotionDatabase: multiple clips
// ============================================================================
static void test_database_multiple_clips() {
    std::printf("-- MotionDatabase: Multiple Clips --\n");

    fm::MotionDatabase db;
    auto clipA = makeClip("Walk", 1.0f, 2);
    auto clipB = makeClip("Run", 0.5f, 2);

    std::size_t total = db.addClips({&clipA, &clipB});
    CHECK(total == db.sampleCount());
    CHECK(total > 0);

    // Samples should reference the correct clips.
    bool hasA = false, hasB = false;
    for (const auto& s : db.samples()) {
        if (s.clip == &clipA) hasA = true;
        if (s.clip == &clipB) hasB = true;
    }
    CHECK(hasA);
    CHECK(hasB);
}

// ============================================================================
// MotionDatabase: search
// ============================================================================
static void test_database_search() {
    std::printf("-- MotionDatabase: Search --\n");

    fm::MotionDatabase db;
    auto clipA = makeClip("Walk", 1.0f, 2);
    auto clipB = makeClip("Run", 1.0f, 2);

    // Make clipB's poses different from clipA.
    for (auto& track : clipB.tracks) {
        for (auto& kf : track.keyframes) {
            kf.position.x += 100.0f;  // large offset
        }
    }

    db.addClips({&clipA, &clipB});

    // Build a query matching clipA's first pose.
    fm::PoseSample querySample;
    querySample.positions = {fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 1)};
    querySample.rotations = {fm::Quat::identity(), fm::Quat::identity()};
    querySample.scales = {fm::Vec3(1,1,1), fm::Vec3(1,1,1)};

    auto query = db.extractor().extract(querySample, 2);

    auto results = db.search(query, 4);
    CHECK(results.size() > 0);
    CHECK(results.size() <= 4);

    // The best match should be from clipA (pos x = 0), not clipB (pos x = 100).
    const auto& bestSample = db.getSample(results[0].first);
    CHECK(bestSample.clip == &clipA);

    // Results sorted by distance (ascending).
    for (std::size_t i = 1; i < results.size(); ++i) {
        CHECK(results[i].second >= results[i-1].second);
    }
}

// ============================================================================
// MotionDatabase: clear
// ============================================================================
static void test_database_clear() {
    std::printf("-- MotionDatabase: Clear --\n");

    fm::MotionDatabase db;
    auto clip = makeClip("Walk", 1.0f, 2);
    db.addClip(clip);
    CHECK(db.sampleCount() > 0);

    db.clear();
    CHECK(db.sampleCount() == 0);
    CHECK(db.boneCount() == 0);
}

// ============================================================================
// MotionMatchingPlayer: initialization
// ============================================================================
static void test_player_init() {
    std::printf("-- MotionMatchingPlayer: Init --\n");

    fm::MotionDatabase db;
    auto clip = makeClip("Walk", 1.0f, 2);
    db.addClip(clip);

    fm::MotionMatchingPlayer player(&db);
    CHECK(player.boneCount == 2);
    CHECK(!player.hasActiveSequence());

    player.setDatabase(&db);
    CHECK(player.boneCount == 2);
}

// ============================================================================
// MotionMatchingPlayer: search and start
// ============================================================================
static void test_player_search_start() {
    std::printf("-- MotionMatchingPlayer: Search & Start --\n");

    fm::MotionDatabase db;
    auto clip = makeClip("Walk", 1.0f, 2);
    db.addClip(clip);

    fm::MotionMatchingPlayer player(&db);

    // Set current pose matching the clip's start.
    player.setCurrentPose(
        {fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 1)},
        {fm::Quat::identity(), fm::Quat::identity()},
        2);

    // Force a search.
    player.forceSearch();
    CHECK(player.hasActiveSequence());

    const auto& seq = player.currentSequence();
    CHECK(seq.sampleIndices.size() > 0);
    CHECK(seq.currentIndex == 0);
}

// ============================================================================
// MotionMatchingPlayer: update advances sequence
// ============================================================================
static void test_player_update_advance() {
    std::printf("-- MotionMatchingPlayer: Update Advance --\n");

    fm::MotionDatabase db;
    auto clip = makeClip("Walk", 1.0f, 2);
    db.addClip(clip);

    fm::MotionMatchingPlayer player(&db);
    player.setCurrentPose(
        {fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 1)},
        {fm::Quat::identity(), fm::Quat::identity()},
        2);

    player.forceSearch();
    CHECK(player.hasActiveSequence());

    std::size_t initialIndex = player.currentSequence().currentIndex;

    // Advance by one sample interval.
    float dt = db.sampleInterval;
    auto pose = player.update(dt);

    CHECK(pose.size() == 2);
    CHECK(pose[0].animated);
    CHECK(pose[1].animated);

    // The sequence should have advanced (or wrapped to a new search).
    // After enough updates, the sequence should have progressed.
    for (int i = 0; i < 100; ++i) {
        player.update(dt);
    }
    // Should still be producing valid poses.
    auto pose2 = player.update(dt);
    CHECK(pose2.size() == 2);
    CHECK(pose2[0].animated);
}

// ============================================================================
// MotionMatchingPlayer: auto re-search
// ============================================================================
static void test_player_auto_research() {
    std::printf("-- MotionMatchingPlayer: Auto Re-Search --\n");

    fm::MotionDatabase db;
    auto clip = makeClip("Walk", 1.0f, 2);
    db.addClip(clip);

    fm::MotionMatchingPlayer player(&db);
    player.setCurrentPose(
        {fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 1)},
        {fm::Quat::identity(), fm::Quat::identity()},
        2);

    player.forceSearch();
    CHECK(player.hasActiveSequence());

    // Run enough time for auto re-search to trigger.
    float dt = 0.016f;
    for (int i = 0; i < 60; ++i) {
        player.update(dt);
    }
    // Should still have an active sequence.
    CHECK(player.hasActiveSequence());
}

// ============================================================================
// MotionMatchingPlayer: no database
// ============================================================================
static void test_player_no_database() {
    std::printf("-- MotionMatchingPlayer: No Database --\n");

    fm::MotionMatchingPlayer player(nullptr);
    auto pose = player.update(0.016f);
    CHECK(pose.empty());

    // Set a database with no samples.
    fm::MotionDatabase db;
    player.setDatabase(&db);
    pose = player.update(0.016f);
    CHECK(pose.empty());
}

// ============================================================================
// MotionMatchingAnimator: build and update
// ============================================================================
static void test_animator_build_update() {
    std::printf("-- MotionMatchingAnimator: Build & Update --\n");

    fm::MotionMatchingAnimator animator;
    auto clip1 = makeClip("Walk", 1.0f, 2);
    auto clip2 = makeClip("Run", 1.0f, 2);

    animator.buildDatabase({&clip1, &clip2});
    CHECK(animator.sampleCount() > 0);
    CHECK(animator.boneCount() == 2);

    // Update with a current pose.
    auto pose = animator.update(
        {fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 1)},
        {fm::Quat::identity(), fm::Quat::identity()},
        0.016f);
    CHECK(pose.size() == 2);
    CHECK(pose[0].animated);

    // Run multiple frames.
    for (int i = 0; i < 50; ++i) {
        auto p = animator.update(
            {fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 1)},
            {fm::Quat::identity(), fm::Quat::identity()},
            0.016f);
        CHECK(p.size() == 2);
    }
}

// ============================================================================
// MotionMatchingAnimator: streaming add
// ============================================================================
static void test_animator_streaming() {
    std::printf("-- MotionMatchingAnimator: Streaming Add --\n");

    fm::MotionMatchingAnimator animator;
    auto clip1 = makeClip("Walk", 1.0f, 2);
    animator.buildDatabase({&clip1});

    std::size_t initialCount = animator.sampleCount();
    CHECK(initialCount > 0);

    // Add a new clip (streaming).
    auto clip2 = makeClip("Run", 0.5f, 2);
    animator.addClip(clip2);
    CHECK(animator.sampleCount() > initialCount);
}

// ============================================================================
// Determinism
// ============================================================================
static void test_determinism() {
    std::printf("-- Determinism --\n");

    auto clip = makeClip("Walk", 1.0f, 2);

    fm::MotionDatabase db1, db2;
    db1.addClip(clip);
    db2.addClip(clip);

    fm::MotionMatchingPlayer p1(&db1), p2(&db2);

    std::vector<fm::Vec3> positions = {fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 1)};
    std::vector<fm::Quat> rotations = {fm::Quat::identity(), fm::Quat::identity()};

    p1.setCurrentPose(positions, rotations, 2);
    p2.setCurrentPose(positions, rotations, 2);

    p1.forceSearch();
    p2.forceSearch();

    for (int i = 0; i < 10; ++i) {
        auto pose1 = p1.update(0.016f);
        auto pose2 = p2.update(0.016f);
        CHECK_NEAR(pose1[0].position.x, pose2[0].position.x, 0.001f);
        CHECK_NEAR(pose1[0].position.z, pose2[0].position.z, 0.001f);
        CHECK_NEAR(pose1[1].position.x, pose2[1].position.x, 0.001f);
        CHECK_NEAR(pose1[1].position.z, pose2[1].position.z, 0.001f);
    }
}

// ============================================================================
// Integration: two different motions, matching picks correct one
// ============================================================================
static void test_integration_two_motions() {
    std::printf("-- Integration: Two Motions --\n");

    auto walk = makeClip("Walk", 1.0f, 2);
    auto run = makeClip("Run", 1.0f, 2);

    // Make run clip's bone positions far from walk.
    for (auto& track : run.tracks) {
        for (auto& kf : track.keyframes) {
            kf.position.x += 50.0f;
            kf.position.y += 50.0f;
        }
    }

    fm::MotionDatabase db;
    db.addClips({&walk, &run});

    // Query with walk's pose.
    fm::PoseSample querySample;
    querySample.positions = {fm::Vec3(0, 0, 0), fm::Vec3(0, 0, 1)};
    querySample.rotations = {fm::Quat::identity(), fm::Quat::identity()};
    querySample.scales = {fm::Vec3(1,1,1), fm::Vec3(1,1,1)};
    auto query = db.extractor().extract(querySample, 2);

    auto results = db.search(query, 1);
    CHECK(results.size() == 1);
    CHECK(db.getSample(results[0].first).clip == &walk);

    // Query with run's pose.
    fm::PoseSample runQuery;
    runQuery.positions = {fm::Vec3(50, 50, 0), fm::Vec3(50, 50, 1)};
    runQuery.rotations = {fm::Quat::identity(), fm::Quat::identity()};
    runQuery.scales = {fm::Vec3(1,1,1), fm::Vec3(1,1,1)};
    auto runQueryFv = db.extractor().extract(runQuery, 2);

    results = db.search(runQueryFv, 1);
    CHECK(results.size() == 1);
    CHECK(db.getSample(results[0].first).clip == &run);
}

int main() {
    std::printf("=== Motion Matching Tests (Step 31f) ===\n\n");

    test_feature_vector();
    test_feature_extractor();
    test_database_add_clip();
    test_database_multiple_clips();
    test_database_search();
    test_database_clear();
    test_player_init();
    test_player_search_start();
    test_player_update_advance();
    test_player_auto_research();
    test_player_no_database();
    test_animator_build_update();
    test_animator_streaming();
    test_determinism();
    test_integration_two_motions();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
