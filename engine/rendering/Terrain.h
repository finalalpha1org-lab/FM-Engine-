// ============================================================================
// FM Engine — Heightfield Terrain (Step 18n)
// ----------------------------------------------------------------------------
// A heightfield terrain: the ground surface is a height function over
// the (x, z) plane. The terrain is divided into a grid of chunks; each
// chunk is a regular vertex grid whose heights come from the height
// function. Mesh generation produces positions, normals (finite
// differences), UVs and triangle indices, plus an AABB for culling.
//
// Level of detail: a chunk's vertex resolution scales with the LOD
// level (chunkSize >> lod), so distant chunks use fewer, larger
// triangles. The 18d Culler + LODGroup select the LOD per chunk by
// view distance; TerrainRenderer draws the surviving chunks.
//
// The default height function is fractal Brownian motion noise
// (engine/rendering/Noise.h), seeded and deterministic.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rendering/Frustum.h"
#include "../rendering/Noise.h"
#include "shared/Mesh.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace fm {

// Height sampling function: world (x, z) → height y.
using HeightFunction = std::function<float(float x, float z)>;

struct TerrainConfig {
    // Vertices per chunk edge at LOD 0 (grid is (chunkSize + 1)^2).
    int chunkSize = 64;

    // World units per chunk edge.
    float worldSize = 100.0f;

    // Number of chunks along each axis.
    int chunksX = 4;
    int chunksZ = 4;

    // Height function. Defaults to seeded fbm noise.
    HeightFunction height;

    // Default height function: seeded fbm noise, scaled and lifted
    // into a positive height range.
    static HeightFunction defaultHeight(std::uint32_t seed = 42,
                                        float noiseScale = 0.02f,
                                        float amplitude = 15.0f) {
        return [seed, noiseScale, amplitude](float x, float z) {
            float n = noise::fbm2D(x * noiseScale, z * noiseScale, 6, seed);
            return n * amplitude;
        };
    }

    // Amplitude of the default height function (for bounds estimates).
    float amplitude = 15.0f;
};

// A generated terrain chunk mesh at a specific LOD level.
struct TerrainChunk {
    int gridX = 0;   // chunk grid position
    int gridZ = 0;
    int lod = 0;     // LOD level used
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    AABB bounds;     // world-space AABB of the chunk's geometry

    std::size_t vertexCount() const { return vertices.size(); }
    std::size_t indexCount() const { return indices.size(); }
};

// A heightfield terrain: chunk grid + height sampling + mesh generation.
class Terrain {
public:
    explicit Terrain(const TerrainConfig& config)
        : config_(config) {
        if (!config_.height)
            config_.height = TerrainConfig::defaultHeight(42);
    }

    bool valid() const {
        return config_.chunkSize > 0 && config_.chunksX > 0 &&
               config_.chunksZ > 0 && config_.height;
    }

    const TerrainConfig& config() const { return config_; }

    // Height at a world-space (x, z) position, sampled from the
    // height function.
    float heightAt(float x, float z) const {
        return config_.height ? config_.height(x, z) : 0.0f;
    }

    // World position of a chunk's origin (lower-left corner at
    // y = 0, before height displacement).
    Vec3 chunkOrigin(int gridX, int gridZ) const {
        return Vec3(gridX * config_.worldSize, 0.0f,
                    gridZ * config_.worldSize);
    }

    // Vertex resolution of a chunk at a given LOD: chunkSize >> lod
    // (at least 1 cell).
    int resolutionForLOD(int lod) const {
        int lodSafe = lod < 0 ? 0 : lod;
        int res = config_.chunkSize >> lodSafe;
        return res < 1 ? 1 : res;
    }

    // Builds the mesh for a chunk at the given LOD. Vertices form a
    // (res+1) x (res+1) grid over the chunk's world footprint; heights
    // come from heightAt(). Returns a chunk with an empty mesh if the
    // chunk grid position is out of range.
    TerrainChunk buildChunk(int gridX, int gridZ, int lod) const {
        TerrainChunk chunk;
        chunk.gridX = gridX;
        chunk.gridZ = gridZ;
        chunk.lod = lod;

        if (gridX < 0 || gridX >= config_.chunksX ||
            gridZ < 0 || gridZ >= config_.chunksZ)
            return chunk;  // invalid position → empty mesh

        const int res = resolutionForLOD(lod);
        const float step = config_.worldSize /
                           static_cast<float>(res);
        const Vec3 origin = chunkOrigin(gridX, gridZ);

        chunk.vertices.reserve(static_cast<std::size_t>(res + 1) * (res + 1));
        // Heights + positions first, then normals and UVs.
        for (int j = 0; j <= res; ++j) {
            for (int i = 0; i <= res; ++i) {
                float wx = origin.x + i * step;
                float wz = origin.z + j * step;
                float h = heightAt(wx, wz);
                Vertex v;
                v.position = Vec3(wx, h, wz);
                v.uv = Vec2(static_cast<float>(i) / res,
                            static_cast<float>(j) / res);
                chunk.vertices.push_back(v);
            }
        }

        // Normals via finite differences: for each vertex, sample the
        // height at a small epsilon and derive the surface gradient.
        const float eps = step * 0.5f;
        for (int j = 0; j <= res; ++j) {
            for (int i = 0; i <= res; ++i) {
                float wx = origin.x + i * step;
                float wz = origin.z + j * step;
                float hx = heightAt(wx + eps, wz) -
                           heightAt(wx - eps, wz);
                float hz = heightAt(wx, wz + eps) -
                           heightAt(wx, wz - eps);
                Vec3 normal = Vec3(-hx, 2.0f * eps, -hz).normalized();
                chunk.vertices[j * (res + 1) + i].normal = normal;
            }
        }

        // Triangles: two per grid cell. Winding is chosen so the
        // front faces point up (+Y) with a right-handed winding.
        chunk.indices.reserve(static_cast<std::size_t>(res) * res * 6);
        for (int j = 0; j < res; ++j) {
            for (int i = 0; i < res; ++i) {
                std::uint32_t a = static_cast<std::uint32_t>(j * (res + 1) + i);
                std::uint32_t b = static_cast<std::uint32_t>(j * (res + 1) + (i + 1));
                std::uint32_t c = static_cast<std::uint32_t>((j + 1) * (res + 1) + (i + 1));
                std::uint32_t d = static_cast<std::uint32_t>((j + 1) * (res + 1) + i);
                chunk.indices.insert(chunk.indices.end(), {a, b, c});
                chunk.indices.insert(chunk.indices.end(), {a, c, d});
            }
        }

        // AABB: expand over all vertices (never start from a
        // default-constructed origin box).
        AABB bounds{chunk.vertices[0].position, chunk.vertices[0].position};
        for (const Vertex& v : chunk.vertices)
            bounds.expand(v.position);
        chunk.bounds = bounds;
        return chunk;
    }

    // Builds the meshes for every chunk in the grid at the given LOD.
    std::vector<TerrainChunk> buildAllChunks(int lod) const {
        std::vector<TerrainChunk> out;
        out.reserve(static_cast<std::size_t>(config_.chunksX) * config_.chunksZ);
        for (int gz = 0; gz < config_.chunksZ; ++gz)
            for (int gx = 0; gx < config_.chunksX; ++gx)
                out.push_back(buildChunk(gx, gz, lod));
        return out;
    }

    // Iterates all (gridX, gridZ) chunk positions.
    template <typename Fn>
    void forEachChunkGrid(Fn&& fn) const {
        for (int gz = 0; gz < config_.chunksZ; ++gz)
            for (int gx = 0; gx < config_.chunksX; ++gx)
                fn(gx, gz);
    }

    int chunkCountX() const { return config_.chunksX; }
    int chunkCountZ() const { return config_.chunksZ; }

    // World-space AABB of the whole terrain footprint (y spans the
    // amplitude estimate; the real bounds come from chunk meshes).
    AABB worldBounds() const {
        Vec3 min(0.0f, -config_.amplitude, 0.0f);
        Vec3 max(config_.chunksX * config_.worldSize, config_.amplitude,
                 config_.chunksZ * config_.worldSize);
        return AABB(min, max);
    }

private:
    TerrainConfig config_;
};

} // namespace fm
