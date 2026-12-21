// ============================================================================
// FM Engine — Tween Test (Step 28e)
// ============================================================================

#include "animation/Tween.h"

#include <iostream>
#include <string>
#include <vector>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (cond) { ++g_pass; }                                         \
        else { ++g_fail; std::cerr << "  FAIL: " << #cond               \
                                   << " (line " << __LINE__ << ")\n"; } \
    } while (0)

// ============================================================================
// Easing functions
// ============================================================================

static void testEasing() {
    std::cout << "\n-- Easing Functions --\n";

    // Linear
    CHECK(fm::ease(fm::EaseType::Linear, fm::EaseMode::Out, 0.0f) == 0.0f);
    CHECK(fm::ease(fm::EaseType::Linear, fm::EaseMode::Out, 0.5f) == 0.5f);
    CHECK(fm::ease(fm::EaseType::Linear, fm::EaseMode::Out, 1.0f) == 1.0f);

    // Standard ease types: 0 at t=0, 1 at t=1 for Out mode
    const auto standardTypes = {
        fm::EaseType::Sine, fm::EaseType::Quad, fm::EaseType::Cubic,
        fm::EaseType::Quart, fm::EaseType::Quint, fm::EaseType::Expo,
        fm::EaseType::Circ,
    };

    for (auto type : standardTypes) {
        CHECK(fm::ease(type, fm::EaseMode::Out, 0.0f) == 0.0f);
        CHECK(fm::ease(type, fm::EaseMode::Out, 1.0f) == 1.0f);
        CHECK(fm::ease(type, fm::EaseMode::In, 0.0f) == 0.0f);
        CHECK(fm::ease(type, fm::EaseMode::In, 1.0f) == 1.0f);
        CHECK(fm::ease(type, fm::EaseMode::InOut, 0.0f) == 0.0f);
        CHECK(fm::ease(type, fm::EaseMode::InOut, 1.0f) == 1.0f);
    }

    // Back: overshoots at t=0 (gives negative value)
    CHECK(fm::ease(fm::EaseType::Back, fm::EaseMode::Out, 1.0f) == 1.0f);
    CHECK(fm::ease(fm::EaseType::Back, fm::EaseMode::Out, 0.0f) < 0.0f);

    // Elastic: reaches 1 at t=1
    CHECK(fm::ease(fm::EaseType::Elastic, fm::EaseMode::Out, 1.0f) == 1.0f);

    // Bounce: reaches 1 at t=1 for Out
    CHECK(fm::ease(fm::EaseType::Bounce, fm::EaseMode::Out, 1.0f) == 1.0f);

    // InOut at 0.5 should be close to 0.5 for standard types
    for (auto type : standardTypes) {
        float mid = fm::ease(type, fm::EaseMode::InOut, 0.5f);
        CHECK(mid > 0.3f && mid < 0.7f);
    }

    // Quad Out at 0.5: 1 - (1-0.5)^2 = 0.75
    float quadOut = fm::ease(fm::EaseType::Quad, fm::EaseMode::Out, 0.5f);
    CHECK(std::abs(quadOut - 0.75f) < 0.01f);

    // Sine Out at 0.5: 1 - sin(0.5 * pi/2) ≈ 0.293
    float sineOut = fm::ease(fm::EaseType::Sine, fm::EaseMode::Out, 0.5f);
    CHECK(sineOut > 0.2f && sineOut < 0.4f);

    std::cout << "  ok: Easing functions\n";
}

// ============================================================================
// Property tween
// ============================================================================

static void testPropertyTween() {
    std::cout << "\n-- Property Tween --\n";

    fm::Tween tween;

    float value = 0.0f;
    bool startCalled = false;
    bool completeCalled = false;
    bool stepCalled = false;

    tween.set_on_start([&]() { startCalled = true; });
    tween.set_on_complete([&]() { completeCalled = true; });
    tween.set_on_step([&](float) { stepCalled = true; });

    tween.tween_property(
        [&]() { return value; },
        [&](float v) { value = v; },
        100.0f, 1.0f,
        fm::EaseType::Linear, fm::EaseMode::Out);

    CHECK(!tween.is_active());  // not started yet
    CHECK(!tween.is_completed());

    tween.start();
    CHECK(tween.is_active());
    CHECK(startCalled);
    CHECK(value == 0.0f);  // not stepped yet

    // Step halfway
    tween.step(0.5f);
    CHECK(stepCalled);
    CHECK(value == 50.0f);  // linear: 0.5 * 100
    CHECK(!tween.is_completed());

    // Step to completion
    tween.step(0.5f);
    CHECK(value == 100.0f);
    CHECK(tween.is_completed());
    CHECK(completeCalled);
    CHECK(!tween.is_active());

    std::cout << "  ok: Property tween (linear)\n";
}

// ============================================================================
// Property tween with easing
// ============================================================================

static void testPropertyTweenEasing() {
    std::cout << "\n-- Property Tween with Easing --\n";

    // Quad Out: eases out (fast start, slow end)
    fm::Tween tween;
    float value = 0.0f;

    tween.tween_property(
        [&]() { return value; },
        [&](float v) { value = v; },
        100.0f, 1.0f,
        fm::EaseType::Quad, fm::EaseMode::Out);

    tween.start();

    // At t=0.5 with Quad Out: 1 - (1-0.5)^2 = 1 - 0.25 = 0.75
    tween.step(0.5f);
    float expected = 75.0f;
    CHECK(std::abs(value - expected) < 0.5f);

    tween.step(0.5f);
    CHECK(value == 100.0f);

    // EaseIn: slow start
    fm::Tween tween2;
    float value2 = 0.0f;
    tween2.tween_property(
        [&]() { return value2; },
        [&](float v) { value2 = v; },
        100.0f, 1.0f,
        fm::EaseType::Quad, fm::EaseMode::In);

    tween2.start();
    tween2.step(0.5f);
    // EaseIn at t=0.5: 0.5^2 = 0.25
    expected = 25.0f;
    CHECK(std::abs(value2 - expected) < 0.5f);

    tween2.step(0.5f);
    CHECK(value2 == 100.0f);

    std::cout << "  ok: Property tween with easing\n";
}

// ============================================================================
// Method tween
// ============================================================================

static void testMethodTween() {
    std::cout << "\n-- Method Tween --\n";

    fm::Tween tween;
    int callCount = 0;

    tween.tween_method([&]() { callCount++; }, 0.5f);

    tween.start();
    CHECK(tween.is_active());
    CHECK(callCount == 0);  // not fired yet

    tween.step(0.3f);
    CHECK(callCount == 0);  // still before delay

    tween.step(0.3f);  // total 0.6 > 0.5
    CHECK(callCount == 1);  // fired
    CHECK(tween.is_completed());

    std::cout << "  ok: Method tween\n";
}

// ============================================================================
// Interval tween
// ============================================================================

static void testIntervalTween() {
    std::cout << "\n-- Interval Tween --\n";

    fm::Tween tween;
    tween.tween_interval(1.0f);

    tween.start();
    CHECK(tween.is_active());

    tween.step(0.5f);
    CHECK(tween.is_active());

    tween.step(0.5f);
    CHECK(tween.is_completed());
    CHECK(!tween.is_active());

    std::cout << "  ok: Interval tween\n";
}

// ============================================================================
// Sequence: multiple steps
// ============================================================================

static void testSequence() {
    std::cout << "\n-- Tween Sequence --\n";

    fm::Tween tween;
    float value = 0.0f;
    std::vector<std::string> events;

    tween.tween_property(
        [&]() { return value; },
        [&](float v) { value = v; },
        50.0f, 0.5f,
        fm::EaseType::Linear, fm::EaseMode::Out);

    tween.tween_method([&]() { events.push_back("method"); }, 0.0f);

    tween.tween_interval(0.2f);

    tween.tween_property(
        [&]() { return value; },
        [&](float v) { value = v; },
        100.0f, 0.5f,
        fm::EaseType::Linear, fm::EaseMode::Out);

    tween.start();

    // Step through the sequence
    tween.step(0.5f);  // Complete first property tween (0->50)
    CHECK(value == 50.0f);
    CHECK(!tween.is_completed());  // more steps to go

    // Method should fire on next step
    tween.step(0.01f);
    CHECK(events.size() == 1);
    CHECK(events[0] == "method");

    // Step through interval
    tween.step(0.2f);
    CHECK(tween.is_active());

    tween.step(0.01f);  // Complete interval

    // Step through second property tween
    tween.step(0.5f);  // 50 -> 100
    CHECK(value == 100.0f);
    CHECK(tween.is_completed());

    std::cout << "  ok: Tween sequence\n";
}

// ============================================================================
// Stop and reset
// ============================================================================

static void testStopAndReset() {
    std::cout << "\n-- Stop and Reset --\n";

    fm::Tween tween;
    float value = 0.0f;

    tween.tween_property(
        [&]() { return value; },
        [&](float v) { value = v; },
        100.0f, 1.0f);

    tween.start();
    CHECK(tween.is_active());

    tween.step(0.3f);
    CHECK(std::abs(value - 30.0f) < 0.1f);

    tween.stop();
    CHECK(!tween.is_active());
    CHECK(tween.is_completed());

    // After stop, stepping does nothing
    tween.step(0.5f);
    CHECK(std::abs(value - 30.0f) < 0.1f);  // unchanged

    // Reset and re-start
    fm::Tween tween2;
    float value2 = 0.0f;
    tween2.tween_property(
        [&]() { return value2; },
        [&](float v) { value2 = v; },
        100.0f, 1.0f);

    tween2.start();
    tween2.step(0.5f);
    CHECK(value2 == 50.0f);

    tween2.stop();
    CHECK(!tween2.is_active());
}

// ============================================================================
// Progress
// ============================================================================

static void testProgress() {
    std::cout << "\n-- Progress --\n";

    fm::Tween tween;
    tween.tween_property(
        []() { return 0.0f; },
        [](float) {},
        100.0f, 1.0f,
        fm::EaseType::Linear, fm::EaseMode::Out);

    CHECK(tween.progress() == 1.0f);  // not started

    tween.start();
    CHECK(tween.progress() == 0.0f);

    tween.step(0.25f);
    CHECK(tween.progress() == 0.25f);

    tween.step(0.25f);
    CHECK(tween.progress() == 0.5f);

    tween.step(0.5f);
    CHECK(tween.is_completed());
    CHECK(tween.progress() == 1.0f);
}

// ============================================================================
// Zero duration
// ============================================================================

static void testZeroDuration() {
    std::cout << "\n-- Zero Duration --\n";

    fm::Tween tween;
    float value = 0.0f;
    bool completeCalled = false;

    tween.set_on_complete([&]() { completeCalled = true; });

    tween.tween_property(
        [&]() { return value; },
        [&](float v) { value = v; },
        100.0f, 0.0f);  // zero duration

    tween.start();
    tween.step(0.0f);

    CHECK(value == 100.0f);  // should jump immediately
    CHECK(tween.is_completed());
    CHECK(completeCalled);

    std::cout << "  ok: Zero duration\n";
}

// ============================================================================
// On step callback
// ============================================================================

static void testOnStepCallback() {
    std::cout << "\n-- On Step Callback --\n";

    fm::Tween tween;
    std::vector<float> stepValues;

    tween.set_on_step([&](float progress) {
        stepValues.push_back(progress);
    });

    tween.tween_property(
        []() { return 0.0f; },
        [](float) {},
        100.0f, 1.0f,
        fm::EaseType::Linear, fm::EaseMode::Out);

    tween.start();

    tween.step(0.25f);
    tween.step(0.25f);
    tween.step(0.25f);
    tween.step(0.25f);

    CHECK(stepValues.size() == 4);
    CHECK(stepValues[0] == 0.25f);
    CHECK(stepValues[1] == 0.50f);
    CHECK(stepValues[2] == 0.75f);
    CHECK(stepValues[3] == 1.00f);
}

// ============================================================================
// Multiple tweens simultaneously
// ============================================================================

static void testMultipleTweens() {
    std::cout << "\n-- Multiple Tweens --\n";

    fm::Tween tweenA;
    fm::Tween tweenB;

    float valA = 0.0f;
    float valB = 100.0f;

    tweenA.tween_property(
        [&]() { return valA; },
        [&](float v) { valA = v; },
        100.0f, 1.0f,
        fm::EaseType::Linear, fm::EaseMode::Out);

    tweenB.tween_property(
        [&]() { return valB; },
        [&](float v) { valB = v; },
        0.0f, 1.0f,
        fm::EaseType::Linear, fm::EaseMode::Out);

    tweenA.start();
    tweenB.start();

    CHECK(tweenA.is_active());
    CHECK(tweenB.is_active());

    tweenA.step(0.5f);
    tweenB.step(0.5f);

    CHECK(valA == 50.0f);
    CHECK(valB == 50.0f);

    tweenA.step(0.5f);
    tweenB.step(0.5f);

    CHECK(valA == 100.0f);
    CHECK(valB == 0.0f);
    CHECK(tweenA.is_completed());
    CHECK(tweenB.is_completed());

    std::cout << "  ok: Multiple tweens\n";
}

// ============================================================================
// Template member tween
// ============================================================================

class TestTweenTarget {
public:
    float x = 0.0f;
    float y = 0.0f;

    float getX() { return x; }
    void setX(float v) { x = v; }
};

static void testTemplateMemberTween() {
    std::cout << "\n-- Template Member Tween --\n";

    fm::Tween tween;
    TestTweenTarget target;

    tween.tween_property(&target, &TestTweenTarget::getX,
                         &TestTweenTarget::setX,
                         50.0f, 1.0f,
                         fm::EaseType::Linear, fm::EaseMode::Out);

    tween.start();
    tween.step(0.5f);
    CHECK(target.x == 25.0f);

    tween.step(0.5f);
    CHECK(target.x == 50.0f);
    CHECK(tween.is_completed());

    std::cout << "  ok: Template member tween\n";
}

// ============================================================================
// Empty tween
// ============================================================================

static void testEmptyTween() {
    std::cout << "\n-- Empty Tween --\n";

    fm::Tween tween;
    CHECK(!tween.is_active());

    tween.start();  // should do nothing
    CHECK(!tween.is_active());

    tween.step(1.0f);  // should do nothing
    CHECK(!tween.is_active());

    std::cout << "  ok: Empty tween\n";
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::cout << "=== FM Engine Tween Tests ===\n";

    testEasing();
    testPropertyTween();
    testPropertyTweenEasing();
    testMethodTween();
    testIntervalTween();
    testSequence();
    testStopAndReset();
    testProgress();
    testZeroDuration();
    testOnStepCallback();
    testMultipleTweens();
    testTemplateMemberTween();
    testEmptyTween();

    std::cout << "\n=== Results: " << g_pass << " passed, " << g_fail << " failed ===\n";
    return g_fail > 0 ? 1 : 0;
}
