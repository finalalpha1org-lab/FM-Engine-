#pragma once
#include <cmath>

// FM Engine core math types: Vec2, Vec3, Vec4, Mat4, Quat.
// All components are floats. Mat4 is stored column-major (column j is
// m[j][0..3]), which matches the common graphics convention.

namespace fm {

// ============================ Vec2 ========================================
struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    Vec2() = default;
    Vec2(float x_, float y_) : x(x_), y(y_) {}

    Vec2 operator+(const Vec2& o) const { return Vec2(x + o.x, y + o.y); }
    Vec2 operator-(const Vec2& o) const { return Vec2(x - o.x, y - o.y); }
    Vec2 operator*(float s) const { return Vec2(x * s, y * s); }
    Vec2 operator/(float s) const { return Vec2(x / s, y / s); }
    Vec2 operator-() const { return Vec2(-x, -y); }

    float dot(const Vec2& o) const { return x * o.x + y * o.y; }
    float lengthSq() const { return dot(*this); }
    float length() const { return std::sqrt(lengthSq()); }
    Vec2 normalized() const {
        float len = length();
        return len > 0.0f ? (*this) / len : Vec2(0.0f, 0.0f);
    }
    Vec2 lerp(const Vec2& o, float t) const { return *this + (o - *this) * t; }
};

inline Vec2 operator*(float s, const Vec2& v) { return v * s; }

// ============================ Vec3 ========================================
struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    Vec3() = default;
    Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}

    Vec3 operator+(const Vec3& o) const { return Vec3(x + o.x, y + o.y, z + o.z); }
    Vec3 operator-(const Vec3& o) const { return Vec3(x - o.x, y - o.y, z - o.z); }
    Vec3 operator*(float s) const { return Vec3(x * s, y * s, z * s); }
    Vec3 operator/(float s) const { return Vec3(x / s, y / s, z / s); }
    Vec3 operator-() const { return Vec3(-x, -y, -z); }

    Vec3& operator+=(const Vec3& o) {
        x += o.x;
        y += o.y;
        z += o.z;
        return *this;
    }
    Vec3& operator-=(const Vec3& o) {
        x -= o.x;
        y -= o.y;
        z -= o.z;
        return *this;
    }
    Vec3& operator*=(float s) {
        x *= s;
        y *= s;
        z *= s;
        return *this;
    }
    Vec3& operator/=(float s) {
        x /= s;
        y /= s;
        z /= s;
        return *this;
    }

    float dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3 cross(const Vec3& o) const {
        return Vec3(y * o.z - z * o.y,
                    z * o.x - x * o.z,
                    x * o.y - y * o.x);
    }
    float lengthSq() const { return dot(*this); }
    float length() const { return std::sqrt(lengthSq()); }
    Vec3 normalized() const {
        float len = length();
        return len > 0.0f ? (*this) / len : Vec3(0.0f, 0.0f, 0.0f);
    }
    Vec3 lerp(const Vec3& o, float t) const { return *this + (o - *this) * t; }
};

inline Vec3 operator*(float s, const Vec3& v) { return v * s; }

// ============================ Vec4 ========================================
struct Vec4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;

    Vec4() = default;
    Vec4(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}

    Vec4 operator+(const Vec4& o) const {
        return Vec4(x + o.x, y + o.y, z + o.z, w + o.w);
    }
    Vec4 operator-(const Vec4& o) const {
        return Vec4(x - o.x, y - o.y, z - o.z, w - o.w);
    }
    Vec4 operator*(float s) const { return Vec4(x * s, y * s, z * s, w * s); }
    Vec4 operator/(float s) const { return Vec4(x / s, y / s, z / s, w / s); }

    float dot(const Vec4& o) const {
        return x * o.x + y * o.y + z * o.z + w * o.w;
    }
    float lengthSq() const { return dot(*this); }
    float length() const { return std::sqrt(lengthSq()); }
    Vec4 normalized() const {
        float len = length();
        return len > 0.0f ? (*this) / len : Vec4(0.0f, 0.0f, 0.0f, 0.0f);
    }
};

inline Vec4 operator*(float s, const Vec4& v) { return v * s; }

// ============================ Mat4 ========================================
struct Mat4 {
    // Column-major: element (row r, column c) is m[c][r].
    float m[4][4] = {
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
    };

    Mat4() = default;

    static Mat4 identity() { return Mat4(); }

    static Mat4 translation(const Vec3& t) {
        Mat4 r;
        r.m[3][0] = t.x;
        r.m[3][1] = t.y;
        r.m[3][2] = t.z;
        return r;
    }

    static Mat4 scale(const Vec3& s) {
        Mat4 r;
        r.m[0][0] = s.x;
        r.m[1][1] = s.y;
        r.m[2][2] = s.z;
        return r;
    }

    // Right-handed look-at view matrix. `eye` is the camera position,
    // `target` the point it looks at, `up` the world up direction.
    static Mat4 lookAt(const Vec3& eye, const Vec3& target, const Vec3& up) {
        Vec3 z = (eye - target).normalized();
        Vec3 x = up.cross(z).normalized();
        Vec3 y = z.cross(x);

        Mat4 r;
        r.m[0][0] = x.x; r.m[1][0] = x.y; r.m[2][0] = x.z; r.m[3][0] = 0.0f;
        r.m[0][1] = y.x; r.m[1][1] = y.y; r.m[2][1] = y.z; r.m[3][1] = 0.0f;
        r.m[0][2] = z.x; r.m[1][2] = z.y; r.m[2][2] = z.z; r.m[3][2] = 0.0f;
        r.m[0][3] = -x.dot(eye);
        r.m[1][3] = -y.dot(eye);
        r.m[2][3] = -z.dot(eye);
        r.m[3][3] = 1.0f;
        return r;
    }

    // Right-handed perspective projection matrix. `fovY` is the
    // vertical field of view in radians, `aspect` width/height,
    // `near`/`far` the clip-plane distances (far can be infinity).
    static Mat4 perspective(float fovY, float aspect, float near, float far) {
        float f = 1.0f / std::tan(fovY * 0.5f);
        float nf = 1.0f / (near - far);

        Mat4 r;
        r.m[0][0] = f / aspect;
        r.m[1][1] = f;
        r.m[2][2] = (far + near) * nf;
        r.m[3][2] = -1.0f;
        r.m[2][3] = 2.0f * far * near * nf;
        return r;
    }

    static Mat4 rotation(const class Quat& q);

    Mat4 operator*(const Mat4& o) const {
        Mat4 r;
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 4; ++row) {
                r.m[col][row] =
                    m[0][row] * o.m[col][0] +
                    m[1][row] * o.m[col][1] +
                    m[2][row] * o.m[col][2] +
                    m[3][row] * o.m[col][3];
            }
        }
        return r;
    }

    Vec4 operator*(const Vec4& v) const {
        return Vec4(
            m[0][0] * v.x + m[1][0] * v.y + m[2][0] * v.z + m[3][0] * v.w,
            m[0][1] * v.x + m[1][1] * v.y + m[2][1] * v.z + m[3][1] * v.w,
            m[0][2] * v.x + m[1][2] * v.y + m[2][2] * v.z + m[3][2] * v.w,
            m[0][3] * v.x + m[1][3] * v.y + m[2][3] * v.z + m[3][3] * v.w);
    }

    // Transform a point (includes translation, w = 1).
    Vec3 transformPoint(const Vec3& v) const {
        Vec4 r = (*this) * Vec4(v.x, v.y, v.z, 1.0f);
        return Vec3(r.x, r.y, r.z);
    }

    // Transform a direction (ignores translation, w = 0).
    Vec3 transformDirection(const Vec3& v) const {
        Vec4 r = (*this) * Vec4(v.x, v.y, v.z, 0.0f);
        return Vec3(r.x, r.y, r.z);
    }
};

// ============================ Quat ========================================
struct Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;

    Quat() = default;
    Quat(float x_, float y_, float z_, float w_)
        : x(x_), y(y_), z(z_), w(w_) {}

    static Quat identity() { return Quat(0.0f, 0.0f, 0.0f, 1.0f); }

    // Builds a rotation of `angleRad` radians around the given axis.
    static Quat fromAxisAngle(const Vec3& axis, float angleRad) {
        Vec3 a = axis.normalized();
        float half = angleRad * 0.5f;
        float s = std::sin(half);
        return Quat(a.x * s, a.y * s, a.z * s, std::cos(half));
    }

    Quat operator*(const Quat& o) const {
        return Quat(
            w * o.x + x * o.w + y * o.z - z * o.y,
            w * o.y - x * o.z + y * o.w + z * o.x,
            w * o.z + x * o.y - y * o.x + z * o.w,
            w * o.w - x * o.x - y * o.y - z * o.z);
    }

    Quat conjugate() const { return Quat(-x, -y, -z, w); }

    Quat operator/(float s) const { return Quat(x / s, y / s, z / s, w / s); }

    Quat normalized() const {
        float len = std::sqrt(x * x + y * y + z * z + w * w);
        return len > 0.0f ? (*this) / len : Quat(0.0f, 0.0f, 0.0f, 1.0f);
    }

    // Rotates a vector by this quaternion (assumed normalized).
    Vec3 rotate(const Vec3& v) const {
        Vec3 qv(x, y, z);
        Vec3 t = Vec3(
            qv.y * v.z - qv.z * v.y,
            qv.z * v.x - qv.x * v.z,
            qv.x * v.y - qv.y * v.x) * 2.0f;
        Vec3 t2 = Vec3(
            qv.y * t.z - qv.z * t.y,
            qv.z * t.x - qv.x * t.z,
            qv.x * t.y - qv.y * t.x);
        return v + t * w + t2;
    }
};

inline Mat4 Mat4::rotation(const Quat& q) {
    float x = q.x, y = q.y, z = q.z, w = q.w;
    float x2 = x + x, y2 = y + y, z2 = z + z;
    float xx = x * x2, xy = x * y2, xz = x * z2;
    float yy = y * y2, yz = y * z2, zz = z * z2;
    float wx = w * x2, wy = w * y2, wz = w * z2;

    Mat4 r;
    r.m[0][0] = 1.0f - (yy + zz);
    r.m[0][1] = xy + wz;
    r.m[0][2] = xz - wy;
    r.m[0][3] = 0.0f;
    r.m[1][0] = xy - wz;
    r.m[1][1] = 1.0f - (xx + zz);
    r.m[1][2] = yz + wx;
    r.m[1][3] = 0.0f;
    r.m[2][0] = xz + wy;
    r.m[2][1] = yz - wx;
    r.m[2][2] = 1.0f - (xx + yy);
    r.m[2][3] = 0.0f;
    r.m[3][0] = 0.0f;
    r.m[3][1] = 0.0f;
    r.m[3][2] = 0.0f;
    r.m[3][3] = 1.0f;
    return r;
}

} // namespace fm
