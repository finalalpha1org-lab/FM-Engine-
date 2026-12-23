#pragma once
#include <algorithm>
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

    bool operator==(const Vec2& o) const { return x == o.x && y == o.y; }
    bool operator!=(const Vec2& o) const { return !(*this == o); }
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

    // ---- Comparison ----
    bool operator==(const Vec3& o) const {
        return x == o.x && y == o.y && z == o.z;
    }
    bool operator!=(const Vec3& o) const { return !(*this == o); }

    // ---- Component-wise min/max ----
    Vec3 min(const Vec3& o) const {
        return Vec3(std::min(x, o.x), std::min(y, o.y), std::min(z, o.z));
    }
    Vec3 max(const Vec3& o) const {
        return Vec3(std::max(x, o.x), std::max(y, o.y), std::max(z, o.z));
    }
    Vec3 clamp(const Vec3& lo, const Vec3& hi) const {
        return max(lo).min(hi);
    }

    // ---- Scalar min/max of components ----
    float minComponent() const { return std::min(x, std::min(y, z)); }
    float maxComponent() const { return std::max(x, std::max(y, z)); }

    // ---- Reflection ----
    // Reflect this vector about the given normal (assumed normalized).
    Vec3 reflect(const Vec3& normal) const {
        return *this - normal * (2.0f * dot(normal));
    }

    // ---- Distance ----
    float distance(const Vec3& o) const { return (o - *this).length(); }
    float distanceSq(const Vec3& o) const { return (o - *this).lengthSq(); }

    // ---- Angle between two vectors (radians) ----
    // Uses the atan2-based formula for numerical stability at all angles.
    float angleBetween(const Vec3& o) const {
        float lenSq = lengthSq() * o.lengthSq();
        if (lenSq < 1e-12f) return 0.0f;
        float cosAngle = dot(o) / std::sqrt(lenSq);
        // Clamp to avoid NaN from floating-point drift.
        cosAngle = cosAngle < -1.0f ? -1.0f : (cosAngle > 1.0f ? 1.0f : cosAngle);
        return std::acos(cosAngle);
    }

    // ---- Set length (normalizes in-place to the given length) ----
    Vec3& setLength(float len) {
        float l = length();
        if (l > 1e-12f) {
            float s = len / l;
            x *= s; y *= s; z *= s;
        }
        return *this;
    }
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

    bool operator==(const Vec4& o) const {
        return x == o.x && y == o.y && z == o.z && w == o.w;
    }
    bool operator!=(const Vec4& o) const { return !(*this == o); }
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
        // Column-major: columns 0-2 hold rotation basis, row 3 holds
        // translation (contributes to x/y/z in transformPoint).
        r.m[0][0] = x.x; r.m[1][0] = x.y; r.m[2][0] = x.z;
        r.m[0][1] = y.x; r.m[1][1] = y.y; r.m[2][1] = y.z;
        r.m[0][2] = z.x; r.m[1][2] = z.y; r.m[2][2] = z.z;
        r.m[3][0] = -x.dot(eye);
        r.m[3][1] = -y.dot(eye);
        r.m[3][2] = -z.dot(eye);
        r.m[0][3] = 0.0f; r.m[1][3] = 0.0f; r.m[2][3] = 0.0f; r.m[3][3] = 1.0f;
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
        r.m[2][3] = -1.0f;
        r.m[3][2] = 2.0f * far * near * nf;
        r.m[3][3] = 0.0f;  // w = -z (perspective divide)
        return r;
    }

    // Right-handed orthographic projection matrix. Maps the box
    // [left,right] x [bottom,top] x [-near,-far] in view space to
    // clip space [-1,1]^3 (no perspective divide). Used by the 2D
    // rendering pipeline (18m).
    static Mat4 ortho(float left, float right, float bottom, float top,
                      float near, float far) {
        // Column-major storage with column-vector convention: the
        // translation terms live in column 3 (m[3][0..2]), matching
        // translation()/perspective() above.
        Mat4 r;
        r.m[0][0] = 2.0f / (right - left);
        r.m[3][0] = -(right + left) / (right - left);
        r.m[1][1] = 2.0f / (top - bottom);
        r.m[3][1] = -(top + bottom) / (top - bottom);
        r.m[2][2] = -2.0f / (far - near);
        r.m[3][2] = -(far + near) / (far - near);
        r.m[3][3] = 1.0f;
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

    // ---- Transpose ----
    Mat4 transpose() const {
        Mat4 r;
        for (int c = 0; c < 4; ++c)
            for (int r_ = 0; r_ < 4; ++r_)
                r.m[c][r_] = m[r_][c];
        return r;
    }

    // ---- Determinant ----
    float determinant() const {
        float a = m[0][0], b = m[0][1], c = m[0][2], d = m[0][3];
        float e = m[1][0], f = m[1][1], g = m[1][2], h = m[1][3];
        float i = m[2][0], j = m[2][1], k = m[2][2], l = m[2][3];
        float m_ = m[3][0], n = m[3][1], o = m[3][2], p = m[3][3];

        return a * (f * (k * p - l * o) - g * (j * p - l * n) + h * (j * o - k * n))
             - b * (e * (k * p - l * o) - g * (i * p - l * m_) + h * (i * o - k * m_))
             + c * (e * (j * p - l * n) - f * (i * p - l * m_) + h * (i * n - j * m_))
             - d * (e * (j * o - k * n) - f * (i * o - k * m_) + g * (i * n - j * m_));
    }

    // ---- Inverse ----
    // Returns the identity matrix if the matrix is singular.
    // Internally works in row-major for clarity; result stored column-major.
    // Column-major storage: element (row r, col c) = m[c][r].
    Mat4 inverse() const {
        // Copy to row-major: rmat[row][col] = m[col][row]
        float rmat[4][4];
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                rmat[r][c] = m[c][r];

        // Gauss-Jordan elimination on [rmat | I].
        float aug[4][8];
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c)
                aug[r][c] = rmat[r][c];
            for (int c = 0; c < 4; ++c)
                aug[r][c + 4] = (r == c) ? 1.0f : 0.0f;
        }

        for (int col = 0; col < 4; ++col) {
            // Pivot: find max absolute value in this column.
            int pivot = col;
            float maxVal = std::abs(aug[col][col]);
            for (int r = col + 1; r < 4; ++r) {
                float v = std::abs(aug[r][col]);
                if (v > maxVal) { maxVal = v; pivot = r; }
            }
            if (maxVal < 1e-12f) return Mat4();

            if (pivot != col) {
                for (int c = 0; c < 8; ++c) {
                    float tmp = aug[col][c];
                    aug[col][c] = aug[pivot][c];
                    aug[pivot][c] = tmp;
                }
            }

            float pv = aug[col][col];
            for (int c = 0; c < 8; ++c) aug[col][c] /= pv;

            for (int r = 0; r < 4; ++r) {
                if (r == col) continue;
                float factor = aug[r][col];
                if (factor == 0.0f) continue;
                for (int c = 0; c < 8; ++c)
                    aug[r][c] -= factor * aug[col][c];
            }
        }

        // Extract inverse (columns 4-7) and store column-major.
        Mat4 r;
        for (int r_ = 0; r_ < 4; ++r_)
            for (int c = 0; c < 4; ++c)
                r.m[c][r_] = aug[r_][c + 4];
        return r;
    }

    // ---- Decompose: extract translation, rotation, scale ----
    // Assumes no shear. Returns translation as the (3,0-2) elements,
    // scale as the lengths of the basis vectors, and rotation as a
    // quaternion derived from the rotation part of the matrix.
    Vec3 getTranslation() const {
        return Vec3(m[3][0], m[3][1], m[3][2]);
    }

    Vec3 getScale() const {
        // R*S scales the columns of R, so scale = column lengths of
        // the upper-left 3x3. In column-major (m[col][row]), column c
        // has elements m[c][0], m[c][1], m[c][2].
        return Vec3(
            std::sqrt(m[0][0] * m[0][0] + m[0][1] * m[0][1] + m[0][2] * m[0][2]),
            std::sqrt(m[1][0] * m[1][0] + m[1][1] * m[1][1] + m[1][2] * m[1][2]),
            std::sqrt(m[2][0] * m[2][0] + m[2][1] * m[2][1] + m[2][2] * m[2][2]));
    }

    // Rotation extracted as a quaternion. Definition follows the Quat
    // definition below (forward-declared because Quat is incomplete here).
    Quat getRotation() const;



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

    // ---- Comparison ----
    bool operator==(const Quat& o) const {
        return x == o.x && y == o.y && z == o.z && w == o.w;
    }
    bool operator!=(const Quat& o) const { return !(*this == o); }

    // ---- Dot product ----
    float dot(const Quat& o) const {
        return x * o.x + y * o.y + z * o.z + w * o.w;
    }

    // ---- Angle between two quaternions (radians) ----
    // Returns the absolute rotation angle between two orientations.
    float angleBetween(const Quat& o) const {
        // For quaternions, the angle between them is 2*acos(|dot|).
        float d = std::abs(dot(o));
        d = d < 1.0f ? d : 1.0f;
        return 2.0f * std::acos(d);
    }

    // ---- Spherical linear interpolation ----
    // Produces a normalized quaternion on the shortest arc from *this to o.
    static Quat slerp(const Quat& a, const Quat& b, float t) {
        float cosHalfTheta = a.dot(b);
        Quat b2 = b;
        // Take the short path: if dot < 0, negate one quaternion.
        if (cosHalfTheta < 0.0f) {
            b2 = Quat(-b.x, -b.y, -b.z, -b.w);
            cosHalfTheta = -cosHalfTheta;
        }
        if (cosHalfTheta >= 1.0f) return a;  // Already aligned

        float sinHalfTheta = std::sqrt(1.0f - cosHalfTheta * cosHalfTheta);
        if (sinHalfTheta < 1e-6f) {
            // Nearly identical — linear interp is fine.
            return Quat(
                a.x + (b2.x - a.x) * t,
                a.y + (b2.y - a.y) * t,
                a.z + (b2.z - a.z) * t,
                a.w + (b2.w - a.w) * t).normalized();
        }

        float halfTheta = std::atan2(sinHalfTheta, cosHalfTheta);
        float ratioA = std::sin((1.0f - t) * halfTheta) / sinHalfTheta;
        float ratioB = std::sin(t * halfTheta) / sinHalfTheta;

        return Quat(
            a.x * ratioA + b2.x * ratioB,
            a.y * ratioA + b2.y * ratioB,
            a.z * ratioA + b2.z * ratioB,
            a.w * ratioA + b2.w * ratioB);
    }

    // ---- Extract axis-angle ----
    // Returns (axis, angleRad). If the quaternion is identity or
    // degenerate, returns (Vec3(1,0,0), 0.0f).
    void toAxisAngle(Vec3& outAxis, float& outAngleRad) const {
        float sinHalf = std::sqrt(x * x + y * y + z * z);
        if (sinHalf < 1e-8f) {
            outAxis = Vec3(1.0f, 0.0f, 0.0f);
            outAngleRad = 0.0f;
        } else {
            outAxis = Vec3(x, y, z) / sinHalf;
            outAngleRad = 2.0f * std::atan2(sinHalf, w);
        }
    }

    // ---- Build a rotation that "looks at" a target ----
    // Returns a quaternion that rotates +Z to point from `from` toward
    // `target`, with the given up direction as the reference up.
    static Quat lookAt(const Vec3& from, const Vec3& target, const Vec3& up) {
        Vec3 dir = (target - from).normalized();
        Vec3 right = up.cross(dir).normalized();
        Vec3 realUp = dir.cross(right);

        // Build rotation matrix from the orthonormal basis. The columns
        // represent the local axes in world space:
        //   column 0 = right, column 1 = realUp, column 2 = dir
        // The +Z axis of the rotation points toward the target.
        float m00 = right.x, m01 = realUp.x, m02 = dir.x;
        float m10 = right.y, m11 = realUp.y, m12 = dir.y;
        float m20 = right.z, m21 = realUp.z, m22 = dir.z;

        float trace = m00 + m11 + m22;
        Quat q;
        if (trace > 0.0f) {
            float s = 0.5f / std::sqrt(trace + 1.0f);
            q = Quat(
                (m21 - m12) * s,
                (m02 - m20) * s,
                (m10 - m01) * s,
                0.25f / s);
        } else if (m00 > m11 && m00 > m22) {
            float s = 2.0f * std::sqrt(1.0f + m00 - m11 - m22);
            q = Quat(
                0.25f * s,
                (m01 + m10) / s,
                (m02 + m20) / s,
                (m21 - m12) / s);
        } else if (m11 > m22) {
            float s = 2.0f * std::sqrt(1.0f + m11 - m00 - m22);
            q = Quat(
                (m01 + m10) / s,
                0.25f * s,
                (m12 + m21) / s,
                (m02 - m20) / s);
        } else {
            float s = 2.0f * std::sqrt(1.0f + m22 - m00 - m11);
            q = Quat(
                (m02 + m20) / s,
                (m12 + m21) / s,
                0.25f * s,
                (m01 - m10) / s);
        }
        return q.normalized();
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

// Decompose: extract rotation from a Mat4 as a Quat.
// Must be defined after Quat is complete.
inline Quat Mat4::getRotation() const {
    Vec3 s = getScale();
    float sx = s.x > 1e-12f ? 1.0f / s.x : 0.0f;
    float sy = s.y > 1e-12f ? 1.0f / s.y : 0.0f;
    float sz = s.z > 1e-12f ? 1.0f / s.z : 0.0f;

    // Read the rotation submatrix in row-major interpretation. In
    // column-major storage, R[row][col] = m[col][row], so:
    //   r00 = m[0][0], r01 = m[1][0], r02 = m[2][0]  (row 0)
    //   r10 = m[0][1], r11 = m[1][1], r12 = m[2][1]  (row 1)
    //   r20 = m[0][2], r21 = m[1][2], r22 = m[2][2]  (row 2)
    // Each element is divided by its column's scale (R*S scales columns).
    float r00 = m[0][0] * sx, r01 = m[1][0] * sy, r02 = m[2][0] * sz;
    float r10 = m[0][1] * sx, r11 = m[1][1] * sy, r12 = m[2][1] * sz;
    float r20 = m[0][2] * sx, r21 = m[1][2] * sy, r22 = m[2][2] * sz;

    float trace = r00 + r11 + r22;
    Quat q;
    if (trace > 0.0f) {
        float s2 = 0.5f / std::sqrt(trace + 1.0f);
        q = Quat(
            (r21 - r12) * s2,
            (r02 - r20) * s2,
            (r10 - r01) * s2,
            0.25f / s2);
    } else if (r00 > r11 && r00 > r22) {
        float s2 = 2.0f * std::sqrt(1.0f + r00 - r11 - r22);
        q = Quat(
            0.25f * s2,
            (r01 + r10) / s2,
            (r02 + r20) / s2,
            (r21 - r12) / s2);
    } else if (r11 > r22) {
        float s2 = 2.0f * std::sqrt(1.0f + r11 - r00 - r22);
        q = Quat(
            (r01 + r10) / s2,
            0.25f * s2,
            (r12 + r21) / s2,
            (r02 - r20) / s2);
    } else {
        float s2 = 2.0f * std::sqrt(1.0f + r22 - r00 - r11);
        q = Quat(
            (r02 + r20) / s2,
            (r12 + r21) / s2,
            0.25f * s2,
            (r01 - r10) / s2);
    }
    return q.normalized();
}

// ---------------------------------------------------------------------------
// Scalar math helpers (Step 18f foundation — material node math).
// ---------------------------------------------------------------------------

inline float clamp(float v, float minVal, float maxVal) {
    return v < minVal ? minVal : (v > maxVal ? maxVal : v);
}

inline float lerp(float a, float b, float t) {
    return a + (b - a) * t;
}

// Alias of lerp (matches shader terminology).
inline float mix(float a, float b, float t) {
    return lerp(a, b, t);
}

inline float smoothstep(float edge0, float edge1, float x) {
    if (edge0 == edge1)
        return x < edge0 ? 0.0f : 1.0f;
    float t = clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float step(float edge, float x) {
    return x < edge ? 0.0f : 1.0f;
}

inline float sign(float x) {
    return (x > 0.0f) ? 1.0f : ((x < 0.0f) ? -1.0f : 0.0f);
}

// Vector variants (component-wise).

inline Vec2 clamp(const Vec2& v, const Vec2& minVal, const Vec2& maxVal) {
    return Vec2(clamp(v.x, minVal.x, maxVal.x),
                clamp(v.y, minVal.y, maxVal.y));
}

inline Vec2 lerp(const Vec2& a, const Vec2& b, float t) {
    return Vec2(lerp(a.x, b.x, t), lerp(a.y, b.y, t));
}

inline Vec2 mix(const Vec2& a, const Vec2& b, float t) {
    return lerp(a, b, t);
}

inline Vec3 clamp(const Vec3& v, const Vec3& minVal, const Vec3& maxVal) {
    return Vec3(clamp(v.x, minVal.x, maxVal.x),
                clamp(v.y, minVal.y, maxVal.y),
                clamp(v.z, minVal.z, maxVal.z));
}

inline Vec3 lerp(const Vec3& a, const Vec3& b, float t) {
    return Vec3(lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t));
}

inline Vec3 mix(const Vec3& a, const Vec3& b, float t) {
    return lerp(a, b, t);
}

inline Vec4 clamp(const Vec4& v, const Vec4& minVal, const Vec4& maxVal) {
    return Vec4(clamp(v.x, minVal.x, maxVal.x),
                clamp(v.y, minVal.y, maxVal.y),
                clamp(v.z, minVal.z, maxVal.z),
                clamp(v.w, minVal.w, maxVal.w));
}

inline Vec4 lerp(const Vec4& a, const Vec4& b, float t) {
    return Vec4(lerp(a.x, b.x, t), lerp(a.y, b.y, t),
                lerp(a.z, b.z, t), lerp(a.w, b.w, t));
}

inline Vec4 mix(const Vec4& a, const Vec4& b, float t) {
    return lerp(a, b, t);
}


// ---- 2D vector helpers (free functions) ----
inline float cross2(const Vec2& a, const Vec2& b) {
    return a.x * b.y - a.y * b.x;
}
inline Vec2 perp(const Vec2& v) {
    return Vec2(-v.y, v.x);  // left perpendicular
}
inline Vec2 rotate2(const Vec2& v, float angle) {
    float c = std::cos(angle);
    float s = std::sin(angle);
    return Vec2(v.x * c - v.y * s, v.x * s + v.y * c);
}

} // namespace fm
