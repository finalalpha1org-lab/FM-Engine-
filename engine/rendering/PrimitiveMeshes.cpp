// FM Engine — built-in primitive meshes (see PrimitiveMeshes.h).
#include "PrimitiveMeshes.h"
#include "ProceduralMesh.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

namespace fm {
namespace {

struct Tri {
    Vec3 p[3];
};

// Mesh -> triangle soup.
std::vector<Tri> toTris(const Mesh& m) {
    std::vector<Tri> out;
    for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3) {
        Tri t;
        bool ok = true;
        for (int k = 0; k < 3; ++k) {
            std::uint32_t idx = m.indices[i + k];
            if (idx >= m.positions.size()) { ok = false; break; }
            t.p[k] = m.positions[idx];
        }
        if (ok) out.push_back(t);
    }
    return out;
}

Vec3 faceNormal(const Tri& t) { return (t.p[1] - t.p[0]).cross(t.p[2] - t.p[0]); }

// Fits the soup into [-0.5, 0.5]^3 by a uniform scale about the bounds
// centre (keeps proportions, e.g. the torus stays flat).
void normalizeUniform(std::vector<Tri>& tris) {
    Vec3 mn(1e30f, 1e30f, 1e30f), mx(-1e30f, -1e30f, -1e30f);
    for (const Tri& t : tris)
        for (const Vec3& p : t.p) {
            mn = Vec3(std::min(mn.x, p.x), std::min(mn.y, p.y), std::min(mn.z, p.z));
            mx = Vec3(std::max(mx.x, p.x), std::max(mx.y, p.y), std::max(mx.z, p.z));
        }
    Vec3 c = (mn + mx) * 0.5f;
    float ext = std::max({mx.x - mn.x, mx.y - mn.y, mx.z - mn.z});
    float s = ext > 1e-6f ? 1.0f / ext : 1.0f;
    for (Tri& t : tris)
        for (Vec3& p : t.p) p = (p - c) * s;
}

// Per-axis fit (box / cylinder / sphere fill the unit cube exactly).
void normalizePerAxis(std::vector<Tri>& tris) {
    Vec3 mn(1e30f, 1e30f, 1e30f), mx(-1e30f, -1e30f, -1e30f);
    for (const Tri& t : tris)
        for (const Vec3& p : t.p) {
            mn = Vec3(std::min(mn.x, p.x), std::min(mn.y, p.y), std::min(mn.z, p.z));
            mx = Vec3(std::max(mx.x, p.x), std::max(mx.y, p.y), std::max(mx.z, p.z));
        }
    Vec3 c = (mn + mx) * 0.5f;
    auto inv = [](float e) { return e > 1e-6f ? 1.0f / e : 1.0f; };
    Vec3 s(inv(mx.x - mn.x), inv(mx.y - mn.y), inv(mx.z - mn.z));
    for (Tri& t : tris)
        for (Vec3& p : t.p) {
            Vec3 d = p - c;
            p = Vec3(d.x * s.x, d.y * s.y, d.z * s.z);
        }
}

// Orients every triangle so its normal agrees with `outward(centroid)`.
template <class Fn>
void fixWinding(std::vector<Tri>& tris, Fn outward) {
    for (Tri& t : tris) {
        Vec3 centroid = (t.p[0] + t.p[1] + t.p[2]) * (1.0f / 3.0f);
        if (faceNormal(t).dot(outward(centroid)) < 0.0f) std::swap(t.p[1], t.p[2]);
    }
}

// Drops zero-area triangles (generators emit some at poles / cap centres).
void dropDegenerate(std::vector<Tri>& tris) {
    tris.erase(std::remove_if(tris.begin(), tris.end(),
                              [](const Tri& t) { return faceNormal(t).length() < 1e-9f; }),
               tris.end());
}

// Angle-threshold smoothing: each corner's normal averages (area-weighted)
// the face normals around the same position that lie within `angleDeg`
// of its own face.
PrimitiveMeshData finish(const std::string& name, const std::vector<Tri>& tris, float angleDeg) {
    PrimitiveMeshData out;
    out.name = name;
    const float cosT = std::cos(angleDeg * 3.14159265f / 180.0f);
    auto key = [](const Vec3& p) {
        auto q = [](float v) { return static_cast<long>(std::lround(v * 100000.0f)); };
        return std::make_tuple(q(p.x), q(p.y), q(p.z));
    };
    std::map<std::tuple<long, long, long>, std::vector<std::size_t>> around;
    std::vector<Vec3> fn(tris.size());
    for (std::size_t i = 0; i < tris.size(); ++i) {
        fn[i] = faceNormal(tris[i]);  // length = 2 * area (weight)
        for (const Vec3& p : tris[i].p) around[key(p)].push_back(i);
    }
    Vec3 mn(1e30f, 1e30f, 1e30f), mx(-1e30f, -1e30f, -1e30f);
    for (std::size_t i = 0; i < tris.size(); ++i) {
        Vec3 own = fn[i].normalized();
        for (int k = 0; k < 3; ++k) {
            const Vec3& p = tris[i].p[k];
            Vec3 n(0.0f, 0.0f, 0.0f);
            auto& list = around[key(p)];
            std::vector<std::size_t> uniq(list.begin(), list.end());
            std::sort(uniq.begin(), uniq.end());
            uniq.erase(std::unique(uniq.begin(), uniq.end()), uniq.end());
            for (std::size_t j : uniq)
                if (fn[j].normalized().dot(own) >= cosT) n += fn[j];
            n = n.length() > 1e-12f ? n.normalized() : own;
            out.vertices.insert(out.vertices.end(), {p.x, p.y, p.z, n.x, n.y, n.z});
            out.indices.push_back(static_cast<std::uint32_t>(out.indices.size()));
            mn = Vec3(std::min(mn.x, p.x), std::min(mn.y, p.y), std::min(mn.z, p.z));
            mx = Vec3(std::max(mx.x, p.x), std::max(mx.y, p.y), std::max(mx.z, p.z));
        }
    }
    out.boundsMin = mn;
    out.boundsMax = mx;
    return out;
}

} // namespace

const std::vector<std::string>& primitiveMeshNames() {
    static const std::vector<std::string> names = {
        "box", "sphere", "cylinder", "plane", "torus", "quad",
        "quadsphere", "cone", "pyramid", "capsule",
        "triangle", "circle", "polygon", "star", "diamond"
    };
    return names;
}

int primitiveMeshIndex(const std::string& name) {
    const auto& n = primitiveMeshNames();
    for (std::size_t i = 0; i < n.size(); ++i)
        if (n[i] == name) return static_cast<int>(i);
    return -1;
}

std::vector<PrimitiveMeshData> buildPrimitiveMeshes() {
    ProceduralMeshConfig cfg;
    cfg.smoothNormals = false;  // normals are rebuilt below
    ProceduralMesh gen(cfg);
    std::vector<PrimitiveMeshData> out;
    PrimitiveMeshData quad;
    const Vec3 origin(0.0f, 0.0f, 0.0f);
    auto convex = [&](const Vec3& c) { return c - origin; };

    {   // box
        auto t = toTris(gen.generateBox(Vec3(1.0f, 1.0f, 1.0f)));
        dropDegenerate(t);
        normalizePerAxis(t);
        fixWinding(t, convex);
        out.push_back(finish("box", t, 30.0f));
    }
    {   // sphere
        auto t = toTris(gen.generateSphere(0.5f, 24, 32));
        dropDegenerate(t);
        normalizePerAxis(t);
        fixWinding(t, convex);
        out.push_back(finish("sphere", t, 80.0f));
    }
    {   // cylinder
        auto t = toTris(gen.generateCylinder(0.5f, 0.5f, 1.0f, 32));
        dropDegenerate(t);
        normalizePerAxis(t);
        fixWinding(t, convex);
        out.push_back(finish("cylinder", t, 40.0f));
    }
    {   // plane: 1x1 in XZ facing +Y
        auto t = toTris(gen.generateGrid(1.0f, 1.0f, 1, 1));
        dropDegenerate(t);
        Vec3 mn(1e30f, 1e30f, 1e30f), mx(-1e30f, -1e30f, -1e30f);
        for (const Tri& tr : t)
            for (const Vec3& p : tr.p) {
                mn = Vec3(std::min(mn.x, p.x), std::min(mn.y, p.y), std::min(mn.z, p.z));
                mx = Vec3(std::max(mx.x, p.x), std::max(mx.y, p.y), std::max(mx.z, p.z));
            }
        // Generators differ in which plane a grid lies in; map the two
        // widest axes to X and Z.
        Vec3 ext = mx - mn;
        int thin = (ext.x <= ext.y && ext.x <= ext.z) ? 0 : (ext.y <= ext.z ? 1 : 2);
        Vec3 c = (mn + mx) * 0.5f;
        for (Tri& tr : t)
            for (Vec3& p : tr.p) {
                Vec3 d = p - c;
                float a = thin == 0 ? d.y : d.x, b = thin == 2 ? d.y : d.z;
                float ea = thin == 0 ? ext.y : ext.x, eb = thin == 2 ? ext.y : ext.z;
                p = Vec3(ea > 1e-6f ? a / ea : 0.0f, 0.0f, eb > 1e-6f ? b / eb : 0.0f);
            }
        fixWinding(t, [](const Vec3&) { return Vec3(0.0f, 1.0f, 0.0f); });
        out.push_back(finish("plane", t, 10.0f));
        // quad: the same 1x1 plane standing in XY, facing +Z (2D sprites).
        std::vector<Tri> q = t;
        for (Tri& tr : q)
            for (Vec3& p : tr.p) p = Vec3(p.x, -p.z, 0.0f);
        fixWinding(q, [](const Vec3&) { return Vec3(0.0f, 0.0f, 1.0f); });
        quad = finish("quad", q, 10.0f);
    }
    {   // torus (ring in XZ)
        auto t = toTris(gen.generateTorus(0.35f, 0.15f, 32, 16));
        dropDegenerate(t);
        normalizeUniform(t);
        // Outward = away from the tube's centre circle.
        Vec3 mn(1e30f, 1e30f, 1e30f), mx(-1e30f, -1e30f, -1e30f);
        for (const Tri& tr : t)
            for (const Vec3& p : tr.p) {
                mn = Vec3(std::min(mn.x, p.x), std::min(mn.y, p.y), std::min(mn.z, p.z));
                mx = Vec3(std::max(mx.x, p.x), std::max(mx.y, p.y), std::max(mx.z, p.z));
            }
        Vec3 ext = mx - mn;
        int axis = (ext.x <= ext.y && ext.x <= ext.z) ? 0 : (ext.y <= ext.z ? 1 : 2);
        float tubeR = (axis == 0 ? ext.x : axis == 1 ? ext.y : ext.z) * 0.5f;
        float ringR = 0.5f - tubeR;
        // Rotate so the ring lies in XZ (Godot TorusMesh orientation).
        if (axis != 1) {
            for (Tri& tr : t)
                for (Vec3& p : tr.p) p = axis == 0 ? Vec3(p.y, p.x, p.z) : Vec3(p.x, p.z, p.y);
        }
        fixWinding(t, [&](const Vec3& q) {
            Vec3 radial(q.x, 0.0f, q.z);
            float r = radial.length();
            Vec3 centre = r > 1e-6f ? radial * (ringR / r) : Vec3(0.0f, 0.0f, 0.0f);
            return q - centre;
        });
        out.push_back(finish("torus", t, 80.0f));
    }
    out.push_back(quad);

    const float pi = 3.14159265359f;
    auto pushXYFan = [](std::vector<Tri>& tris, const std::vector<Vec3>& ring) {
        const Vec3 center(0.0f, 0.0f, 0.0f);
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const Vec3& a = ring[i];
            const Vec3& b = ring[(i + 1) % ring.size()];
            tris.push_back({{center, a, b}});
        }
    };

    {   // 6: quadsphere (subdivided cube projected onto sphere)
        std::vector<Tri> t;
        const int seg = 10;
        auto facePt = [&](int face, float u, float v) {
            float a = u * 2.0f - 1.0f;
            float b = v * 2.0f - 1.0f;
            Vec3 p;
            switch (face) {
                case 0: p = Vec3( a,  b,  1.0f); break;
                case 1: p = Vec3(-a,  b, -1.0f); break;
                case 2: p = Vec3( 1.0f,  b, -a); break;
                case 3: p = Vec3(-1.0f,  b,  a); break;
                case 4: p = Vec3( a,  1.0f, -b); break;
                default: p = Vec3( a, -1.0f,  b); break;
            }
            return p.normalized() * 0.5f;
        };
        for (int f = 0; f < 6; ++f) {
            for (int y = 0; y < seg; ++y) {
                for (int x = 0; x < seg; ++x) {
                    float u0 = float(x) / seg, u1 = float(x + 1) / seg;
                    float v0 = float(y) / seg, v1 = float(y + 1) / seg;
                    Vec3 p00 = facePt(f, u0, v0), p10 = facePt(f, u1, v0);
                    Vec3 p11 = facePt(f, u1, v1), p01 = facePt(f, u0, v1);
                    t.push_back({{p00, p10, p11}});
                    t.push_back({{p00, p11, p01}});
                }
            }
        }
        fixWinding(t, convex);
        out.push_back(finish("quadsphere", t, 85.0f));
    }
    {   // 7: cone (radius 0.5, height 1.0)
        std::vector<Tri> t;
        const int seg = 32;
        const Vec3 apex(0.0f, 0.5f, 0.0f), baseC(0.0f, -0.5f, 0.0f);
        for (int i = 0; i < seg; ++i) {
            float a0 = (float(i) / seg) * 2.0f * pi;
            float a1 = (float(i + 1) / seg) * 2.0f * pi;
            Vec3 p0(std::cos(a0) * 0.5f, -0.5f, std::sin(a0) * 0.5f);
            Vec3 p1(std::cos(a1) * 0.5f, -0.5f, std::sin(a1) * 0.5f);
            t.push_back({{p0, apex, p1}});
            t.push_back({{baseC, p0, p1}});
        }
        fixWinding(t, convex);
        out.push_back(finish("cone", t, 45.0f));
    }
    {   // 8: pyramid (4-sided square base, flat shaded)
        std::vector<Tri> t;
        const Vec3 apex(0.0f, 0.5f, 0.0f);
        const Vec3 b0(-0.5f, -0.5f,  0.5f);
        const Vec3 b1( 0.5f, -0.5f,  0.5f);
        const Vec3 b2( 0.5f, -0.5f, -0.5f);
        const Vec3 b3(-0.5f, -0.5f, -0.5f);
        t.push_back({{b0, b1, apex}});
        t.push_back({{b1, b2, apex}});
        t.push_back({{b2, b3, apex}});
        t.push_back({{b3, b0, apex}});
        t.push_back({{b0, b2, b1}});
        t.push_back({{b0, b3, b2}});
        fixWinding(t, convex);
        out.push_back(finish("pyramid", t, 20.0f));
    }
    {   // 9: capsule (height 1.0, radius 0.32)
        std::vector<Tri> t;
        const float r = 0.32f, halfCyl = 0.18f;
        const int slices = 28, stacks = 8;
        auto sphPt = [&](float phi, float theta, float yOff) {
            return Vec3(r * std::sin(phi) * std::cos(theta), yOff + r * std::cos(phi), r * std::sin(phi) * std::sin(theta));
        };
        // Top hemisphere
        for (int s = 0; s < stacks; ++s) {
            float p0 = (float(s) / stacks) * (pi * 0.5f);
            float p1 = (float(s + 1) / stacks) * (pi * 0.5f);
            for (int i = 0; i < slices; ++i) {
                float a0 = (float(i) / slices) * 2.0f * pi;
                float a1 = (float(i + 1) / slices) * 2.0f * pi;
                t.push_back({{sphPt(p0, a0, halfCyl), sphPt(p1, a1, halfCyl), sphPt(p1, a0, halfCyl)}});
                t.push_back({{sphPt(p0, a0, halfCyl), sphPt(p0, a1, halfCyl), sphPt(p1, a1, halfCyl)}});
            }
        }
        // Cylinder barrel
        for (int i = 0; i < slices; ++i) {
            float a0 = (float(i) / slices) * 2.0f * pi;
            float a1 = (float(i + 1) / slices) * 2.0f * pi;
            Vec3 t0(r * std::cos(a0),  halfCyl, r * std::sin(a0));
            Vec3 t1(r * std::cos(a1),  halfCyl, r * std::sin(a1));
            Vec3 b0(r * std::cos(a0), -halfCyl, r * std::sin(a0));
            Vec3 b1(r * std::cos(a1), -halfCyl, r * std::sin(a1));
            t.push_back({{t0, t1, b1}});
            t.push_back({{t0, b1, b0}});
        }
        // Bottom hemisphere
        for (int s = 0; s < stacks; ++s) {
            float p0 = pi * 0.5f + (float(s) / stacks) * (pi * 0.5f);
            float p1 = pi * 0.5f + (float(s + 1) / stacks) * (pi * 0.5f);
            for (int i = 0; i < slices; ++i) {
                float a0 = (float(i) / slices) * 2.0f * pi;
                float a1 = (float(i + 1) / slices) * 2.0f * pi;
                t.push_back({{sphPt(p0, a0, -halfCyl), sphPt(p1, a1, -halfCyl), sphPt(p1, a0, -halfCyl)}});
                t.push_back({{sphPt(p0, a0, -halfCyl), sphPt(p0, a1, -halfCyl), sphPt(p1, a1, -halfCyl)}});
            }
        }
        dropDegenerate(t);
        fixWinding(t, convex);
        out.push_back(finish("capsule", t, 80.0f));
    }
    auto plusZ = [](const Vec3&) { return Vec3(0.0f, 0.0f, 1.0f); };
    {   // 10: triangle (2D XY)
        std::vector<Tri> t;
        t.push_back({{Vec3(-0.5f, -0.433f, 0.0f), Vec3(0.5f, -0.433f, 0.0f), Vec3(0.0f, 0.5f, 0.0f)}});
        fixWinding(t, plusZ);
        out.push_back(finish("triangle", t, 10.0f));
    }
    {   // 11: circle (2D XY)
        std::vector<Tri> t;
        std::vector<Vec3> ring;
        for (int i = 0; i < 32; ++i) {
            float a = (float(i) / 32) * 2.0f * pi;
            ring.emplace_back(std::cos(a) * 0.5f, std::sin(a) * 0.5f, 0.0f);
        }
        pushXYFan(t, ring);
        fixWinding(t, plusZ);
        out.push_back(finish("circle", t, 10.0f));
    }
    {   // 12: polygon (hexagon 2D XY)
        std::vector<Tri> t;
        std::vector<Vec3> ring;
        for (int i = 0; i < 6; ++i) {
            float a = (float(i) / 6) * 2.0f * pi - pi * 0.5f;
            ring.emplace_back(std::cos(a) * 0.5f, std::sin(a) * 0.5f, 0.0f);
        }
        pushXYFan(t, ring);
        fixWinding(t, plusZ);
        out.push_back(finish("polygon", t, 10.0f));
    }
    {   // 13: star (5-point 2D XY)
        std::vector<Tri> t;
        std::vector<Vec3> ring;
        for (int i = 0; i < 10; ++i) {
            float a = (float(i) / 10) * 2.0f * pi + pi * 0.5f;
            float rad = (i % 2 == 0) ? 0.5f : 0.22f;
            ring.emplace_back(std::cos(a) * rad, std::sin(a) * rad, 0.0f);
        }
        pushXYFan(t, ring);
        fixWinding(t, plusZ);
        out.push_back(finish("star", t, 10.0f));
    }
    {   // 14: diamond (2D XY)
        std::vector<Tri> t;
        std::vector<Vec3> ring = {
            Vec3(0.0f, 0.5f, 0.0f),
            Vec3(-0.42f, 0.0f, 0.0f),
            Vec3(0.0f, -0.5f, 0.0f),
            Vec3(0.42f, 0.0f, 0.0f),
        };
        pushXYFan(t, ring);
        fixWinding(t, plusZ);
        out.push_back(finish("diamond", t, 10.0f));
    }
    return out;
}

} // namespace fm
