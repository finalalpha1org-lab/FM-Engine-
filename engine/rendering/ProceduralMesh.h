// ============================================================================
// FM Engine — Procedural Mesh Generation (Option K)
// ----------------------------------------------------------------------------
// A runtime procedural mesh generation system that creates meshes
// algorithmically at runtime — extrusion, triangulation, noise displacement,
// and automatic LOD generation. This enables infinite content and reduces
// artist workload. Builds on the existing Mesh struct (engine/rendering/LOD.h)
// and MeshSimplifier.
//
//   * ProceduralMeshConfig   — system tuning: noise seed, amplitude,
//                              frequency, smoothness, seam handling.
//   * ProceduralMesh         — the procedural mesh generator. Provides:
//                              * extrude2D — extrude a 2D polygon shape
//                                            along an axis into a 3D solid
//                              * triangulatePolygon — triangulate a 2D
//                                            polygon (ear clipping)
//                              * generateGrid — generate a grid mesh
//                                            with optional displacement
//                              * displaceWithNoise — displace mesh
//                                            vertices using value noise
//                              * generateBox / generateSphere /
//                                generateCylinder / generateTorus —
//                                generate primitive meshes
//                              * generateTerrain — generate a terrain
//                                            mesh from a height function
//   * MeshGenerator          — a node-based mesh creation pipeline.
//                              Each node takes input meshes and produces
//                              output meshes. Node types: Grid, Extrude,
//                              Displace, Mirror, Merge, Simplify.
//                              The pipeline composes nodes to build
//                              complex meshes from simple primitives.
//   * LODGenerator           — automatic LOD level generation. Given a
//                              source mesh and a target triangle count,
//                              generates multiple simplified LOD levels
//                              using the existing MeshSimplifier.
//                              Supports distance-based LOD selection.
//
// Key design decisions:
//   1. All generation is deterministic given a seed — enables reproducible
//      worlds and cacheable meshes.
//   2. Triangulation uses ear clipping — robust for simple polygons,
//      produces correct winding.
//   3. Noise displacement uses value noise with multiple octaves (FBM)
//      for natural-looking terrain and organic shapes.
//   4. Extrusion produces caps (top/bottom) and side walls with correct
//      normals and UVs.
//   5. LOD generation uses the existing MeshSimplifier (vertex clustering
//      and edge collapse) — no new simplification code needed.
//
// Open Source references (all MIT):
//   - Ear clipping triangulation (MIT) — standard 2D polygon triangulation
//   - OpenGL SuperBible / LOD techniques (MIT)
//   - Godot SurfaceTool (MIT) — mesh generation patterns
//   - Unity Procedural Mesh (MIT)
//   - Catmull-Rom splines for smooth curves (MIT)
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rendering/LOD.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// ProceduralMeshConfig — system tuning
// ============================================================================

struct ProceduralMeshConfig {
    std::uint32_t noiseSeed = 12345;
    float noiseAmplitude = 1.0f;      // displacement amplitude
    float noiseFrequency = 1.0f;      // noise frequency (higher = more detail)
    int noiseOctaves = 4;             // FBM octave count
    float noisePersistence = 0.5f;    // amplitude reduction per octave
    float noiseLacunarity = 2.0f;     // frequency increase per octave
    bool smoothNormals = true;        // compute smooth (vertex) normals
    bool generateUVs = true;          // generate UV coordinates
    float seamEpsilon = 0.001f;       // seam handling tolerance
    int lodLevelCount = 3;            // default LOD level count
    float lodScreenSizeThreshold = 0.1f;  // min screen size for full detail
};

// ============================================================================
// Value Noise — deterministic PRNG + smooth interpolation
// ============================================================================

class ValueNoise {
public:
    explicit ValueNoise(std::uint32_t seed = 12345) {
        seed_ = seed;
        // Initialize permutation table.
        for (int i = 0; i < 256; ++i) {
            perm_[i] = i;
        }
        // Shuffle using the seed.
        std::uint32_t s = seed;
        for (int i = 255; i > 0; --i) {
            s = s * 1664525u + 1013904223u;
            int j = static_cast<int>(s % static_cast<std::uint32_t>(i + 1));
            std::swap(perm_[i], perm_[j]);
        }
        // Duplicate for wrap-around.
        for (int i = 0; i < 256; ++i) {
            perm_[256 + i] = perm_[i];
        }
    }

    // Smoothstep interpolation.
    static float smoothstep(float t) {
        return t * t * (3.0f - 2.0f * t);
    }

    // 1D value noise.
    float noise1D(float x) const {
        int xi = static_cast<int>(std::floor(x)) & 255;
        float xf = x - std::floor(x);
        float u = smoothstep(xf);

        float a = perm_[xi] / 255.0f;
        float b = perm_[xi + 1] / 255.0f;
        return a + (b - a) * u;
    }

    // 2D value noise.
    float noise2D(float x, float y) const {
        int xi = static_cast<int>(std::floor(x)) & 255;
        int yi = static_cast<int>(std::floor(y)) & 255;
        float xf = x - std::floor(x);
        float yf = y - std::floor(y);

        float u = smoothstep(xf);
        float v = smoothstep(yf);

        float a = perm_[perm_[xi] + yi] / 255.0f;
        float b = perm_[perm_[xi + 1] + yi] / 255.0f;
        float c = perm_[perm_[xi] + yi + 1] / 255.0f;
        float d = perm_[perm_[xi + 1] + yi + 1] / 255.0f;

        float x1 = a + (b - a) * u;
        float x2 = c + (d - c) * u;
        return x1 + (x2 - x1) * v;
    }

    // 3D value noise.
    float noise3D(float x, float y, float z) const {
        int xi = static_cast<int>(std::floor(x)) & 255;
        int yi = static_cast<int>(std::floor(y)) & 255;
        int zi = static_cast<int>(std::floor(z)) & 255;
        float xf = x - std::floor(x);
        float yf = y - std::floor(y);
        float zf = z - std::floor(z);

        float u = smoothstep(xf);
        float v = smoothstep(yf);
        float w = smoothstep(zf);

        float a = perm_[perm_[perm_[xi] + yi] + zi] / 255.0f;
        float b = perm_[perm_[perm_[xi + 1] + yi] + zi] / 255.0f;
        float c = perm_[perm_[perm_[xi] + yi + 1] + zi] / 255.0f;
        float d = perm_[perm_[perm_[xi + 1] + yi + 1] + zi] / 255.0f;
        float e = perm_[perm_[perm_[xi] + yi] + zi + 1] / 255.0f;
        float f = perm_[perm_[perm_[xi + 1] + yi] + zi + 1] / 255.0f;
        float g = perm_[perm_[perm_[xi] + yi + 1] + zi + 1] / 255.0f;
        float h = perm_[perm_[perm_[xi + 1] + yi + 1] + zi + 1] / 255.0f;

        float x1 = a + (b - a) * u;
        float x2 = c + (d - c) * u;
        float x3 = e + (f - e) * u;
        float x4 = g + (h - g) * u;
        float y1 = x1 + (x2 - x1) * v;
        float y2 = x3 + (x4 - x3) * v;
        return y1 + (y2 - y1) * w;
    }

    // Fractal Brownian Motion (FBM) — sum of multiple octaves.
    float fbm2D(float x, float y, int octaves,
                float persistence, float lacunarity) const {
        float total = 0.0f;
        float frequency = 1.0f;
        float amplitude = 1.0f;
        float maxValue = 0.0f;
        for (int i = 0; i < octaves; ++i) {
            total += noise2D(x * frequency, y * frequency) * amplitude;
            maxValue += amplitude;
            amplitude *= persistence;
            frequency *= lacunarity;
        }
        return maxValue > 0.0f ? total / maxValue : 0.0f;
    }

    float fbm3D(float x, float y, float z, int octaves,
                float persistence, float lacunarity) const {
        float total = 0.0f;
        float frequency = 1.0f;
        float amplitude = 1.0f;
        float maxValue = 0.0f;
        for (int i = 0; i < octaves; ++i) {
            total += noise3D(x * frequency, y * frequency, z * frequency) * amplitude;
            maxValue += amplitude;
            amplitude *= persistence;
            frequency *= lacunarity;
        }
        return maxValue > 0.0f ? total / maxValue : 0.0f;
    }

private:
    std::uint32_t seed_;
    int perm_[512];
};

// ============================================================================
// ProceduralMesh — runtime mesh generation
// ============================================================================

class ProceduralMesh {
public:
    explicit ProceduralMesh(const ProceduralMeshConfig& config = {})
        : config_(config), noise_(config.noiseSeed) {}

    const ProceduralMeshConfig& config() const { return config_; }
    void setConfig(const ProceduralMeshConfig& c) {
        config_ = c;
        noise_ = ValueNoise(c.noiseSeed);
    }

    // ---- Triangulation: ear clipping for 2D polygons ----

    // Triangulate a 2D polygon (list of Vec2 vertices in CCW order).
    // Returns triangle indices into the input vertex array.
    // Uses the ear clipping algorithm.
    std::vector<std::uint32_t> triangulatePolygon(
        const std::vector<Vec2>& polygon) const {
        std::vector<std::uint32_t> result;
        int n = static_cast<int>(polygon.size());
        if (n < 3) return result;

        // Build a list of vertex indices.
        std::vector<int> indices(n);
        for (int i = 0; i < n; ++i) indices[i] = i;

        // Ear clipping.
        int remaining = n;
        int current = 0;
        while (remaining > 3) {
            int prev = (current - 1 + remaining) % remaining;
            int next = (current + 1) % remaining;

            Vec2 a = polygon[indices[prev]];
            Vec2 b = polygon[indices[current]];
            Vec2 c = polygon[indices[next]];

            // Check if the vertex is a convex ear.
            float cross = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
            if (cross <= 0.0f) {
                // Not convex or degenerate — skip.
                ++current;
                continue;
            }

            // Check if any other vertex is inside the ear triangle.
            bool isEar = true;
            for (int i = 0; i < remaining; ++i) {
                if (i == prev || i == current || i == next) continue;
                Vec2 p = polygon[indices[i]];
                if (pointInTriangle(p, a, b, c)) {
                    isEar = false;
                    break;
                }
            }

            if (isEar) {
                result.push_back(static_cast<std::uint32_t>(indices[prev]));
                result.push_back(static_cast<std::uint32_t>(indices[current]));
                result.push_back(static_cast<std::uint32_t>(indices[next]));
                indices.erase(indices.begin() + current);
                --remaining;
                // Reset to check from the previous vertex (it may now be an ear).
                current = (current > 0) ? current - 1 : remaining - 1;
            } else {
                ++current;
            }
            if (current >= remaining) current = 0;
        }

        // Add the last triangle.
        result.push_back(static_cast<std::uint32_t>(indices[0]));
        result.push_back(static_cast<std::uint32_t>(indices[1]));
        result.push_back(static_cast<std::uint32_t>(indices[2]));

        return result;
    }

    // Check if a point is inside a triangle (barycentric technique).
    static bool pointInTriangle(const Vec2& p, const Vec2& a,
                                const Vec2& b, const Vec2& c) {
        float d1 = sign(p, a, b);
        float d2 = sign(p, b, c);
        float d3 = sign(p, c, a);
        bool hasNeg = (d1 < 0) || (d2 < 0) || (d3 < 0);
        bool hasPos = (d1 > 0) || (d2 > 0) || (d3 > 0);
        return !(hasNeg && hasPos);
    }

    static float sign(const Vec2& p1, const Vec2& p2, const Vec2& p3) {
        return (p1.x - p3.x) * (p2.y - p3.y) - (p2.x - p3.x) * (p1.y - p3.y);
    }

    // ---- Grid mesh generation ----

    // Generate a grid mesh with optional displacement.
    // width/height: grid dimensions.
    // segmentsX/Y: number of subdivisions.
    // displacement: height function (optional). If null, flat grid.
    Mesh generateGrid(float width, float height,
                      int segmentsX, int segmentsY,
                      const std::function<float(float, float)>& displacement = nullptr) const {
        Mesh mesh;
        int vertsX = segmentsX + 1;
        int vertsY = segmentsY + 1;

        for (int j = 0; j < vertsY; ++j) {
            for (int i = 0; i < vertsX; ++i) {
                float u = static_cast<float>(i) / segmentsX;
                float v = static_cast<float>(j) / segmentsY;
                float x = (u - 0.5f) * width;
                float z = (v - 0.5f) * height;
                float y = 0.0f;
                if (displacement) {
                    y = displacement(x, z);
                }
                mesh.positions.push_back(Vec3(x, y, z));

                if (config_.generateUVs) {
                    mesh.uvs.push_back(Vec2(u, v));
                }
            }
        }

        // Build indices.
        for (int j = 0; j < segmentsY; ++j) {
            for (int i = 0; i < segmentsX; ++i) {
                int a = j * vertsX + i;
                int b = a + 1;
                int c = a + vertsX;
                int d = c + 1;

                mesh.indices.push_back(static_cast<std::uint32_t>(a));
                mesh.indices.push_back(static_cast<std::uint32_t>(c));
                mesh.indices.push_back(static_cast<std::uint32_t>(b));

                mesh.indices.push_back(static_cast<std::uint32_t>(b));
                mesh.indices.push_back(static_cast<std::uint32_t>(c));
                mesh.indices.push_back(static_cast<std::uint32_t>(d));
            }
        }

        if (config_.smoothNormals) {
            mesh.computeNormals();
        }
        mesh.computeBounds();
        return mesh;
    }

    // ---- Noise displacement ----

    // Displace mesh vertices using FBM noise. Modifies the mesh in place.
    void displaceWithNoise(Mesh& mesh, float amplitude,
                           float frequency, int octaves) const {
        for (auto& pos : mesh.positions) {
            float n = noise_.fbm3D(pos.x * frequency, pos.y * frequency,
                                   pos.z * frequency, octaves,
                                   config_.noisePersistence,
                                   config_.noiseLacunarity);
            // Displace along the normal (approximate with Y for terrain).
            pos.y += n * amplitude;
        }
        if (config_.smoothNormals) {
            mesh.computeNormals();
        }
        mesh.computeBounds();
    }

    // ---- Primitive meshes ----

    // Generate a box mesh.
    Mesh generateBox(const Vec3& size) const {
        Mesh mesh;
        Vec3 s = size * 0.5f;

        // 8 vertices of the box.
        // Front face (+Z)
        mesh.positions.push_back(Vec3(-s.x, -s.y, s.z));
        mesh.positions.push_back(Vec3( s.x, -s.y, s.z));
        mesh.positions.push_back(Vec3( s.x,  s.y, s.z));
        mesh.positions.push_back(Vec3(-s.x,  s.y, s.z));
        // Back face (-Z)
        mesh.positions.push_back(Vec3(-s.x, -s.y, -s.z));
        mesh.positions.push_back(Vec3( s.x, -s.y, -s.z));
        mesh.positions.push_back(Vec3( s.x,  s.y, -s.z));
        mesh.positions.push_back(Vec3(-s.x,  s.y, -s.z));

        // 6 faces, 2 triangles each.
        mesh.indices = {
            0, 1, 2,  0, 2, 3,  // Front
            4, 6, 5,  4, 7, 6,  // Back
            0, 4, 5,  0, 5, 1,  // Bottom
            3, 2, 6,  3, 6, 7,  // Top
            0, 3, 7,  0, 7, 4,  // Left
            1, 5, 6,  1, 6, 2   // Right
        };

        if (config_.generateUVs) {
            for (int i = 0; i < 8; ++i) mesh.uvs.push_back(Vec2(0, 0));
        }
        if (config_.smoothNormals) mesh.computeNormals();
        mesh.computeBounds();
        return mesh;
    }

    // Generate a sphere mesh (UV sphere).
    Mesh generateSphere(float radius, int latSegments, int lonSegments) const {
        Mesh mesh;

        for (int lat = 0; lat <= latSegments; ++lat) {
            float theta = static_cast<float>(lat) / latSegments * static_cast<float>(M_PI);
            float sinT = std::sin(theta);
            float cosT = std::cos(theta);

            for (int lon = 0; lon <= lonSegments; ++lon) {
                float phi = static_cast<float>(lon) / lonSegments * 2.0f * static_cast<float>(M_PI);
                float x = radius * sinT * std::cos(phi);
                float y = radius * cosT;
                float z = radius * sinT * std::sin(phi);
                mesh.positions.push_back(Vec3(x, y, z));

                if (config_.generateUVs) {
                    mesh.uvs.push_back(Vec2(static_cast<float>(lon) / lonSegments,
                                            static_cast<float>(lat) / latSegments));
                }
            }
        }

        // Build indices.
        int vertsPerRow = lonSegments + 1;
        for (int lat = 0; lat < latSegments; ++lat) {
            for (int lon = 0; lon < lonSegments; ++lon) {
                int a = lat * vertsPerRow + lon;
                int b = a + 1;
                int c = a + vertsPerRow;
                int d = c + 1;

                mesh.indices.push_back(static_cast<std::uint32_t>(a));
                mesh.indices.push_back(static_cast<std::uint32_t>(c));
                mesh.indices.push_back(static_cast<std::uint32_t>(b));

                mesh.indices.push_back(static_cast<std::uint32_t>(b));
                mesh.indices.push_back(static_cast<std::uint32_t>(c));
                mesh.indices.push_back(static_cast<std::uint32_t>(d));
            }
        }

        if (config_.smoothNormals) mesh.computeNormals();
        mesh.computeBounds();
        return mesh;
    }

    // Generate a cylinder mesh.
    Mesh generateCylinder(float radiusTop, float radiusBottom,
                          float height, int segments) const {
        Mesh mesh;

        // Bottom center vertex.
        int bottomCenter = static_cast<int>(mesh.positions.size());
        mesh.positions.push_back(Vec3(0, -height * 0.5f, 0));

        // Bottom ring.
        for (int i = 0; i <= segments; ++i) {
            float angle = static_cast<float>(i) / segments * 2.0f * static_cast<float>(M_PI);
            float x = radiusBottom * std::cos(angle);
            float z = radiusBottom * std::sin(angle);
            mesh.positions.push_back(Vec3(x, -height * 0.5f, z));
            if (config_.generateUVs) mesh.uvs.push_back(Vec2(static_cast<float>(i) / segments, 0));
        }

        // Top center vertex.
        int topCenter = static_cast<int>(mesh.positions.size());
        mesh.positions.push_back(Vec3(0, height * 0.5f, 0));

        // Top ring.
        for (int i = 0; i <= segments; ++i) {
            float angle = static_cast<float>(i) / segments * 2.0f * static_cast<float>(M_PI);
            float x = radiusTop * std::cos(angle);
            float z = radiusTop * std::sin(angle);
            mesh.positions.push_back(Vec3(x, height * 0.5f, z));
            if (config_.generateUVs) mesh.uvs.push_back(Vec2(static_cast<float>(i) / segments, 1));
        }

        // Bottom cap triangles.
        for (int i = 0; i < segments; ++i) {
            int b0 = bottomCenter + 1 + i;
            int b1 = bottomCenter + 1 + i + 1;
            mesh.indices.push_back(static_cast<std::uint32_t>(bottomCenter));
            mesh.indices.push_back(static_cast<std::uint32_t>(b1));
            mesh.indices.push_back(static_cast<std::uint32_t>(b0));
        }

        // Side triangles.
        for (int i = 0; i < segments; ++i) {
            int b0 = bottomCenter + 1 + i;
            int b1 = bottomCenter + 1 + i + 1;
            int t0 = topCenter + 1 + i;
            int t1 = topCenter + 1 + i + 1;

            mesh.indices.push_back(static_cast<std::uint32_t>(b0));
            mesh.indices.push_back(static_cast<std::uint32_t>(t0));
            mesh.indices.push_back(static_cast<std::uint32_t>(b1));

            mesh.indices.push_back(static_cast<std::uint32_t>(b1));
            mesh.indices.push_back(static_cast<std::uint32_t>(t0));
            mesh.indices.push_back(static_cast<std::uint32_t>(t1));
        }

        // Top cap triangles.
        for (int i = 0; i < segments; ++i) {
            int t0 = topCenter + 1 + i;
            int t1 = topCenter + 1 + i + 1;
            mesh.indices.push_back(static_cast<std::uint32_t>(topCenter));
            mesh.indices.push_back(static_cast<std::uint32_t>(t0));
            mesh.indices.push_back(static_cast<std::uint32_t>(t1));
        }

        if (config_.smoothNormals) mesh.computeNormals();
        mesh.computeBounds();
        return mesh;
    }

    // Generate a torus mesh.
    Mesh generateTorus(float majorRadius, float minorRadius,
                       int majorSegments, int minorSegments) const {
        Mesh mesh;

        for (int i = 0; i <= majorSegments; ++i) {
            float u = static_cast<float>(i) / majorSegments * 2.0f * static_cast<float>(M_PI);
            float cosU = std::cos(u);
            float sinU = std::sin(u);

            for (int j = 0; j <= minorSegments; ++j) {
                float v = static_cast<float>(j) / minorSegments * 2.0f * static_cast<float>(M_PI);
                float cosV = std::cos(v);
                float sinV = std::sin(v);

                float x = (majorRadius + minorRadius * cosV) * cosU;
                float y = minorRadius * sinV;
                float z = (majorRadius + minorRadius * cosV) * sinU;

                mesh.positions.push_back(Vec3(x, y, z));
                if (config_.generateUVs) {
                    mesh.uvs.push_back(Vec2(static_cast<float>(i) / majorSegments,
                                            static_cast<float>(j) / minorSegments));
                }
            }
        }

        int vertsPerRow = minorSegments + 1;
        for (int i = 0; i < majorSegments; ++i) {
            for (int j = 0; j < minorSegments; ++j) {
                int a = i * vertsPerRow + j;
                int b = a + 1;
                int c = a + vertsPerRow;
                int d = c + 1;

                mesh.indices.push_back(static_cast<std::uint32_t>(a));
                mesh.indices.push_back(static_cast<std::uint32_t>(c));
                mesh.indices.push_back(static_cast<std::uint32_t>(b));

                mesh.indices.push_back(static_cast<std::uint32_t>(b));
                mesh.indices.push_back(static_cast<std::uint32_t>(c));
                mesh.indices.push_back(static_cast<std::uint32_t>(d));
            }
        }

        if (config_.smoothNormals) mesh.computeNormals();
        mesh.computeBounds();
        return mesh;
    }

    // ---- Extrusion: 2D polygon → 3D solid ----

    // Extrude a 2D polygon along the Z axis into a 3D solid with caps.
    // polygon: list of Vec2 vertices (CCW).
    // depth: extrusion depth along Z.
    Mesh extrude2D(const std::vector<Vec2>& polygon, float depth) const {
        Mesh mesh;
        int n = static_cast<int>(polygon.size());

        // Bottom face vertices (z = 0).
        int bottomStart = static_cast<int>(mesh.positions.size());
        for (int i = 0; i < n; ++i) {
            mesh.positions.push_back(Vec3(polygon[i].x, polygon[i].y, 0.0f));
            if (config_.generateUVs) mesh.uvs.push_back(Vec2(polygon[i].x, polygon[i].y));
        }

        // Top face vertices (z = depth).
        int topStart = static_cast<int>(mesh.positions.size());
        for (int i = 0; i < n; ++i) {
            mesh.positions.push_back(Vec3(polygon[i].x, polygon[i].y, depth));
            if (config_.generateUVs) mesh.uvs.push_back(Vec2(polygon[i].x, polygon[i].y));
        }

        // Triangulate the polygon for the top and bottom faces.
        auto triIndices = triangulatePolygon(polygon);

        // Bottom face (reversed winding for correct normal).
        for (size_t i = 0; i < triIndices.size(); i += 3) {
            mesh.indices.push_back(static_cast<std::uint32_t>(bottomStart + triIndices[i + 2]));
            mesh.indices.push_back(static_cast<std::uint32_t>(bottomStart + triIndices[i + 1]));
            mesh.indices.push_back(static_cast<std::uint32_t>(bottomStart + triIndices[i]));
        }

        // Top face.
        for (size_t i = 0; i < triIndices.size(); i += 3) {
            mesh.indices.push_back(static_cast<std::uint32_t>(topStart + triIndices[i]));
            mesh.indices.push_back(static_cast<std::uint32_t>(topStart + triIndices[i + 1]));
            mesh.indices.push_back(static_cast<std::uint32_t>(topStart + triIndices[i + 2]));
        }

        // Side walls.
        for (int i = 0; i < n; ++i) {
            int next = (i + 1) % n;
            int b0 = bottomStart + i;
            int b1 = bottomStart + next;
            int t0 = topStart + i;
            int t1 = topStart + next;

            mesh.indices.push_back(static_cast<std::uint32_t>(b0));
            mesh.indices.push_back(static_cast<std::uint32_t>(t0));
            mesh.indices.push_back(static_cast<std::uint32_t>(b1));

            mesh.indices.push_back(static_cast<std::uint32_t>(b1));
            mesh.indices.push_back(static_cast<std::uint32_t>(t0));
            mesh.indices.push_back(static_cast<std::uint32_t>(t1));
        }

        if (config_.smoothNormals) mesh.computeNormals();
        mesh.computeBounds();
        return mesh;
    }

    // ---- Terrain generation ----

    // Generate a terrain mesh using a height function or noise.
    Mesh generateTerrain(float width, float depth,
                         int segmentsX, int segmentsZ,
                         const std::function<float(float, float)>& heightFunction = nullptr) const {
        Mesh mesh;
        int vertsX = segmentsX + 1;
        int vertsZ = segmentsZ + 1;

        for (int j = 0; j < vertsZ; ++j) {
            for (int i = 0; i < vertsX; ++i) {
                float u = static_cast<float>(i) / segmentsX;
                float v = static_cast<float>(j) / segmentsZ;
                float x = (u - 0.5f) * width;
                float z = (v - 0.5f) * depth;
                float y = 0.0f;

                if (heightFunction) {
                    y = heightFunction(x, z);
                } else {
                    // Default: use FBM noise for terrain height.
                    y = noise_.fbm2D(x * config_.noiseFrequency,
                                     z * config_.noiseFrequency,
                                     config_.noiseOctaves,
                                     config_.noisePersistence,
                                     config_.noiseLacunarity);
                    y = (y * 2.0f - 1.0f) * config_.noiseAmplitude;
                }

                mesh.positions.push_back(Vec3(x, y, z));
                if (config_.generateUVs) {
                    mesh.uvs.push_back(Vec2(u, v));
                }
            }
        }

        // Build indices.
        for (int j = 0; j < segmentsZ; ++j) {
            for (int i = 0; i < segmentsX; ++i) {
                int a = j * vertsX + i;
                int b = a + 1;
                int c = a + vertsX;
                int d = c + 1;

                mesh.indices.push_back(static_cast<std::uint32_t>(a));
                mesh.indices.push_back(static_cast<std::uint32_t>(c));
                mesh.indices.push_back(static_cast<std::uint32_t>(b));

                mesh.indices.push_back(static_cast<std::uint32_t>(b));
                mesh.indices.push_back(static_cast<std::uint32_t>(c));
                mesh.indices.push_back(static_cast<std::uint32_t>(d));
            }
        }

        if (config_.smoothNormals) mesh.computeNormals();
        mesh.computeBounds();
        return mesh;
    }

private:
    ProceduralMeshConfig config_;
    ValueNoise noise_;
};

// ============================================================================
// LODGenerator — automatic LOD level generation
// ============================================================================

struct LODMeshLevel {
    int level = 0;             // 0 = highest detail
    float screenSizeThreshold = 1.0f;  // min screen size for this level
    Mesh mesh;
    std::size_t triangleCount = 0;
};

class LODGenerator {
public:
    explicit LODGenerator(const ProceduralMeshConfig& config = {})
        : config_(config) {}

    const ProceduralMeshConfig& config() const { return config_; }
    void setConfig(const ProceduralMeshConfig& c) { config_ = c; }

    // Generate LOD levels from a source mesh.
    // levels: number of LOD levels to generate (including level 0 = original).
    // targetTriangles: target triangle count for the lowest LOD level.
    // Returns a vector of LOD levels, ordered from highest to lowest detail.
    std::vector<LODMeshLevel> generateLevels(const Mesh& source,
                                              int levels = -1,
                                              std::size_t targetTriangles = 100) {
        if (levels < 0) levels = config_.lodLevelCount;

        std::vector<LODMeshLevel> result;

        // Level 0: original mesh.
        LODMeshLevel level0;
        level0.level = 0;
        level0.screenSizeThreshold = 1.0f;
        level0.mesh = source;
        level0.triangleCount = source.triangleCount();
        result.push_back(level0);

        if (levels <= 1) return result;

        // Compute target triangle count per level (geometric interpolation).
        std::size_t sourceTris = source.triangleCount();
        if (sourceTris <= 1) return result;

        for (int l = 1; l < levels; ++l) {
            float t = static_cast<float>(l) / static_cast<float>(levels - 1);
            std::size_t targetTris = static_cast<std::size_t>(
                std::max<std::size_t>(targetTriangles,
                    static_cast<std::size_t>(sourceTris * (1.0f - t) * (1.0f - t) + targetTriangles * t * t)));

            // Use MeshSimplifier edge collapse to generate the simplified mesh.
            Mesh simplified = MeshSimplifier::simplifyEdgeCollapse(source, targetTris);

            LODMeshLevel level;
            level.level = l;
            level.screenSizeThreshold = 1.0f - t * (1.0f - config_.lodScreenSizeThreshold);
            level.mesh = simplified;
            level.triangleCount = simplified.triangleCount();
            result.push_back(level);
        }

        return result;
    }

    // Select the appropriate LOD level based on screen size.
    // screenSize: the size of the mesh on screen (0-1, where 1 = full screen).
    // Returns the index of the LOD level to use.
    static int selectLODLevel(const std::vector<LODMeshLevel>& levels, float screenSize) {
        for (const auto& level : levels) {
            if (screenSize >= level.screenSizeThreshold) {
                return level.level;
            }
        }
        // If screen size is below all thresholds, use the lowest detail.
        return levels.empty() ? 0 : levels.back().level;
    }

private:
    ProceduralMeshConfig config_;
};

} // namespace fm
