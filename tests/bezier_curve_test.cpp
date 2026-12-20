// ============================================================================
// FM Engine — Bezier Curve Test (Step 27n)
// ----------------------------------------------------------------------------
// Tests BezierCurve2D, BezierCurve3D, and Path: de Casteljau evaluation,
// derivatives, sampling, arc length, and path traversal.
// ============================================================================

#include "math/BezierCurve.h"

#include <cmath>
#include <cstdio>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

static const float EPS = 0.001f;

// ---- BezierCurve2D ----

static void test_curve2d_empty() {
    SECTION("BezierCurve2D: Empty");
    fm::BezierCurve2D curve;
    CHECK(!curve.isValid(), "Empty curve is invalid");
    fm::Vec2 p = curve.evaluate(0.5f);
    CHECK(p == fm::Vec2(0.0f, 0.0f), "Empty curve evaluates to origin");
}

static void test_curve2d_single_point() {
    SECTION("BezierCurve2D: Single Point");
    fm::BezierCurve2D curve({fm::Vec2(10.0f, 20.0f)});
    CHECK(!curve.isValid(), "Single-point curve is invalid");
    fm::Vec2 p = curve.evaluate(0.5f);
    CHECK(p == fm::Vec2(10.0f, 20.0f), "Single-point curve returns that point");
}

static void test_curve2d_linear() {
    SECTION("BezierCurve2D: Linear");
    // Linear: 2 control points → straight line.
    fm::BezierCurve2D curve({fm::Vec2(0.0f, 0.0f), fm::Vec2(10.0f, 0.0f)});
    CHECK(curve.isValid(), "2-point curve is valid");

    fm::Vec2 p0 = curve.evaluate(0.0f);
    CHECK(std::fabs(p0.x - 0.0f) < EPS && std::fabs(p0.y - 0.0f) < EPS, "t=0 → start");

    fm::Vec2 p1 = curve.evaluate(1.0f);
    CHECK(std::fabs(p1.x - 10.0f) < EPS && std::fabs(p1.y - 0.0f) < EPS, "t=1 → end");

    fm::Vec2 p05 = curve.evaluate(0.5f);
    CHECK(std::fabs(p05.x - 5.0f) < EPS && std::fabs(p05.y - 0.0f) < EPS, "t=0.5 → midpoint");
}

static void test_curve2d_quadratic() {
    SECTION("BezierCurve2D: Quadratic");
    // Quadratic: 3 control points.
    fm::BezierCurve2D curve({fm::Vec2(0.0f, 0.0f), fm::Vec2(0.0f, 10.0f), fm::Vec2(10.0f, 0.0f)});

    fm::Vec2 p0 = curve.evaluate(0.0f);
    CHECK(std::fabs(p0.x - 0.0f) < EPS && std::fabs(p0.y - 0.0f) < EPS, "Quadratic t=0 → start");

    fm::Vec2 p1 = curve.evaluate(1.0f);
    CHECK(std::fabs(p1.x - 10.0f) < EPS && std::fabs(p1.y - 0.0f) < EPS, "Quadratic t=1 → end");

    // At t=0.5: B(0.5) = 0.25*P0 + 0.5*P1 + 0.25*P2
    // = 0.25*(0,0) + 0.5*(0,10) + 0.25*(10,0) = (2.5, 5.0)
    fm::Vec2 p05 = curve.evaluate(0.5f);
    CHECK(std::fabs(p05.x - 2.5f) < EPS && std::fabs(p05.y - 5.0f) < EPS, "Quadratic t=0.5 → (2.5, 5.0)");
}

static void test_curve2d_cubic() {
    SECTION("BezierCurve2D: Cubic");
    // Cubic: 4 control points.
    fm::BezierCurve2D curve({
        fm::Vec2(0.0f, 0.0f),
        fm::Vec2(0.0f, 10.0f),
        fm::Vec2(10.0f, 10.0f),
        fm::Vec2(10.0f, 0.0f)
    });

    fm::Vec2 p0 = curve.evaluate(0.0f);
    CHECK(std::fabs(p0.x - 0.0f) < EPS && std::fabs(p0.y - 0.0f) < EPS, "Cubic t=0 → start");

    fm::Vec2 p1 = curve.evaluate(1.0f);
    CHECK(std::fabs(p1.x - 10.0f) < EPS && std::fabs(p1.y - 0.0f) < EPS, "Cubic t=1 → end");

    // At t=0.5: B = 0.125*P0 + 0.375*P1 + 0.375*P2 + 0.125*P3
    // = 0.125*(0,0) + 0.375*(0,10) + 0.375*(10,10) + 0.125*(10,0)
    // = (5.0, 5.0)
    fm::Vec2 p05 = curve.evaluate(0.5f);
    CHECK(std::fabs(p05.x - 5.0f) < EPS && std::fabs(p05.y - 7.5f) < EPS, "Cubic t=0.5 → (5.0, 7.5)");
}

static void test_curve2d_clamp() {
    SECTION("BezierCurve2D: Parameter Clamp");
    fm::BezierCurve2D curve({fm::Vec2(0.0f, 0.0f), fm::Vec2(10.0f, 0.0f)});

    fm::Vec2 below = curve.evaluate(-0.5f);
    CHECK(std::fabs(below.x - 0.0f) < EPS, "t < 0 clamped to 0");

    fm::Vec2 above = curve.evaluate(1.5f);
    CHECK(std::fabs(above.x - 10.0f) < EPS, "t > 1 clamped to 1");
}

static void test_curve2d_derivative() {
    SECTION("BezierCurve2D: Derivative");
    fm::BezierCurve2D curve({fm::Vec2(0.0f, 0.0f), fm::Vec2(10.0f, 0.0f)});
    fm::Vec2 d = curve.derivative(0.5f);
    CHECK(std::fabs(d.x - 10.0f) < EPS && std::fabs(d.y - 0.0f) < EPS, "Linear derivative = (10, 0)");
}

static void test_curve2d_derivative_quadratic() {
    SECTION("BezierCurve2D: Quadratic Derivative");
    fm::BezierCurve2D curve({fm::Vec2(0.0f, 0.0f), fm::Vec2(0.0f, 10.0f), fm::Vec2(10.0f, 0.0f)});
    // Derivative at t=0: 2*(P1-P0) = (0, 20)
    fm::Vec2 d0 = curve.derivative(0.0f);
    CHECK(std::fabs(d0.x - 0.0f) < EPS && std::fabs(d0.y - 20.0f) < EPS, "Quadratic derivative t=0 → (0, 20)");

    // Derivative at t=1: 2*(P2-P1) = (20, -20)
    fm::Vec2 d1 = curve.derivative(1.0f);
    CHECK(std::fabs(d1.x - 20.0f) < EPS && std::fabs(d1.y - (-20.0f)) < EPS, "Quadratic derivative t=1 → (20, -20)");
}

static void test_curve2d_sample() {
    SECTION("BezierCurve2D: Sample");
    fm::BezierCurve2D curve({fm::Vec2(0.0f, 0.0f), fm::Vec2(10.0f, 0.0f)});
    auto points = curve.sample(5);
    CHECK(points.size() == 6, "5-sample → 6 points");
    CHECK(std::fabs(points[0].x - 0.0f) < EPS, "Sample[0] = start");
    CHECK(std::fabs(points[5].x - 10.0f) < EPS, "Sample[5] = end");
    CHECK(std::fabs(points[3].x - 6.0f) < EPS, "Sample[3] = 6.0 (t=0.6)");
}

static void test_curve2d_arc_length() {
    SECTION("BezierCurve2D: Arc Length");
    // Straight line from (0,0) to (10,0) → length = 10.
    fm::BezierCurve2D curve({fm::Vec2(0.0f, 0.0f), fm::Vec2(10.0f, 0.0f)});
    float len = curve.arcLength();
    CHECK(std::fabs(len - 10.0f) < EPS, "Linear arc length = 10");
}

static void test_curve2d_set_controls() {
    SECTION("BezierCurve2D: Set Control Points");
    fm::BezierCurve2D curve;
    curve.setControlPoints({fm::Vec2(0.0f, 0.0f), fm::Vec2(10.0f, 10.0f)});
    CHECK(curve.isValid(), "After setControlPoints, valid");
    CHECK(curve.getControlPoints().size() == 2, "2 control points");
}

// ---- BezierCurve3D ----

static void test_curve3d_linear() {
    SECTION("BezierCurve3D: Linear");
    fm::BezierCurve3D curve({fm::Vec3(0.0f, 0.0f, 0.0f), fm::Vec3(10.0f, 0.0f, 0.0f)});
    CHECK(curve.isValid(), "3D 2-point curve valid");

    fm::Vec3 p0 = curve.evaluate(0.0f);
    CHECK(std::fabs(p0.x) < EPS && std::fabs(p0.y) < EPS && std::fabs(p0.z) < EPS, "3D t=0 → start");

    fm::Vec3 p1 = curve.evaluate(1.0f);
    CHECK(std::fabs(p1.x - 10.0f) < EPS && std::fabs(p1.y) < EPS && std::fabs(p1.z) < EPS, "3D t=1 → end");

    fm::Vec3 p05 = curve.evaluate(0.5f);
    CHECK(std::fabs(p05.x - 5.0f) < EPS && std::fabs(p05.y) < EPS && std::fabs(p05.z) < EPS, "3D t=0.5 → midpoint");
}

static void test_curve3d_cubic() {
    SECTION("BezierCurve3D: Cubic");
    fm::BezierCurve3D curve({
        fm::Vec3(0.0f, 0.0f, 0.0f),
        fm::Vec3(0.0f, 10.0f, 0.0f),
        fm::Vec3(10.0f, 10.0f, 0.0f),
        fm::Vec3(10.0f, 0.0f, 0.0f)
    });
    fm::Vec3 p05 = curve.evaluate(0.5f);
    CHECK(std::fabs(p05.x - 5.0f) < EPS && std::fabs(p05.y - 7.5f) < EPS && std::fabs(p05.z) < EPS, "3D cubic t=0.5 → (5,7.5,0)");
}

static void test_curve3d_derivative() {
    SECTION("BezierCurve3D: Derivative");
    fm::BezierCurve3D curve({fm::Vec3(0.0f, 0.0f, 0.0f), fm::Vec3(10.0f, 0.0f, 0.0f)});
    fm::Vec3 d = curve.derivative(0.5f);
    CHECK(std::fabs(d.x - 10.0f) < EPS && std::fabs(d.y) < EPS && std::fabs(d.z) < EPS, "3D derivative = (10,0,0)");
}

static void test_curve3d_sample() {
    SECTION("BezierCurve3D: Sample");
    fm::BezierCurve3D curve({fm::Vec3(0.0f, 0.0f, 0.0f), fm::Vec3(10.0f, 0.0f, 0.0f)});
    auto points = curve.sample(3);
    CHECK(points.size() == 4, "3-sample → 4 points");
    CHECK(std::fabs(points[3].x - 10.0f) < EPS, "3D sample[3] = end");
}

static void test_curve3d_arc_length() {
    SECTION("BezierCurve3D: Arc Length");
    fm::BezierCurve3D curve({fm::Vec3(0.0f, 0.0f, 0.0f), fm::Vec3(10.0f, 0.0f, 0.0f)});
    float len = curve.arcLength();
    CHECK(std::fabs(len - 10.0f) < EPS, "3D arc length = 10");
}

// ---- Path ----

static void test_path_empty() {
    SECTION("Path: Empty");
    fm::Path path;
    CHECK(path.segmentCount() == 0, "No segments");
    CHECK(path.totalLength() == 0.0f, "Zero total length");
    fm::Vec2 p = path.evaluate(0.5f);
    CHECK(p == fm::Vec2(0.0f, 0.0f), "Empty path → origin");
}

static void test_path_single_segment() {
    SECTION("Path: Single Segment");
    fm::Path path;
    path.addSegment({fm::Vec2(0.0f, 0.0f), fm::Vec2(10.0f, 0.0f)});
    CHECK(path.segmentCount() == 1, "1 segment");
    CHECK(std::fabs(path.totalLength() - 10.0f) < EPS, "Total length = 10");

    fm::Vec2 p0 = path.evaluate(0.0f);
    CHECK(std::fabs(p0.x) < EPS && std::fabs(p0.y) < EPS, "Path t=0 → start");

    fm::Vec2 p1 = path.evaluate(1.0f);
    CHECK(std::fabs(p1.x - 10.0f) < EPS, "Path t=1 → end");
}

static void test_path_two_segments() {
    SECTION("Path: Two Segments");
    fm::Path path;
    // Segment 1: (0,0) → (10,0), length 10
    // Segment 2: (10,0) → (10,10), length 10
    path.addSegment({fm::Vec2(0.0f, 0.0f), fm::Vec2(10.0f, 0.0f)});
    path.addSegment({fm::Vec2(10.0f, 0.0f), fm::Vec2(10.0f, 10.0f)});

    CHECK(path.segmentCount() == 2, "2 segments");
    CHECK(std::fabs(path.totalLength() - 20.0f) < EPS, "Total length = 20");

    // t=0.5 → halfway → (10, 0) (end of seg 1)
    fm::Vec2 p = path.evaluate(0.5f);
    CHECK(std::fabs(p.x - 10.0f) < EPS && std::fabs(p.y) < EPS, "Path t=0.5 → (10, 0)");

    // t=1.0 → (10, 10)
    fm::Vec2 p1 = path.evaluate(1.0f);
    CHECK(std::fabs(p1.x - 10.0f) < EPS && std::fabs(p1.y - 10.0f) < EPS, "Path t=1 → (10, 10)");
}

static void test_path_evaluate_at_distance() {
    SECTION("Path: Evaluate at Distance");
    fm::Path path;
    path.addSegment({fm::Vec2(0.0f, 0.0f), fm::Vec2(10.0f, 0.0f)});
    path.addSegment({fm::Vec2(10.0f, 0.0f), fm::Vec2(10.0f, 10.0f)});

    // Distance 5 → (5, 0)
    fm::Vec2 p5 = path.evaluateAtDistance(5.0f);
    CHECK(std::fabs(p5.x - 5.0f) < EPS && std::fabs(p5.y) < EPS, "Distance 5 → (5, 0)");

    // Distance 15 → (10, 5) (5 into second segment)
    fm::Vec2 p15 = path.evaluateAtDistance(15.0f);
    CHECK(std::fabs(p15.x - 10.0f) < EPS && std::fabs(p15.y - 5.0f) < EPS, "Distance 15 → (10, 5)");

    // Distance 20 → (10, 10)
    fm::Vec2 p20 = path.evaluateAtDistance(20.0f);
    CHECK(std::fabs(p20.x - 10.0f) < EPS && std::fabs(p20.y - 10.0f) < EPS, "Distance 20 → (10, 10)");
}

static void test_path_clamp() {
    SECTION("Path: Clamp");
    fm::Path path;
    path.addSegment({fm::Vec2(0.0f, 0.0f), fm::Vec2(10.0f, 0.0f)});

    fm::Vec2 below = path.evaluateAtDistance(-5.0f);
    CHECK(std::fabs(below.x) < EPS, "Distance < 0 clamped to 0");

    fm::Vec2 above = path.evaluateAtDistance(15.0f);
    CHECK(std::fabs(above.x - 10.0f) < EPS, "Distance > total clamped to end");
}

static void test_path_tangent() {
    SECTION("Path: Tangent");
    fm::Path path;
    path.addSegment({fm::Vec2(0.0f, 0.0f), fm::Vec2(10.0f, 0.0f)});
    path.addSegment({fm::Vec2(10.0f, 0.0f), fm::Vec2(10.0f, 10.0f)});

    // At distance 5 (mid seg 1): tangent = (1, 0)
    fm::Vec2 t1 = path.tangentAtDistance(5.0f);
    CHECK(std::fabs(t1.x - 1.0f) < EPS && std::fabs(t1.y) < EPS, "Tangent at dist 5 = (1, 0)");

    // At distance 15 (mid seg 2): tangent = (0, 1)
    fm::Vec2 t2 = path.tangentAtDistance(15.0f);
    CHECK(std::fabs(t2.x) < EPS && std::fabs(t2.y - 1.0f) < EPS, "Tangent at dist 15 = (0, 1)");
}

static void test_path_evaluate3d() {
    SECTION("Path: Evaluate3D");
    fm::Path path;
    path.addSegment({fm::Vec2(0.0f, 0.0f), fm::Vec2(10.0f, 0.0f)});
    fm::Vec3 p = path.evaluate3D(0.5f);
    CHECK(std::fabs(p.x - 5.0f) < EPS && std::fabs(p.y) < EPS && std::fabs(p.z) < EPS, "Path3D t=0.5 → (5, 0, 0)");
}

static void test_path_clear() {
    SECTION("Path: Clear");
    fm::Path path;
    path.addSegment({fm::Vec2(0.0f, 0.0f), fm::Vec2(10.0f, 0.0f)});
    path.addSegment({fm::Vec2(10.0f, 0.0f), fm::Vec2(10.0f, 10.0f)});
    path.clear();
    CHECK(path.segmentCount() == 0, "Cleared → 0 segments");
    CHECK(path.totalLength() == 0.0f, "Cleared → 0 length");
}

static void test_path_multi_segment() {
    SECTION("Path: Multi Segment");
    fm::Path path;
    // 3 segments, each length 10.
    path.addSegment({fm::Vec2(0.0f, 0.0f), fm::Vec2(10.0f, 0.0f)});
    path.addSegment({fm::Vec2(10.0f, 0.0f), fm::Vec2(10.0f, 10.0f)});
    path.addSegment({fm::Vec2(10.0f, 10.0f), fm::Vec2(0.0f, 10.0f)});

    CHECK(path.segmentCount() == 3, "3 segments");
    CHECK(std::fabs(path.totalLength() - 30.0f) < EPS, "Total length = 30");

    // t = 1/3 → (10, 0)
    fm::Vec2 p1 = path.evaluate(1.0f / 3.0f);
    CHECK(std::fabs(p1.x - 10.0f) < EPS && std::fabs(p1.y) < EPS, "t=1/3 → (10, 0)");

    // t = 2/3 → (10, 10)
    fm::Vec2 p2 = path.evaluate(2.0f / 3.0f);
    CHECK(std::fabs(p2.x - 10.0f) < EPS && std::fabs(p2.y - 10.0f) < EPS, "t=2/3 → (10, 10)");

    // t = 1 → (0, 10)
    fm::Vec2 p3 = path.evaluate(1.0f);
    CHECK(std::fabs(p3.x) < EPS && std::fabs(p3.y - 10.0f) < EPS, "t=1 → (0, 10)");
}

static void test_curve2d_higher_degree() {
    SECTION("BezierCurve2D: Higher Degree");
    // 5 control points.
    fm::BezierCurve2D curve({
        fm::Vec2(0.0f, 0.0f),
        fm::Vec2(0.0f, 10.0f),
        fm::Vec2(10.0f, 10.0f),
        fm::Vec2(10.0f, 10.0f),
        fm::Vec2(10.0f, 0.0f)
    });
    CHECK(curve.isValid(), "5-point curve valid");
    fm::Vec2 p0 = curve.evaluate(0.0f);
    CHECK(std::fabs(p0.x) < EPS && std::fabs(p0.y) < EPS, "5-pt t=0 → start");
    fm::Vec2 p1 = curve.evaluate(1.0f);
    CHECK(std::fabs(p1.x - 10.0f) < EPS && std::fabs(p1.y) < EPS, "5-pt t=1 → end");
}

static void test_curve3d_higher_degree() {
    SECTION("BezierCurve3D: Higher Degree");
    fm::BezierCurve3D curve({
        fm::Vec3(0.0f, 0.0f, 0.0f),
        fm::Vec3(0.0f, 10.0f, 0.0f),
        fm::Vec3(10.0f, 10.0f, 0.0f),
        fm::Vec3(10.0f, 10.0f, 0.0f),
        fm::Vec3(10.0f, 0.0f, 0.0f)
    });
    CHECK(curve.isValid(), "3D 5-point curve valid");
    fm::Vec3 p1 = curve.evaluate(1.0f);
    CHECK(std::fabs(p1.x - 10.0f) < EPS && std::fabs(p1.y) < EPS, "3D 5-pt t=1 → end");
}

int main() {
    std::printf("=== Bezier Curve Step 27n ===\n");

    test_curve2d_empty();
    test_curve2d_single_point();
    test_curve2d_linear();
    test_curve2d_quadratic();
    test_curve2d_cubic();
    test_curve2d_clamp();
    test_curve2d_derivative();
    test_curve2d_derivative_quadratic();
    test_curve2d_sample();
    test_curve2d_arc_length();
    test_curve2d_set_controls();
    test_curve3d_linear();
    test_curve3d_cubic();
    test_curve3d_derivative();
    test_curve3d_sample();
    test_curve3d_arc_length();
    test_path_empty();
    test_path_single_segment();
    test_path_two_segments();
    test_path_evaluate_at_distance();
    test_path_clamp();
    test_path_tangent();
    test_path_evaluate3d();
    test_path_clear();
    test_path_multi_segment();
    test_curve2d_higher_degree();
    test_curve3d_higher_degree();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
