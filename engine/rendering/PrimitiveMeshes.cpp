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
    static const std::vector<std::string> names = {"box", "sphere", "cylinder", "plane", "torus", "quad"};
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
    return out;
}

} // namespace fm
