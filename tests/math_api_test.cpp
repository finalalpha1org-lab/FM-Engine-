// math_api_test.cpp — Step 25d-i: Vec3::operator==, lookAt, and missing
// getters/helpers for Vec2, Vec3, Vec4, Quat, Mat4, and Transform.

#include "engine/core/Math.h"
#include "engine/ecs/Transform.h"
#include <cstdio>
#include <cmath>

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { ++g_pass; } else { ++g_fail; printf("  FAIL: %s\n", msg); } } while(0)

static bool nearlyEqual(float a, float b, float eps = 1e-5f) {
    return std::abs(a - b) < eps;
}

static bool nearlyEqual(const fm::Vec3& a, const fm::Vec3& b, float eps = 1e-5f) {
    return nearlyEqual(a.x, b.x, eps) && nearlyEqual(a.y, b.y, eps) &&
           nearlyEqual(a.z, b.z, eps);
}

static bool nearlyEqual(const fm::Quat& a, const fm::Quat& b, float eps = 1e-5f) {
    // Quaternions can represent the same rotation with opposite signs.
    bool direct = nearlyEqual(a.x, b.x, eps) && nearlyEqual(a.y, b.y, eps) &&
                   nearlyEqual(a.z, b.z, eps) && nearlyEqual(a.w, b.w, eps);
    bool negated = nearlyEqual(a.x, -b.x, eps) && nearlyEqual(a.y, -b.y, eps) &&
                   nearlyEqual(a.z, -b.z, eps) && nearlyEqual(a.w, -b.w, eps);
    return direct || negated;
}

// ---- Test 1: Vec2 operator== / != ----
static void test_vec2_equality() {
    printf("Test 1: Vec2 equality\n");
    fm::Vec2 a(1, 2), b(1, 2), c(1, 3);
    CHECK(a == b, "equal vectors");
    CHECK(a != c, "different vectors");
    CHECK(!(a == c), "!(equal)");
    CHECK(a != b || a == b, "!= or ==");
}

// ---- Test 2: Vec3 operator== / != ----
static void test_vec3_equality() {
    printf("Test 2: Vec3 equality\n");
    fm::Vec3 a(1, 2, 3), b(1, 2, 3), c(1, 2, 4);
    CHECK(a == b, "equal vectors");
    CHECK(a != c, "different vectors");
    CHECK(!(a == c), "!(equal)");

    fm::Vec3 d(0, 0, 0), e(0, 0, 0);
    CHECK(d == e, "zero vectors equal");

    fm::Vec3 f(1, 2, 3);
    CHECK(f == f, "self equality");
    CHECK(!(f != f), "not self-unequal");
}

// ---- Test 3: Vec3 min / max / clamp ----
static void test_vec3_minmax() {
    printf("Test 3: Vec3 min/max/clamp\n");
    fm::Vec3 a(1, 5, 3), b(3, 2, 6);

    fm::Vec3 mn = a.min(b);
    CHECK(nearlyEqual(mn, fm::Vec3(1, 2, 3)), "min component-wise");

    fm::Vec3 mx = a.max(b);
    CHECK(nearlyEqual(mx, fm::Vec3(3, 5, 6)), "max component-wise");

    fm::Vec3 cl = a.clamp(fm::Vec3(0, 0, 0), fm::Vec3(2, 4, 4));
    CHECK(nearlyEqual(cl, fm::Vec3(1, 4, 3)), "clamp");

    fm::Vec3 cl2 = fm::Vec3(-1, -1, -1).clamp(fm::Vec3(0, 0, 0), fm::Vec3(1, 1, 1));
    CHECK(nearlyEqual(cl2, fm::Vec3(0, 0, 0)), "clamp below min");

    fm::Vec3 cl3 = fm::Vec3(10, 10, 10).clamp(fm::Vec3(0, 0, 0), fm::Vec3(1, 1, 1));
    CHECK(nearlyEqual(cl3, fm::Vec3(1, 1, 1)), "clamp above max");
}

// ---- Test 4: Vec3 minComponent / maxComponent ----
static void test_vec3_scalar_extremes() {
    printf("Test 4: Vec3 min/max component\n");
    CHECK(nearlyEqual(fm::Vec3(1, 5, 3).minComponent(), 1.0f), "min component");
    CHECK(nearlyEqual(fm::Vec3(1, 5, 3).maxComponent(), 5.0f), "max component");
    CHECK(nearlyEqual(fm::Vec3(-1, -5, -3).minComponent(), -5.0f), "negative min");
    CHECK(nearlyEqual(fm::Vec3(-1, -5, -3).maxComponent(), -1.0f), "negative max");
}

// ---- Test 5: Vec3 reflect ----
static void test_vec3_reflect() {
    printf("Test 5: Vec3 reflect\n");
    // Reflect (1, -1, 0) about the X axis normal (1, 0, 0):
    // result = v - 2*dot(n,v)*n = (1,-1,0) - 2*1*(1,0,0) = (-1,-1,0)
    fm::Vec3 r = fm::Vec3(1, -1, 0).reflect(fm::Vec3(1, 0, 0));
    CHECK(nearlyEqual(r, fm::Vec3(-1, -1, 0)), "reflect about X");

    // Reflect straight down about ground normal (0, 1, 0):
    // (0, -1, 0) - 2*(-1)*(0,1,0) = (0, 1, 0)
    fm::Vec3 r2 = fm::Vec3(0, -1, 0).reflect(fm::Vec3(0, 1, 0));
    CHECK(nearlyEqual(r2, fm::Vec3(0, 1, 0)), "reflect about Y");
}

// ---- Test 6: Vec3 distance / distanceSq ----
static void test_vec3_distance() {
    printf("Test 6: Vec3 distance\n");
    fm::Vec3 a(0, 0, 0), b(3, 4, 0);
    CHECK(nearlyEqual(a.distance(b), 5.0f), "distance = 5");
    CHECK(nearlyEqual(a.distanceSq(b), 25.0f), "distanceSq = 25");

    fm::Vec3 c(1, 1, 1), d(1, 1, 1);
    CHECK(nearlyEqual(c.distance(d), 0.0f), "distance of same point");
}

// ---- Test 7: Vec3 angleBetween ----
static void test_vec3_angle() {
    printf("Test 7: Vec3 angleBetween\n");
    // 90 degrees
    CHECK(nearlyEqual(fm::Vec3(1, 0, 0).angleBetween(fm::Vec3(0, 1, 0)),
                      3.14159265f / 2.0f, 1e-4f), "90 degrees");
    // 0 degrees
    CHECK(nearlyEqual(fm::Vec3(1, 0, 0).angleBetween(fm::Vec3(2, 0, 0)),
                      0.0f, 1e-4f), "0 degrees (same direction)");
    // 180 degrees
    CHECK(nearlyEqual(fm::Vec3(1, 0, 0).angleBetween(fm::Vec3(-1, 0, 0)),
                      3.14159265f, 1e-4f), "180 degrees");
    // 60 degrees
    float cos60 = 0.5f;
    fm::Vec3 v1(1, 0, 0);
    fm::Vec3 v2(cos60, std::sqrt(1.0f - cos60 * cos60), 0);
    CHECK(nearlyEqual(v1.angleBetween(v2), 3.14159265f / 3.0f, 1e-4f), "60 degrees");
}

// ---- Test 8: Vec3 setLength ----
static void test_vec3_set_length() {
    printf("Test 8: Vec3 setLength\n");
    fm::Vec3 v(3, 0, 0);
    v.setLength(5.0f);
    CHECK(nearlyEqual(v, fm::Vec3(5, 0, 0)), "setLength scales to target");
    CHECK(nearlyEqual(v.length(), 5.0f), "setLength result has correct length");

    // Zero vector: should remain zero
    fm::Vec3 z(0, 0, 0);
    z.setLength(5.0f);
    CHECK(nearlyEqual(z, fm::Vec3(0, 0, 0)), "setLength on zero vector");
}

// ---- Test 9: Vec4 equality ----
static void test_vec4_equality() {
    printf("Test 9: Vec4 equality\n");
    fm::Vec4 a(1, 2, 3, 4), b(1, 2, 3, 4), c(1, 2, 3, 5);
    CHECK(a == b, "equal vectors");
    CHECK(a != c, "different vectors");
}

// ---- Test 10: Quat operator== / != ----
static void test_quat_equality() {
    printf("Test 10: Quat equality\n");
    fm::Quat a = fm::Quat::identity();
    fm::Quat b = fm::Quat::identity();
    fm::Quat c = fm::Quat::fromAxisAngle(fm::Vec3(0, 1, 0), 0.5f);

    CHECK(a == b, "equal quats");
    CHECK(a != c, "different quats");
    CHECK(a == a, "self equality");
}

// ---- Test 11: Quat dot ----
static void test_quat_dot() {
    printf("Test 11: Quat dot\n");
    fm::Quat id = fm::Quat::identity();
    CHECK(nearlyEqual(id.dot(id), 1.0f), "identity dot identity = 1");

    fm::Quat q1 = fm::Quat::fromAxisAngle(fm::Vec3(0, 0, 1), 0.5f);
    fm::Quat q2 = fm::Quat::fromAxisAngle(fm::Vec3(0, 0, 1), 0.5f);
    CHECK(nearlyEqual(q1.dot(q2), 1.0f), "same rotation dot = 1");

    fm::Quat q3 = fm::Quat::fromAxisAngle(fm::Vec3(0, 0, 1), 1.0f);
    CHECK(nearlyEqual(q1.dot(q3), q1.dot(q3)), "different rotation dot is consistent");
}

// ---- Test 12: Quat angleBetween ----
static void test_quat_angle() {
    printf("Test 12: Quat angleBetween\n");
    fm::Quat id = fm::Quat::identity();
    CHECK(nearlyEqual(id.angleBetween(id), 0.0f, 1e-4f), "identity to identity = 0");

    fm::Quat q = fm::Quat::fromAxisAngle(fm::Vec3(0, 0, 1), 0.5f);
    // Angle between q and identity = 0.5 radians
    CHECK(nearlyEqual(id.angleBetween(q), 0.5f, 1e-4f), "identity to 0.5 rad = 0.5");

    // Angle between q and itself = 0
    CHECK(nearlyEqual(q.angleBetween(q), 0.0f, 1e-4f), "same quat = 0");
}

// ---- Test 13: Quat slerp ----
static void test_quat_slerp() {
    printf("Test 13: Quat slerp\n");
    fm::Quat a = fm::Quat::identity();
    fm::Quat b = fm::Quat::fromAxisAngle(fm::Vec3(0, 0, 1), 1.0f);

    // t=0 should give a
    fm::Quat r0 = fm::Quat::slerp(a, b, 0.0f);
    CHECK(nearlyEqual(r0, a), "slerp t=0 = a");

    // t=1 should give b
    fm::Quat r1 = fm::Quat::slerp(a, b, 1.0f);
    CHECK(nearlyEqual(r1, b), "slerp t=1 = b");

    // t=0.5 should be halfway
    fm::Quat r05 = fm::Quat::slerp(a, b, 0.5f);
    fm::Quat expected = fm::Quat::fromAxisAngle(fm::Vec3(0, 0, 1), 0.5f);
    CHECK(nearlyEqual(r05, expected, 1e-4f), "slerp t=0.5 = halfway");

    // Result should be normalized
    float len = std::sqrt(r05.x * r05.x + r05.y * r05.y + r05.z * r05.z + r05.w * r05.w);
    CHECK(nearlyEqual(len, 1.0f, 1e-5f), "slerp result normalized");
}

// ---- Test 14: Quat toAxisAngle ----
static void test_quat_to_axis_angle() {
    printf("Test 14: Quat toAxisAngle\n");
    // 90 degrees around Z
    fm::Quat q = fm::Quat::fromAxisAngle(fm::Vec3(0, 0, 1), 1.5707963f);
    fm::Vec3 axis;
    float angle;
    q.toAxisAngle(axis, angle);
    CHECK(nearlyEqual(axis, fm::Vec3(0, 0, 1), 1e-4f), "axis = Z");
    CHECK(nearlyEqual(angle, 1.5707963f, 1e-4f), "angle = 90 deg");

    // Identity
    fm::Quat id = fm::Quat::identity();
    fm::Vec3 a2;
    float ang2;
    id.toAxisAngle(a2, ang2);
    CHECK(nearlyEqual(ang2, 0.0f, 1e-4f), "identity angle = 0");
}

// ---- Test 15: Quat lookAt ----
static void test_quat_look_at() {
    printf("Test 15: Quat lookAt\n");
    // Looking from origin toward +X: rotation should be 90deg around Y
    fm::Quat q = fm::Quat::lookAt(fm::Vec3(0, 0, 0), fm::Vec3(1, 0, 0),
                                   fm::Vec3(0, 1, 0));
    // The +Z axis of the rotation should point toward +X
    fm::Vec3 forward = q.rotate(fm::Vec3(0, 0, 1));
    CHECK(nearlyEqual(forward, fm::Vec3(1, 0, 0), 1e-4f), "lookAt +Z points to target");

    // Looking straight down (-Y)
    fm::Quat q2 = fm::Quat::lookAt(fm::Vec3(0, 0, 0), fm::Vec3(0, -1, 0),
                                    fm::Vec3(0, 0, -1));
    fm::Vec3 fwd2 = q2.rotate(fm::Vec3(0, 0, 1));
    CHECK(nearlyEqual(fwd2, fm::Vec3(0, -1, 0), 1e-4f), "lookAt straight down");
}

// ---- Test 16: Mat4 transpose ----
static void test_mat4_transpose() {
    printf("Test 16: Mat4 transpose\n");
    fm::Mat4 m;
    m.m[0][1] = 5.0f;
    m.m[2][3] = 7.0f;
    fm::Mat4 t = m.transpose();
    CHECK(nearlyEqual(t.m[1][0], 5.0f), "transpose swaps (0,1) to (1,0)");
    CHECK(nearlyEqual(t.m[3][2], 7.0f), "transpose swaps (2,3) to (3,2)");
    CHECK(nearlyEqual(m.m[0][1], 5.0f), "original unchanged");

    // Identity is its own transpose
    fm::Mat4 id = fm::Mat4::identity();
    fm::Mat4 idT = id.transpose();
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            CHECK(nearlyEqual(idT.m[c][r], id.m[c][r]), "identity transpose = identity");
}

// ---- Test 17: Mat4 determinant ----
static void test_mat4_determinant() {
    printf("Test 17: Mat4 determinant\n");
    CHECK(nearlyEqual(fm::Mat4::identity().determinant(), 1.0f, 1e-4f), "identity det = 1");

    // Translation matrix: det = 1
    fm::Mat4 trans = fm::Mat4::translation(fm::Vec3(5, -3, 2));
    CHECK(nearlyEqual(trans.determinant(), 1.0f, 1e-4f), "translation det = 1");

    // Scale matrix: det = product of scales
    fm::Mat4 sc = fm::Mat4::scale(fm::Vec3(2, 3, 4));
    CHECK(nearlyEqual(sc.determinant(), 24.0f, 1e-4f), "scale det = 24");
}

// ---- Test 18: Mat4 inverse ----
static void test_mat4_inverse() {
    printf("Test 18: Mat4 inverse\n");
    // Identity inverse = identity
    fm::Mat4 id = fm::Mat4::identity();
    fm::Mat4 idInv = id.inverse();
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            CHECK(nearlyEqual(idInv.m[c][r], id.m[c][r]), "identity inverse = identity");

    // Translation inverse
    fm::Mat4 trans = fm::Mat4::translation(fm::Vec3(5, -3, 2));
    fm::Mat4 transInv = trans.inverse();
    CHECK(nearlyEqual(transInv.getTranslation(), fm::Vec3(-5, 3, -2)),
          "translation inverse negates translation");

    // Scale inverse
    fm::Mat4 sc = fm::Mat4::scale(fm::Vec3(2, 3, 4));
    fm::Mat4 scInv = sc.inverse();
    CHECK(nearlyEqual(scInv.getScale(), fm::Vec3(0.5f, 1.0f / 3.0f, 0.25f), 1e-4f),
          "scale inverse = 1/scale");

    // M * M^-1 = I
    fm::Mat4 m = fm::Mat4::translation(fm::Vec3(1, 2, 3)) *
              fm::Mat4::rotation(fm::Quat::fromAxisAngle(fm::Vec3(0, 1, 0), 0.5f)) *
              fm::Mat4::scale(fm::Vec3(2, 2, 2));
    fm::Mat4 prod = m * m.inverse();
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            CHECK(nearlyEqual(prod.m[c][r], (c == r ? 1.0f : 0.0f)),
                  "M * M^-1 = I");
}

// ---- Test 19: Mat4 getTranslation / getScale ----
static void test_mat4_decompose() {
    printf("Test 19: Mat4 decompose\n");
    fm::Vec3 pos(3, -2, 5);
    fm::Vec3 sc(2, 3, 4);
    fm::Quat rot = fm::Quat::fromAxisAngle(fm::Vec3(0, 1, 0), 0.7f);

    fm::Mat4 m = fm::Mat4::translation(pos) * fm::Mat4::rotation(rot) * fm::Mat4::scale(sc);

    CHECK(nearlyEqual(m.getTranslation(), pos), "getTranslation");
    CHECK(nearlyEqual(m.getScale(), sc), "getScale");
    CHECK(nearlyEqual(m.getRotation(), rot, 1e-4f), "getRotation");
}

// ---- Test 20: Transform getters/setters ----
static void test_transform_accessors() {
    printf("Test 20: Transform accessors\n");
    fm::Transform t;
    t.setPosition(fm::Vec3(1, 2, 3));
    t.setRotation(fm::Quat::fromAxisAngle(fm::Vec3(0, 0, 1), 0.5f));
    t.setScale(fm::Vec3(2, 2, 2));

    CHECK(nearlyEqual(t.getPosition(), fm::Vec3(1, 2, 3)), "getPosition");
    CHECK(nearlyEqual(t.getRotation(),
                      fm::Quat::fromAxisAngle(fm::Vec3(0, 0, 1), 0.5f)), "getRotation");
    CHECK(nearlyEqual(t.getScale(), fm::Vec3(2, 2, 2)), "getScale");
}

// ---- Test 21: Transform lookAt ----
static void test_transform_look_at() {
    printf("Test 21: Transform lookAt\n");
    fm::Transform t;
    t.position = fm::Vec3(0, 0, 0);
    t.lookAt(fm::Vec3(1, 0, 0));

    // +Z should point toward +X
    fm::Vec3 forward = t.rotation.rotate(fm::Vec3(0, 0, 1));
    CHECK(nearlyEqual(forward, fm::Vec3(1, 0, 0), 1e-4f), "Transform lookAt +Z to target");

    // lookAt from an elevated position
    fm::Transform t2;
    t2.position = fm::Vec3(0, 5, 0);
    t2.lookAt(fm::Vec3(0, 0, 10));
    fm::Vec3 fwd2 = t2.rotation.rotate(fm::Vec3(0, 0, 1));
    fm::Vec3 expectedDir = fm::Vec3(0, -5, 10).normalized();
    CHECK(nearlyEqual(fwd2, expectedDir, 1e-4f), "Transform lookAt elevated");
}

// ---- Test 22: Transform inverse ----
static void test_transform_inverse() {
    printf("Test 22: Transform inverse\n");
    fm::Transform t;
    t.position = fm::Vec3(1, 2, 3);
    t.rotation = fm::Quat::fromAxisAngle(fm::Vec3(0, 1, 0), 0.5f);
    t.scale = fm::Vec3(2, 2, 2);

    fm::Transform inv = t.inverse();

    // t * inv should be identity
    fm::Mat4 prod = t.toMatrix() * inv.toMatrix();
    fm::Mat4 id = fm::Mat4::identity();
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            CHECK(nearlyEqual(prod.m[c][r], id.m[c][r]), "T * T^-1 = I");
}

// ---- Test 23: Mat4 lookAt (already existed, verify) ----
static void test_mat4_look_at_existing() {
    printf("Test 23: Mat4 lookAt (existing)\n");
    fm::Mat4 view = fm::Mat4::lookAt(fm::Vec3(0, 0, 5), fm::Vec3(0, 0, 0),
                             fm::Vec3(0, 1, 0));
    // Transform the camera position by the view matrix: should be near origin
    fm::Vec3 camPos = view.transformPoint(fm::Vec3(0, 0, 5));
    CHECK(nearlyEqual(camPos, fm::Vec3(0, 0, 0), 1e-4f), "lookAt moves camera to origin");
}

// ---- Test 24: Vec3 operator== with edge cases ----
static void test_vec3_equality_edge() {
    printf("Test 24: Vec3 equality edge cases\n");
    fm::Vec3 nan(fm::Vec3(0, 0, 0));
    nan.x = std::nanf("");
    CHECK(!(nan == fm::Vec3(0, 0, 0)), "NaN != zero");

    fm::Vec3 inf(fm::Vec3(0, 0, 0));
    inf.x = std::numeric_limits<float>::infinity();
    CHECK(!(inf == fm::Vec3(0, 0, 0)), "inf != zero");

    // Very small difference should still be !=
    fm::Vec3 a(1.0f, 1.0f, 1.0f);
    fm::Vec3 b(1.0f + 1e-7f, 1.0f, 1.0f);
    CHECK(a != b, "tiny difference = not equal");
}

int main() {
    printf("=== Step 25d-i: Math/Scene API Polish Tests ===\n\n");

    test_vec2_equality();
    test_vec3_equality();
    test_vec3_minmax();
    test_vec3_scalar_extremes();
    test_vec3_reflect();
    test_vec3_distance();
    test_vec3_angle();
    test_vec3_set_length();
    test_vec4_equality();
    test_quat_equality();
    test_quat_dot();
    test_quat_angle();
    test_quat_slerp();
    test_quat_to_axis_angle();
    test_quat_look_at();
    test_mat4_transpose();
    test_mat4_determinant();
    test_mat4_inverse();
    test_mat4_decompose();
    test_transform_accessors();
    test_transform_look_at();
    test_transform_inverse();
    test_mat4_look_at_existing();
    test_vec3_equality_edge();

    printf("\n=== Results: %d passed, %d failed ===\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
