// ============================================================================
// FM Engine — Mesh Data Model + OBJ Loader (Step 26a)
// ----------------------------------------------------------------------------
// Core geometry data structures and a Wavefront .obj mesh loader.
//
//   Vertex  — a single vertex: position (Vec3), normal (Vec3), uv (Vec2).
//   Mesh    — a collection of vertices + index buffer, plus metadata
//             (name, source path, bounding box). A mesh can have multiple
//             sub-meshes in the future; for now it is a single draw call.
//
// The OBJ loader parses Wavefront .obj files:
//   v x y z          — vertex position
//   vt u v           — vertex texture coordinate (UV)
//   vn x y z         — vertex normal
//   f a b c [d ...]  — face (1-based indices; supports triangulation of
//                      n-gons by fan triangulation)
//
// Faces can reference v/vt/vn in three forms:
//   f v                 (position only)
//   f v/vt              (position + UV)
//   f v/vt/vn           (position + UV + normal)
//   f v//vn             (position + normal, no UV)
//
// The loader handles negative (relative) indices and duplicates vertices
// so each face's (v, vt, vn) triple becomes a unique vertex.
//
// Output is a Mesh ready to be uploaded to an RHIBuffer via the RHI.
// ============================================================================
#pragma once

#include "core/Math.h"
#include "platform/FileSystem.h"

#include <algorithm>
#include <cstdint>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// A single vertex with position, normal, and texture coordinate.
struct Vertex {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 normal{0.0f, 0.0f, 1.0f};
    Vec2 uv{0.0f, 0.0f};
};

// Metadata for a loaded mesh.
struct MeshInfo {
    std::string name;
    std::string sourcePath;       // file path the mesh was loaded from
    Vec3 boundsMin{0.0f, 0.0f, 0.0f};
    Vec3 boundsMax{0.0f, 0.0f, 0.0f};
    Vec3 boundsCenter{0.0f, 0.0f, 0.0f};
    float boundsRadius = 0.0f;    // max distance from center to any vertex

    void computeBounds(const std::vector<Vertex>& vertices) {
        if (vertices.empty()) return;
        boundsMin = vertices[0].position;
        boundsMax = vertices[0].position;
        for (const auto& v : vertices) {
            boundsMin = Vec3(std::min(boundsMin.x, v.position.x),
                             std::min(boundsMin.y, v.position.y),
                             std::min(boundsMin.z, v.position.z));
            boundsMax = Vec3(std::max(boundsMax.x, v.position.x),
                             std::max(boundsMax.y, v.position.y),
                             std::max(boundsMax.z, v.position.z));
        }
        boundsCenter = (boundsMin + boundsMax) * 0.5f;
        Vec3 extents = (boundsMax - boundsMin) * 0.5f;
        boundsRadius = std::max({extents.x, extents.y, extents.z});
    }
};

// A mesh: vertex data + index buffer + metadata.
struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    MeshInfo info;

    std::size_t vertexCount() const { return vertices.size(); }
    std::size_t indexCount() const { return indices.size(); }
    std::size_t triangleCount() const { return indices.size() / 3; }

    bool isValid() const {
        return !vertices.empty() && indices.size() >= 3 &&
               indices.size() % 3 == 0;
    }

    void computeBounds() {
        info.computeBounds(vertices);
    }

    void setName(const std::string& n) { info.name = n; }
    void setSourcePath(const std::string& p) { info.sourcePath = p; }
};

// ----------------------------------------------------------------------
// OBJ Loader
// ----------------------------------------------------------------------
// Parses a Wavefront .obj file from a string (or file) into a Mesh.
// Returns true on success, false on parse error or empty mesh.
// On failure, `out` is left in an invalid state.

namespace mesh {

// Computes smooth vertex normals by averaging face normals.
// Declared here so parseObj can call it before its definition.
void computeNormals(Mesh& mesh);

// Parses OBJ text. `out` is populated with vertices, indices, and bounds.
inline bool parseObj(const std::string& objText, Mesh& out) {
    // Clear the output.
    out = Mesh{};

    // Raw OBJ data: position, UV, normal arrays (1-based in OBJ).
    std::vector<Vec3> positions;
    std::vector<Vec2> uvs;
    std::vector<Vec3> normals;

    // Vertex cache: maps (posIndex, uvIndex, normalIndex) -> vertex index
    // in the output mesh. Avoids duplicating vertices shared by faces.
    struct VertexKey {
        int p = -1, uv = -1, n = -1;
        bool operator==(const VertexKey& o) const {
            return p == o.p && uv == o.uv && n == o.n;
        }
    };

    struct VertexKeyHash {
        std::size_t operator()(const VertexKey& k) const {
            // Simple hash combining the three indices.
            std::size_t h = std::hash<int>{}(k.p);
            h = h * 31 + std::hash<int>{}(k.uv);
            h = h * 31 + std::hash<int>{}(k.n);
            return h;
        }
    };

    std::unordered_map<VertexKey, std::uint32_t, VertexKeyHash> vertexCache;

    // Helper: resolve an OBJ index (1-based, can be negative = relative).
    auto resolveIndex = [](int idx, int count) -> int {
        if (idx > 0) return idx - 1;        // 1-based → 0-based
        if (idx < 0) return count + idx;    // negative = relative to end
        return -1;                          // 0 is invalid in OBJ
    };

    std::istringstream iss(objText);
    std::string line;

    while (std::getline(iss, line)) {
        // Trim leading whitespace.
        std::size_t start = line.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) continue;
        char type = line[start];

        if (type == 'v' && start + 1 < line.size() && line[start + 1] == ' ') {
            // Vertex position: v x y z
            std::istringstream ls(line.substr(start + 2));
            float x, y, z;
            if (ls >> x >> y >> z) {
                positions.push_back(Vec3(x, y, z));
            }
        } else if (type == 'v' && start + 1 < line.size() && line[start + 1] == 't') {
            // Vertex texture coordinate: vt u v
            std::istringstream ls(line.substr(start + 2));
            float u, v;
            if (ls >> u >> v) {
                uvs.push_back(Vec2(u, v));
            }
        } else if (type == 'v' && start + 1 < line.size() && line[start + 1] == 'n') {
            // Vertex normal: vn x y z
            std::istringstream ls(line.substr(start + 2));
            float x, y, z;
            if (ls >> x >> y >> z) {
                normals.push_back(Vec3(x, y, z));
            }
        } else if (type == 'f' && start + 1 < line.size() && line[start + 1] == ' ') {
            // Face: f a b c [d ...]
            // Each face vertex can be: v, v/vt, v/vt/vn, v//vn
            std::istringstream ls(line.substr(start + 2));
            std::string token;
            std::vector<int> facePos;
            std::vector<int> faceUv;
            std::vector<int> faceN;

            while (ls >> token) {
                int pIdx = -1, uvIdx = -1, nIdx = -1;

                // Parse "v/vt/vn", "v/vt", "v//vn", or "v".
                std::size_t slash1 = token.find('/');
                if (slash1 != std::string::npos) {
                    pIdx = std::stoi(token.substr(0, slash1));
                    std::size_t slash2 = token.find('/', slash1 + 1);
                    if (slash2 != std::string::npos) {
                        // v/vt/vn or v//vn (empty UV between slashes)
                        std::string uvPart = token.substr(slash1 + 1, slash2 - slash1 - 1);
                        if (!uvPart.empty()) {
                            uvIdx = std::stoi(uvPart);
                        }
                        nIdx = std::stoi(token.substr(slash2 + 1));
                    } else {
                        // v/vt
                        uvIdx = std::stoi(token.substr(slash1 + 1));
                    }
                } else {
                    // v
                    pIdx = std::stoi(token);
                }

                facePos.push_back(pIdx);
                faceUv.push_back(uvIdx);
                faceN.push_back(nIdx);
            }

            if (facePos.size() < 3) continue;

            // Fan triangulate: (0,1,2), (0,2,3), (0,3,4), ...
            for (std::size_t i = 1; i + 1 < facePos.size(); ++i) {
                int p0 = facePos[0], p1 = facePos[i], p2 = facePos[i + 1];
                int u0 = faceUv[0], u1 = faceUv[i], u2 = faceUv[i + 1];
                int n0 = faceN[0], n1 = faceN[i], n2 = faceN[i + 1];

                for (int corner : {0, 1, 2}) {
                    int pIdx = (corner == 0) ? p0 : (corner == 1) ? p1 : p2;
                    int uIdx = (corner == 0) ? u0 : (corner == 1) ? u1 : u2;
                    int nIdx = (corner == 0) ? n0 : (corner == 1) ? n1 : n2;

                    VertexKey key{pIdx, uIdx, nIdx};
                    auto it = vertexCache.find(key);
                    std::uint32_t vi;
                    if (it != vertexCache.end()) {
                        vi = it->second;
                    } else {
                        Vertex v;
                        int p = resolveIndex(pIdx, static_cast<int>(positions.size()));
                        if (p >= 0 && p < static_cast<int>(positions.size())) {
                            v.position = positions[p];
                        }
                        if (uIdx > 0) {
                            int u = resolveIndex(uIdx, static_cast<int>(uvs.size()));
                            if (u >= 0 && u < static_cast<int>(uvs.size())) {
                                v.uv = uvs[u];
                            }
                        }
                        if (nIdx > 0) {
                            int n = resolveIndex(nIdx, static_cast<int>(normals.size()));
                            if (n >= 0 && n < static_cast<int>(normals.size())) {
                                v.normal = normals[n];
                            }
                        }
                        // If no normals were specified, compute later.
                        vi = static_cast<std::uint32_t>(out.vertices.size());
                        out.vertices.push_back(v);
                        vertexCache[key] = vi;
                    }
                    out.indices.push_back(vi);
                }
            }
        }
        // Other line types (g, o, s, mtllib, usemtl, comment) are ignored.
    }

    if (out.vertices.empty() || out.indices.empty()) {
        return false;
    }

    // If any vertex has no normal (faces specified v or v/vt only),
    // compute face normals and assign to vertices.
    bool hasAllNormals = true;
    for (const auto& v : out.vertices) {
        if (v.normal.lengthSq() < 1e-12f) {
            hasAllNormals = false;
            break;
        }
    }
    if (!hasAllNormals) {
        computeNormals(out);
    }

    out.computeBounds();
    return out.isValid();
}

// Computes smooth vertex normals by averaging face normals.
inline void computeNormals(Mesh& mesh) {
    std::vector<Vec3> accumulated(mesh.vertices.size(), Vec3(0, 0, 0));

    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        std::uint32_t ia = mesh.indices[i];
        std::uint32_t ib = mesh.indices[i + 1];
        std::uint32_t ic = mesh.indices[i + 2];

        Vec3 a = mesh.vertices[ia].position;
        Vec3 b = mesh.vertices[ib].position;
        Vec3 c = mesh.vertices[ic].position;

        Vec3 edge1 = b - a;
        Vec3 edge2 = c - a;
        Vec3 faceNormal = edge1.cross(edge2);

        if (faceNormal.lengthSq() > 1e-12f) {
            faceNormal = faceNormal.normalized();
        }

        accumulated[ia] += faceNormal;
        accumulated[ib] += faceNormal;
        accumulated[ic] += faceNormal;
    }

    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        if (accumulated[i].lengthSq() > 1e-12f) {
            mesh.vertices[i].normal = accumulated[i].normalized();
        } else {
            mesh.vertices[i].normal = Vec3(0.0f, 0.0f, 1.0f);
        }
    }
}

// Loads an OBJ file from disk. Returns true on success.
inline bool loadObjFile(const std::string& path, Mesh& out) {
    std::string content = fm::FileSystem::readFile(path);
    if (content.empty()) return false;
    bool ok = parseObj(content, out);
    if (ok) {
        out.setSourcePath(path);
        // Derive name from filename stem.
        std::string stem = fm::FileSystem::getFileName(path);
        out.setName(stem);
    }
    return ok;
}

} // namespace mesh

} // namespace fm
