// ============================================================================
// FM Engine — Client-Server Netcode Tests (Step 31b)
// ----------------------------------------------------------------------------
// Unit tests for ClientPrediction, EntityInterpolator, and LagCompensator.
// Tests prediction/reconciliation, snapshot interpolation, and lag
// compensation rewind.
//
// License: MIT / FM Engine.
// ============================================================================
#include "core/Netcode.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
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

// ============================================================================
// InputPacket serialization
// ============================================================================
static void test_input_packet_serialization() {
    std::printf("-- InputPacket Serialization --\n");

    fm::InputPacket packet;
    packet.sequence = 0x12345678;
    packet.inputData = {10, 20, 30, 40, 50};

    auto data = packet.serialize();
    CHECK(data.size() == 4 + 5);

    auto decoded = fm::InputPacket::deserialize(data);
    CHECK(decoded.sequence == 0x12345678);
    CHECK(decoded.inputData == packet.inputData);

    // Empty packet.
    fm::InputPacket empty;
    auto emptyData = empty.serialize();
    CHECK(emptyData.size() == 4);
    auto emptyDecoded = fm::InputPacket::deserialize(emptyData);
    CHECK(emptyDecoded.sequence == 0);
    CHECK(emptyDecoded.inputData.empty());
}

// ============================================================================
// EntitySnapshot serialization
// ============================================================================
static void test_snapshot_serialization() {
    std::printf("-- EntitySnapshot Serialization --\n");

    fm::EntitySnapshot snap;
    snap.entityId = 42;
    snap.simTime = 1.5f;
    snap.data = {1, 2, 3, 4, 5, 6};

    auto data = snap.serialize();
    CHECK(data.size() == 8 + 6);

    auto decoded = fm::EntitySnapshot::deserialize(data);
    CHECK(decoded.entityId == 42);
    CHECK_NEAR(decoded.simTime, 1.5f, 0.001f);
    CHECK(decoded.data == snap.data);

    // Round-trip with ack sequence in data.
    fm::EntitySnapshot ackSnap;
    ackSnap.entityId = 7;
    ackSnap.simTime = 3.0f;
    ackSnap.data = {0x10, 0x00, 0x00, 0x00, 99};  // acked seq = 16

    auto ackData = ackSnap.serialize();
    auto ackDecoded = fm::EntitySnapshot::deserialize(ackData);
    CHECK(ackDecoded.entityId == 7);
    CHECK_NEAR(ackDecoded.simTime, 3.0f, 0.001f);
    CHECK(ackDecoded.data.size() == 5);
}

// ============================================================================
// ClientPrediction
// ============================================================================
static void test_client_prediction() {
    std::printf("-- ClientPrediction --\n");

    fm::ClientPrediction prediction;
    int applyCount = 0;
    float lastAppliedValue = 0.0f;

    prediction.setApplyFunction([&](const fm::InputPacket& p, float dt) {
        ++applyCount;
        // Simulate applying input: accumulate input bytes into a value.
        float sum = 0.0f;
        for (std::uint8_t b : p.inputData) sum += b;
        lastAppliedValue = sum;
        (void)dt;
    });

    // Update with some inputs.
    prediction.update(0.016f, {1, 2, 3});
    prediction.update(0.016f, {4, 5, 6});
    prediction.update(0.016f, {7, 8, 9});

    CHECK(applyCount == 3);
    CHECK(prediction.getSequence() == 3);
    CHECK_NEAR(lastAppliedValue, 24.0f, 0.01f);  // 7+8+9

    // Latest packet.
    const auto& latest = prediction.getLatestPacket();
    CHECK(latest.sequence == 3);
    CHECK(latest.inputData == std::vector<std::uint8_t>({7, 8, 9}));

    // Find packet.
    const auto* p1 = prediction.findPacket(1);
    CHECK(p1 != nullptr);
    CHECK(p1->inputData == std::vector<std::uint8_t>({1, 2, 3}));

    CHECK(prediction.findPacket(999) == nullptr);

    // Unacked inputs.
    CHECK(prediction.unackedInputs() == 3);
}

// ============================================================================
// ClientPrediction reconciliation
// ============================================================================
static void test_prediction_reconciliation() {
    std::printf("-- Prediction Reconciliation --\n");

    fm::ClientPrediction prediction;
    int reconcileCount = 0;
    int replayCount = 0;
    int applyCount = 0;

    prediction.setApplyFunction([&](const fm::InputPacket& p, float dt) {
        ++applyCount;
        (void)p; (void)dt;
    });

    prediction.setReconcileFunction([&](const fm::EntitySnapshot& snap) {
        ++reconcileCount;
        // Store the acked seq from snapshot data prefix.
        CHECK(snap.entityId == 1);
    });

    // Apply 5 inputs.
    for (int i = 0; i < 5; ++i) {
        prediction.update(0.016f, {static_cast<std::uint8_t>(i)});
    }

    CHECK(applyCount == 5);

    // Server acknowledges input #2 (sequence 3, since we started at 1).
    // Create a snapshot with the acked sequence in the data prefix.
    fm::EntitySnapshot snap;
    snap.entityId = 1;
    snap.simTime = 0.1f;
    snap.data = {3, 0, 0, 0, 0};  // acked seq = 3

    prediction.reconcile(snap, 0.1f);

    // Reconcile should have been called once.
    CHECK(reconcileCount == 1);

    // After reconciliation, inputs #3, #4, #5 (seq 4, 5, 6... wait,
    // sequence starts at 1, so inputs are 1-5. Acked seq = 3 means
    // inputs 1,2,3 are acked. Inputs 4,5 need replay.
    // Replay should have applied 2 inputs (seq 4 and 5).
    // applyCount was 5, now should be 5 + 2 = 7.
    CHECK(applyCount == 7);

    // Ack the inputs.
    prediction.ackInput(3);
    CHECK(prediction.unackedInputs() == 2);

    prediction.ackInput(5);
    CHECK(prediction.unackedInputs() == 0);
}

// ============================================================================
// EntityInterpolator
// ============================================================================
static void test_entity_interpolator() {
    std::printf("-- EntityInterpolator --\n");

    fm::EntityInterpolator interp;
    interp.setInterpolationDelay(0.1f);

    // Add snapshots at times 0, 0.1, 0.2, 0.3.
    fm::EntitySnapshot s0;
    s0.entityId = 1; s0.simTime = 0.0f; s0.data = {0, 0};
    fm::EntitySnapshot s1;
    s1.entityId = 1; s1.simTime = 0.1f; s1.data = {10, 20};
    fm::EntitySnapshot s2;
    s2.entityId = 1; s2.simTime = 0.2f; s2.data = {20, 40};
    fm::EntitySnapshot s3;
    s3.entityId = 1; s3.simTime = 0.3f; s3.data = {30, 60};

    interp.addSnapshot(s0);
    interp.addSnapshot(s1);
    interp.addSnapshot(s2);
    interp.addSnapshot(s3);

    CHECK(interp.getBufferSize(1) == 4);

    // At currentTime = 0.25, targetTime = 0.15 (0.25 - 0.1 delay).
    // Should interpolate between s1 (0.1) and s2 (0.2).
    // t = (0.15 - 0.1) / (0.2 - 0.1) = 0.5
    auto result = interp.getInterpolatedState(1, 0.25f);
    CHECK(result.entityId == 1);
    CHECK_NEAR(result.simTime, 0.15f, 0.001f);
    // data[0] should be ~5 (lerp 0->10, 0.5 = 5), data[1] ~10 (lerp 0->20, 0.5=10)
    // Wait: s1.data = {10, 20}, s2.data = {20, 40}. Lerp at 0.5:
    // data[0] = 10 + (20-10)*0.5 = 15, data[1] = 20 + (40-20)*0.5 = 30
    CHECK(result.data.size() == 2);
    CHECK(result.data[0] == 15);
    CHECK(result.data[1] == 30);

    // At currentTime = 0.05, targetTime = -0.05. Before all snapshots.
    // Should return the first snapshot.
    auto early = interp.getInterpolatedState(1, 0.05f);
    CHECK(early.entityId == 1);
    CHECK(early.data == s0.data);

    // At currentTime = 1.0, targetTime = 0.9. After all snapshots.
    // Should return the last snapshot.
    auto late = interp.getInterpolatedState(1, 1.0f);
    CHECK(late.entityId == 1);
    CHECK(late.data == s3.data);

    // Latest snapshot.
    const auto* latest = interp.getLatestSnapshot(1);
    CHECK(latest != nullptr);
    CHECK(latest->simTime == 0.3f);
}

// ============================================================================
// EntityInterpolator with custom interpolation function
// ============================================================================
static void test_interpolator_custom_fn() {
    std::printf("-- Interpolator Custom Function --\n");

    fm::EntityInterpolator interp;
    interp.setInterpolationDelay(0.05f);

    // Custom interpolation: set data to a fixed marker.
    interp.setInterpolateFunction(
        [](const fm::EntitySnapshot&, const fm::EntitySnapshot&,
           float t, fm::EntitySnapshot& out) {
            out.data = {static_cast<std::uint8_t>(t * 100)};
        });

    fm::EntitySnapshot s0;
    s0.entityId = 2; s0.simTime = 0.0f; s0.data = {0};
    fm::EntitySnapshot s1;
    s1.entityId = 2; s1.simTime = 0.1f; s1.data = {100};

    interp.addSnapshot(s0);
    interp.addSnapshot(s1);

    // targetTime = 0.05 - 0.05 = 0.0 -> exactly s0, t=0.
    auto r1 = interp.getInterpolatedState(2, 0.05f);
    CHECK(r1.data.size() == 1);
    CHECK(r1.data[0] == 0);

    // targetTime = 0.10 - 0.05 = 0.05 -> midpoint, t=0.5.
    auto r2 = interp.getInterpolatedState(2, 0.10f);
    CHECK(r2.data.size() == 1);
    CHECK(r2.data[0] == 50);
}

// ============================================================================
// EntityInterpolator buffer management
// ============================================================================
static void test_interpolator_buffer() {
    std::printf("-- Interpolator Buffer Management --\n");

    fm::EntityInterpolator interp;

    // No snapshots yet.
    auto result = interp.getInterpolatedState(99, 1.0f);
    CHECK(result.entityId == 0);

    // Add 100 snapshots — buffer should be bounded.
    for (int i = 0; i < 100; ++i) {
        fm::EntitySnapshot snap;
        snap.entityId = 1;
        snap.simTime = i * 0.01f;
        snap.data = {static_cast<std::uint8_t>(i)};
        interp.addSnapshot(snap);
    }

    // Buffer should be capped at 64.
    CHECK(interp.getBufferSize(1) <= 64);

    // Clear entity.
    interp.clearEntity(1);
    CHECK(interp.getBufferSize(1) == 0);

    // Clear all.
    interp.addSnapshot(fm::EntitySnapshot{});
    interp.clear();
    CHECK(interp.getBufferSize(1) == 0);
}

// ============================================================================
// LagCompensator
// ============================================================================
static void test_lag_compensator() {
    std::printf("-- LagCompensator --\n");

    fm::LagCompensator lc;

    // Store a history of entity states for rewind.
    std::vector<fm::EntitySnapshot> history;
    for (int i = 0; i < 100; ++i) {
        fm::EntitySnapshot snap;
        snap.entityId = 1;
        snap.simTime = i * 0.01f;
        snap.data = {static_cast<std::uint8_t>(i)};
        history.push_back(snap);
    }

    // Rewind function: find the state at the given time.
    lc.setRewindFunction([&](std::uint32_t entityId, float rewindTime) {
        for (const auto& s : history) {
            if (s.entityId == entityId &&
                std::fabs(s.simTime - rewindTime) < 0.005f) {
                return s;
            }
        }
        return fm::EntitySnapshot{};
    });

    // Validate a hit: shoot at time 0.50, rtt = 0.1s.
    // serverTime = 0.50 + 0.05 = 0.55.
    bool hit = lc.validateHit(0.50f, 1, 1.0f, 0.1f);
    CHECK(hit);

    // Get the rewound state.
    auto state = lc.getRewoundState(1, 0.50f, 0.1f);
    CHECK(state.entityId == 1);
    CHECK_NEAR(state.simTime, 0.55f, 0.01f);

    // Estimate rewind time.
    float rewind = fm::LagCompensator::estimateRewindTime(0.2f);
    CHECK_NEAR(rewind, 0.1f, 0.001f);

    // No rewind function -> no hit.
    fm::LagCompensator lc2;
    CHECK(!lc2.validateHit(0.0f, 1, 1.0f, 0.1f));
}

// ============================================================================
// LagCompensator with no matching state
// ============================================================================
static void test_lag_compensator_miss() {
    std::printf("-- LagCompensator Miss --\n");

    fm::LagCompensator lc;
    lc.setRewindFunction([](std::uint32_t, float) {
        return fm::EntitySnapshot{};  // no match
    });

    // No matching state -> no hit.
    CHECK(!lc.validateHit(0.5f, 99, 1.0f, 0.1f));

    // Rewound state should be empty.
    auto state = lc.getRewoundState(99, 0.5f, 0.1f);
    CHECK(state.entityId == 0);
}

// ============================================================================
// Integration: prediction + reconciliation + interpolation
// ============================================================================
static void test_integration() {
    std::printf("-- Integration: Prediction + Interp --\n");

    // Simulate a simple game loop where the client predicts, the server
    // sends back authoritative state, and remote entities are interpolated.

    fm::ClientPrediction prediction;
    float predictedValue = 0.0f;
    float authoritativeValue = 0.0f;

    prediction.setApplyFunction([&](const fm::InputPacket& p, float dt) {
        // Predict: add input to value.
        for (std::uint8_t b : p.inputData) predictedValue += b;
        (void)dt;
    });

    prediction.setReconcileFunction([&](const fm::EntitySnapshot& snap) {
        // Reset to authoritative state. Skip the 4-byte sequence prefix.
        authoritativeValue = 0.0f;
        for (std::size_t i = 4; i < snap.data.size(); ++i) {
            authoritativeValue += snap.data[i];
        }
        // Reset predicted value to authoritative base for replay.
        predictedValue = authoritativeValue;
    });

    // Simulate: apply inputs.
    prediction.update(0.016f, {10});
    prediction.update(0.016f, {20});
    prediction.update(0.016f, {30});

    CHECK_NEAR(predictedValue, 60.0f, 0.01f);

    // Server says the correct value is 50 (after processing inputs 1 and 2
    // but not 3). Acked seq = 2.
    fm::EntitySnapshot snap;
    snap.entityId = 1;
    snap.simTime = 0.032f;
    snap.data = {2, 0, 0, 0, 50};  // acked seq = 2, value = 50

    prediction.reconcile(snap, 0.032f);

    // Authoritative value should be 50.
    CHECK_NEAR(authoritativeValue, 50.0f, 0.01f);

    // After replay of input #3 (value 30), predicted should be 50 + 30 = 80.
    CHECK_NEAR(predictedValue, 80.0f, 0.01f);

    // Now interpolate a remote entity.
    fm::EntityInterpolator interp;
    interp.setInterpolationDelay(0.1f);

    fm::EntitySnapshot remote0;
    remote0.entityId = 2; remote0.simTime = 0.0f; remote0.data = {0};
    fm::EntitySnapshot remote1;
    remote1.entityId = 2; remote1.simTime = 0.1f; remote1.data = {100};

    interp.addSnapshot(remote0);
    interp.addSnapshot(remote1);

    // At time 0.2, target = 0.1 -> exactly remote1.
    auto interpResult = interp.getInterpolatedState(2, 0.2f);
    CHECK(interpResult.data.size() == 1);
    CHECK(interpResult.data[0] == 100);
}

int main() {
    std::printf("=== Client-Server Netcode Tests (Step 31b) ===\n\n");

    test_input_packet_serialization();
    test_snapshot_serialization();
    test_client_prediction();
    test_prediction_reconciliation();
    test_entity_interpolator();
    test_interpolator_custom_fn();
    test_interpolator_buffer();
    test_lag_compensator();
    test_lag_compensator_miss();
    test_integration();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
