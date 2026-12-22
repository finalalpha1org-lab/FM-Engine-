// ============================================================================
// Option S: Catmull-Rom Spline System — Tests
// ============================================================================

#include "math/CatmullRom.h"
#include "core/Assert.h"

#include <cstdio>
#include <cmath>

using namespace fm;

static int passed = 0;
static int failed = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++passed; } \
        else { ++failed; std::printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while(0)

int main() {
    // ---- CatmullRomConfig ----
    CatmullRomConfig config;
    CHECK(config.paramMode == CatmullRomConfig::ParamMode::Centripetal);
    CHECK(config.tension == 1.0f);
    CHECK(config.closed == false);
    CHECK(config.useArcLength == false);
    CHECK(config.defaultSegments == 20);

    // Custom config.
    CatmullRomConfig customConfig;
    customConfig.tension = 0.5f;
    customConfig.closed = true;
    customConfig.useArcLength = true;
    CHECK(customConfig.tension == 0.5f);
    CHECK(customConfig.closed == true);

    // ---- CatmullRomSpline 3D ----
    // Simple 4-point spline.
    std::vector<Vec3> points = {
        Vec3(0.0f, 0.0f, 0.0f),
        Vec3(1.0f, 1.0f, 0.0f),
        Vec3(2.0f, 0.0f, 0.0f),
        Vec3(3.0f, 1.0f, 0.0f),
    };

    CatmullRomSpline spline(points);
    CHECK(spline.isValid());
    CHECK(spline.pointCount() == 4);

    // Evaluate at t=0 and t=1 should be the first and last points
    // (for open splines).
    Vec3 p0 = spline.evaluate(0.0f);
    Vec3 p1 = spline.evaluate(1.0f);

    // For open splines, evaluate(0) should be close to the first point.
    // (Catmull-Rom passes through all points, so t=0 → first point,
    // t=1 → last point for an open spline.)
    CHECK(std::abs(p0.x - 0.0f) < 0.1f);
    CHECK(std::abs(p1.x - 3.0f) < 0.1f);

    // Evaluate at midpoint should be between the points.
    Vec3 mid = spline.evaluate(0.5f);
    CHECK(mid.x > 0.0f && mid.x < 3.0f);

    // Sample the spline.
    std::vector<Vec3> samples = spline.sample(11);
    CHECK(samples.size() == 11);

    // Samples should be in order.
    bool monotonicX = true;
    for (std::size_t i = 1; i < samples.size(); ++i) {
        if (samples[i].x < samples[i-1].x - 0.01f) {
            monotonicX = false;
            break;
        }
    }
    CHECK(monotonicX);

    // ---- Tangent ----
    Vec3 tangent = spline.tangentAt(0.5f);
    CHECK(tangent.lengthSq() > 0.0f);
    // Tangent should be roughly in the X direction.
    CHECK(std::abs(tangent.x) > std::abs(tangent.z));

    // ---- Closed spline ----
    CatmullRomConfig closedConfig;
    closedConfig.closed = true;

    std::vector<Vec3> circlePoints = {
        Vec3(1.0f, 0.0f, 0.0f),
        Vec3(0.0f, 1.0f, 0.0f),
        Vec3(-1.0f, 0.0f, 0.0f),
        Vec3(0.0f, -1.0f, 0.0f),
    };

    CatmullRomSpline closedSpline(circlePoints, closedConfig);
    CHECK(closedSpline.isValid());

    // Closed spline: evaluate(0) should be close to the first point,
    // and evaluate(1) should also be close to the first point.
    Vec3 closedStart = closedSpline.evaluate(0.0f);
    Vec3 closedEnd = closedSpline.evaluate(1.0f);
    CHECK(std::abs(closedStart.x - 1.0f) < 0.1f);
    CHECK(std::abs(closedEnd.x - 1.0f) < 0.1f);

    // The closed spline should form a loop (all points near origin).
    std::vector<Vec3> closedSamples = closedSpline.sample(20);
    bool nearCircle = true;
    for (const auto& s : closedSamples) {
        if (std::abs(s.length() - 1.0f) > 0.3f) {
            nearCircle = false;
            break;
        }
    }
    CHECK(nearCircle);

    // ---- Tension ----
    // Tension 0 = loose (wider curve), tension > 1 = tight.
    CatmullRomConfig looseConfig;
    looseConfig.tension = 0.0f;

    CatmullRomSpline looseSpline(points, looseConfig);
    CatmullRomSpline tightSpline(points, [] {
        CatmullRomConfig c; c.tension = 2.0f; return c;
    }());

    // Both should produce valid curves.
    CHECK(looseSpline.isValid());
    CHECK(tightSpline.isValid());

    // ---- Arc length ----
    CatmullRomConfig arcConfig;
    arcConfig.useArcLength = true;
    arcConfig.defaultSegments = 50;

    CatmullRomSpline arcSpline(points, arcConfig);
    CHECK(arcSpline.totalLength() > 0.0f);

    // Arc length at t=0 should be 0.
    CHECK(arcSpline.arcLengthAt(0.0f) < 0.001f);

    // Arc length at t=1 should be close to total length.
    float arcAtEnd = arcSpline.arcLengthAt(1.0f);
    CHECK(std::abs(arcAtEnd - arcSpline.totalLength()) < 0.01f);

    // ---- Sample with position and tangent ----
    CatmullRomSpline::Sample sample = spline.sample(0.5f);
    CHECK(sample.position.x > 0.0f && sample.position.x < 3.0f);
    CHECK(sample.tangent.lengthSq() > 0.0f);

    // ---- Closest point ----
    Vec3 closest = spline.closestPoint(Vec3(1.5f, 0.5f, 0.0f));
    CHECK(closest.x > 0.0f && closest.x < 3.0f);

    float dist = spline.distanceTo(Vec3(1.5f, 0.5f, 0.0f));
    CHECK(dist >= 0.0f);

    // ---- CatmullRomSpline2D ----
    std::vector<Vec2> points2D = {
        Vec2(0.0f, 0.0f),
        Vec2(1.0f, 1.0f),
        Vec2(2.0f, 0.0f),
        Vec2(3.0f, 1.0f),
    };

    CatmullRomSpline2D spline2D(points2D);
    CHECK(spline2D.isValid());
    CHECK(spline2D.pointCount() == 4);

    Vec2 p2d0 = spline2D.evaluate(0.0f);
    Vec2 p2d1 = spline2D.evaluate(1.0f);
    CHECK(std::abs(p2d0.x - 0.0f) < 0.1f);
    CHECK(std::abs(p2d1.x - 3.0f) < 0.1f);

    // Sample 2D.
    std::vector<Vec2> samples2D = spline2D.sample(11);
    CHECK(samples2D.size() == 11);

    // ---- 2D Closed spline ----
    CatmullRomConfig closedConfig2D;
    closedConfig2D.closed = true;

    std::vector<Vec2> circle2D = {
        Vec2(1.0f, 0.0f),
        Vec2(0.0f, 1.0f),
        Vec2(-1.0f, 0.0f),
        Vec2(0.0f, -1.0f),
    };

    CatmullRomSpline2D closed2D(circle2D, closedConfig2D);
    Vec2 closed2DStart = closed2D.evaluate(0.0f);
    Vec2 closed2DEnd = closed2D.evaluate(1.0f);
    CHECK(std::abs(closed2DStart.x - 1.0f) < 0.1f);
    CHECK(std::abs(closed2DEnd.x - 1.0f) < 0.1f);

    // ---- CatmullRomPath ----
    CatmullRomPath path;
    path.addPoint(Vec3(0.0f, 0.0f, 0.0f));
    path.addPoint(Vec3(1.0f, 1.0f, 0.0f));
    path.addPoint(Vec3(2.0f, 0.0f, 0.0f));
    path.addPoint(Vec3(3.0f, 1.0f, 0.0f));

    CHECK(path.isValid());
    CHECK(path.pointCount() == 4);

    // Evaluate path.
    Vec3 pathEval = path.evaluate(0.5f);
    CHECK(pathEval.x > 0.0f && pathEval.x < 3.0f);

    // Sample path.
    std::vector<Vec3> pathSamples = path.sample(11);
    CHECK(pathSamples.size() == 11);

    // Tangent on path.
    Vec3 pathTangent = path.tangentAt(0.5f);
    CHECK(pathTangent.lengthSq() > 0.0f);

    // Closest point on path.
    Vec3 pathClosest = path.closestPoint(Vec3(1.5f, 0.5f, 0.0f));
    CHECK(pathClosest.x > 0.0f && pathClosest.x < 3.0f);

    // ---- Path with closed loop ----
    CatmullRomConfig pathClosedConfig;
    pathClosedConfig.closed = true;

    CatmullRomPath closedPath(pathClosedConfig);
    closedPath.addPoints(circlePoints);

    CHECK(closedPath.isValid());
    Vec3 closedPathStart = closedPath.evaluate(0.0f);
    Vec3 closedPathEnd = closedPath.evaluate(1.0f);
    CHECK(std::abs(closedPathStart.x - 1.0f) < 0.1f);
    CHECK(std::abs(closedPathEnd.x - 1.0f) < 0.1f);

    // ---- Move point ----
    CatmullRomPath movablePath;
    movablePath.addPoint(Vec3(0.0f, 0.0f, 0.0f));
    movablePath.addPoint(Vec3(1.0f, 0.0f, 0.0f));
    movablePath.addPoint(Vec3(2.0f, 0.0f, 0.0f));

    Vec3 beforeMove = movablePath.evaluate(0.5f);
    CHECK(movablePath.movePoint(1, Vec3(1.0f, 5.0f, 0.0f)));
    Vec3 afterMove = movablePath.evaluate(0.5f);
    CHECK(afterMove.y > beforeMove.y);

    // ---- Remove point ----
    CatmullRomPath removePath;
    removePath.addPoint(Vec3(0.0f, 0.0f, 0.0f));
    removePath.addPoint(Vec3(1.0f, 0.0f, 0.0f));
    removePath.addPoint(Vec3(2.0f, 0.0f, 0.0f));

    CHECK(removePath.pointCount() == 3);
    CHECK(removePath.removePoint(1));
    CHECK(removePath.pointCount() == 2);

    // ---- Set points ----
    CatmullRomPath setPath;
    setPath.setPoints(points);
    CHECK(setPath.pointCount() == 4);
    CHECK(setPath.isValid());

    // ---- Clear ----
    setPath.clear();
    CHECK(setPath.pointCount() == 0);
    CHECK(!setPath.isValid());

    // ---- Determinism ----
    CatmullRomSpline det1(points);
    CatmullRomSpline det2(points);

    Vec3 r1 = det1.evaluate(0.5f);
    Vec3 r2 = det2.evaluate(0.5f);
    CHECK(std::abs(r1.x - r2.x) < 1e-6f);
    CHECK(std::abs(r1.y - r2.y) < 1e-6f);
    CHECK(std::abs(r1.z - r2.z) < 1e-6f);

    // ---- Edge cases ----
    CatmullRomSpline emptySpline;
    CHECK(!emptySpline.isValid());

    CatmullRomSpline singleSpline({Vec3(1.0f, 2.0f, 3.0f)});
    CHECK(!singleSpline.isValid());  // Single point is not a valid spline
    Vec3 singleEval = singleSpline.evaluate(0.5f);
    CHECK(std::abs(singleEval.x - 1.0f) < 0.1f);

    // Two points — should interpolate linearly.
    CatmullRomSpline twoSpline({Vec3(0.0f, 0.0f, 0.0f), Vec3(10.0f, 0.0f, 0.0f)});
    Vec3 twoMid = twoSpline.evaluate(0.5f);
    CHECK(std::abs(twoMid.x - 5.0f) < 0.01f);

    // ---- 3D spline with Z variation ----
    std::vector<Vec3> zigzag = {
        Vec3(0.0f, 0.0f, 0.0f),
        Vec3(1.0f, 1.0f, 2.0f),
        Vec3(2.0f, 0.0f, 4.0f),
        Vec3(3.0f, 1.0f, 6.0f),
    };

    CatmullRomSpline zigzagSpline(zigzag);
    std::vector<Vec3> zigzagSamples = zigzagSpline.sample(11);

    // Z should increase monotonically.
    bool zMonotonic = true;
    for (std::size_t i = 1; i < zigzagSamples.size(); ++i) {
        if (zigzagSamples[i].z < zigzagSamples[i-1].z - 0.01f) {
            zMonotonic = false;
            break;
        }
    }
    CHECK(zMonotonic);

    // ---- Set config after construction ----
    CatmullRomSpline dynamicSpline(points);
    CHECK(!dynamicSpline.config().closed);

    CatmullRomConfig newConfig;
    newConfig.closed = true;
    dynamicSpline.setConfig(newConfig);
    CHECK(dynamicSpline.config().closed);

    // After setting closed, evaluate(0) and evaluate(1) should match.
    Vec3 dynStart = dynamicSpline.evaluate(0.0f);
    Vec3 dynEnd = dynamicSpline.evaluate(1.0f);
    CHECK(std::abs(dynStart.x - dynEnd.x) < 0.1f);

    std::printf("\n=== Option S: Catmull-Rom Spline System ===\n");
    std::printf("Passed: %d, Failed: %d\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
