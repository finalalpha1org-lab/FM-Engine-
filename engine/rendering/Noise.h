// ============================================================================
// FM Engine — Noise Library (Step 18f foundation)
// ----------------------------------------------------------------------------
// Deterministic procedural noise for the Material Maker: value noise,
// gradient (Perlin) noise, fractal Brownian motion (fbm), and Voronoi /
// Worley noise. All functions are pure and seeded — the same seed always
// produces the same output, so material graphs are reproducible.
//
// Ranges:
//   valueNoise*   -> [0, 1]
//   perlinNoise*  -> approx [-1, 1]
//   fbm*          -> [0, 1]
//   voronoiF1/F2  -> distance in cell units (F1 <= F2)
//
// A companion WGSL source (noise::wgslSource()) provides the same
// functions for GPU procedural textures; it uses the identical hash so
// CPU and GPU evaluations match.
//
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <cmath>
#include <cstdint>

namespace fm {
namespace noise {

// ---------------------------------------------------------------------------
// Deterministic hash / PRNG
// ---------------------------------------------------------------------------

// 32-bit integer hash (good avalanche properties, no table).
inline std::uint32_t hashUInt(std::uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

// Maps a hash to [0, 1).
inline float hashToFloat(std::uint32_t h) {
    return static_cast<float>(h) / 4294967296.0f;
}

// Lattice hashes: combine a lattice coordinate with the seed.
inline std::uint32_t latticeHash1D(int ix, std::uint32_t seed) {
    std::uint32_t h = seed;
    h = hashUInt(h ^ static_cast<std::uint32_t>(ix));
    return h;
}

inline std::uint32_t latticeHash2D(int ix, int iy, std::uint32_t seed) {
    std::uint32_t h = seed;
    h = hashUInt(h ^ static_cast<std::uint32_t>(ix));
    h = hashUInt(h ^ (static_cast<std::uint32_t>(iy) * 0x9e3779b9U));
    return h;
}

inline std::uint32_t latticeHash3D(int ix, int iy, int iz,
                                   std::uint32_t seed) {
    std::uint32_t h = seed;
    h = hashUInt(h ^ static_cast<std::uint32_t>(ix));
    h = hashUInt(h ^ (static_cast<std::uint32_t>(iy) * 0x9e3779b9U));
    h = hashUInt(h ^ (static_cast<std::uint32_t>(iz) * 0x85ebca6BU));
    return h;
}

// ---------------------------------------------------------------------------
// Value noise — [0, 1]
// ---------------------------------------------------------------------------

inline float valueNoise1D(float x, std::uint32_t seed = 0) {
    int ix = static_cast<int>(std::floor(x));
    float fx = x - static_cast<float>(ix);
    float v0 = hashToFloat(latticeHash1D(ix, seed));
    float v1 = hashToFloat(latticeHash1D(ix + 1, seed));
    float s = fm::smoothstep(0.0f, 1.0f, fx);
    return fm::lerp(v0, v1, s);
}

inline float valueNoise2D(float x, float y, std::uint32_t seed = 0) {
    int ix = static_cast<int>(std::floor(x));
    int iy = static_cast<int>(std::floor(y));
    float fx = x - static_cast<float>(ix);
    float fy = y - static_cast<float>(iy);

    float v00 = hashToFloat(latticeHash2D(ix, iy, seed));
    float v10 = hashToFloat(latticeHash2D(ix + 1, iy, seed));
    float v01 = hashToFloat(latticeHash2D(ix, iy + 1, seed));
    float v11 = hashToFloat(latticeHash2D(ix + 1, iy + 1, seed));

    float sx = fm::smoothstep(0.0f, 1.0f, fx);
    float sy = fm::smoothstep(0.0f, 1.0f, fy);
    return fm::lerp(fm::lerp(v00, v10, sx), fm::lerp(v01, v11, sx), sy);
}

inline float valueNoise3D(float x, float y, float z,
                          std::uint32_t seed = 0) {
    int ix = static_cast<int>(std::floor(x));
    int iy = static_cast<int>(std::floor(y));
    int iz = static_cast<int>(std::floor(z));
    float fx = x - static_cast<float>(ix);
    float fy = y - static_cast<float>(iy);
    float fz = z - static_cast<float>(iz);

    float v000 = hashToFloat(latticeHash3D(ix, iy, iz, seed));
    float v100 = hashToFloat(latticeHash3D(ix + 1, iy, iz, seed));
    float v010 = hashToFloat(latticeHash3D(ix, iy + 1, iz, seed));
    float v110 = hashToFloat(latticeHash3D(ix + 1, iy + 1, iz, seed));
    float v001 = hashToFloat(latticeHash3D(ix, iy, iz + 1, seed));
    float v101 = hashToFloat(latticeHash3D(ix + 1, iy, iz + 1, seed));
    float v011 = hashToFloat(latticeHash3D(ix, iy + 1, iz + 1, seed));
    float v111 = hashToFloat(latticeHash3D(ix + 1, iy + 1, iz + 1, seed));

    float sx = fm::smoothstep(0.0f, 1.0f, fx);
    float sy = fm::smoothstep(0.0f, 1.0f, fy);
    float sz = fm::smoothstep(0.0f, 1.0f, fz);

    float c00 = fm::lerp(v000, v100, sx);
    float c10 = fm::lerp(v010, v110, sx);
    float c01 = fm::lerp(v001, v101, sx);
    float c11 = fm::lerp(v011, v111, sx);
    float c0 = fm::lerp(c00, c10, sy);
    float c1 = fm::lerp(c01, c11, sy);
    return fm::lerp(c0, c1, sz);
}

// ---------------------------------------------------------------------------
// Gradient (Perlin) noise — approx [-1, 1]
// ---------------------------------------------------------------------------

inline Vec2 gradient2D(std::uint32_t h) {
    static const Vec2 grads[8] = {
        { 1.0f,  0.0f}, { -1.0f,  0.0f},
        { 0.0f,  1.0f}, { 0.0f, -1.0f},
        { 1.0f,  1.0f}, { -1.0f,  1.0f},
        { 1.0f, -1.0f}, { -1.0f, -1.0f},
    };
    return grads[h & 7U];
}

inline Vec3 gradient3D(std::uint32_t h) {
    // 8 corner directions, normalized (1/sqrt(3)).
    static const Vec3 grads[8] = {
        { 0.57735027f,  0.57735027f,  0.57735027f},
        {-0.57735027f,  0.57735027f,  0.57735027f},
        { 0.57735027f, -0.57735027f,  0.57735027f},
        { 0.57735027f,  0.57735027f, -0.57735027f},
        {-0.57735027f, -0.57735027f,  0.57735027f},
        {-0.57735027f,  0.57735027f, -0.57735027f},
        { 0.57735027f, -0.57735027f, -0.57735027f},
        {-0.57735027f, -0.57735027f, -0.57735027f},
    };
    return grads[h & 7U];
}

inline float perlinNoise2D(float x, float y, std::uint32_t seed = 0) {
    int ix = static_cast<int>(std::floor(x));
    int iy = static_cast<int>(std::floor(y));
    float fx = x - static_cast<float>(ix);
    float fy = y - static_cast<float>(iy);

    Vec2 g00 = gradient2D(latticeHash2D(ix, iy, seed));
    Vec2 g10 = gradient2D(latticeHash2D(ix + 1, iy, seed));
    Vec2 g01 = gradient2D(latticeHash2D(ix, iy + 1, seed));
    Vec2 g11 = gradient2D(latticeHash2D(ix + 1, iy + 1, seed));

    Vec2 p00(fx, fy);
    Vec2 p10(fx - 1.0f, fy);
    Vec2 p01(fx, fy - 1.0f);
    Vec2 p11(fx - 1.0f, fy - 1.0f);

    float d00 = g00.x * p00.x + g00.y * p00.y;
    float d10 = g10.x * p10.x + g10.y * p10.y;
    float d01 = g01.x * p01.x + g01.y * p01.y;
    float d11 = g11.x * p11.x + g11.y * p11.y;

    float sx = fm::smoothstep(0.0f, 1.0f, fx);
    float sy = fm::smoothstep(0.0f, 1.0f, fy);
    return fm::lerp(fm::lerp(d00, d10, sx), fm::lerp(d01, d11, sx), sy);
}

inline float perlinNoise3D(float x, float y, float z,
                           std::uint32_t seed = 0) {
    int ix = static_cast<int>(std::floor(x));
    int iy = static_cast<int>(std::floor(y));
    int iz = static_cast<int>(std::floor(z));
    float fx = x - static_cast<float>(ix);
    float fy = y - static_cast<float>(iy);
    float fz = z - static_cast<float>(iz);

    Vec3 g000 = gradient3D(latticeHash3D(ix, iy, iz, seed));
    Vec3 g100 = gradient3D(latticeHash3D(ix + 1, iy, iz, seed));
    Vec3 g010 = gradient3D(latticeHash3D(ix, iy + 1, iz, seed));
    Vec3 g110 = gradient3D(latticeHash3D(ix + 1, iy + 1, iz, seed));
    Vec3 g001 = gradient3D(latticeHash3D(ix, iy, iz + 1, seed));
    Vec3 g101 = gradient3D(latticeHash3D(ix + 1, iy, iz + 1, seed));
    Vec3 g011 = gradient3D(latticeHash3D(ix, iy + 1, iz + 1, seed));
    Vec3 g111 = gradient3D(latticeHash3D(ix + 1, iy + 1, iz + 1, seed));

    Vec3 p000(fx, fy, fz);
    Vec3 p100(fx - 1.0f, fy, fz);
    Vec3 p010(fx, fy - 1.0f, fz);
    Vec3 p110(fx - 1.0f, fy - 1.0f, fz);
    Vec3 p001(fx, fy, fz - 1.0f);
    Vec3 p101(fx - 1.0f, fy, fz - 1.0f);
    Vec3 p011(fx, fy - 1.0f, fz - 1.0f);
    Vec3 p111(fx - 1.0f, fy - 1.0f, fz - 1.0f);

    float d000 = g000.x * p000.x + g000.y * p000.y + g000.z * p000.z;
    float d100 = g100.x * p100.x + g100.y * p100.y + g100.z * p100.z;
    float d010 = g010.x * p010.x + g010.y * p010.y + g010.z * p010.z;
    float d110 = g110.x * p110.x + g110.y * p110.y + g110.z * p110.z;
    float d001 = g001.x * p001.x + g001.y * p001.y + g001.z * p001.z;
    float d101 = g101.x * p101.x + g101.y * p101.y + g101.z * p101.z;
    float d011 = g011.x * p011.x + g011.y * p011.y + g011.z * p011.z;
    float d111 = g111.x * p111.x + g111.y * p111.y + g111.z * p111.z;

    float sx = fm::smoothstep(0.0f, 1.0f, fx);
    float sy = fm::smoothstep(0.0f, 1.0f, fy);
    float sz = fm::smoothstep(0.0f, 1.0f, fz);

    float c00 = fm::lerp(d000, d100, sx);
    float c10 = fm::lerp(d010, d110, sx);
    float c01 = fm::lerp(d001, d101, sx);
    float c11 = fm::lerp(d011, d111, sx);
    float c0 = fm::lerp(c00, c10, sy);
    float c1 = fm::lerp(c01, c11, sy);
    return fm::lerp(c0, c1, sz);
}

// ---------------------------------------------------------------------------
// Fractal Brownian motion — [0, 1]
// ---------------------------------------------------------------------------

inline float fbm1D(float x, int octaves = 5, std::uint32_t seed = 0) {
    float sum = 0.0f;
    float amp = 1.0f;
    float norm = 0.0f;
    float freq = 1.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * valueNoise1D(x * freq, seed + i * 0x9e3779b9U);
        norm += amp;
        amp *= 0.5f;
        freq *= 2.0f;
    }
    return sum / norm;
}

inline float fbm2D(float x, float y, int octaves = 5,
                   std::uint32_t seed = 0) {
    float sum = 0.0f;
    float amp = 1.0f;
    float norm = 0.0f;
    float freq = 1.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * valueNoise2D(x * freq, y * freq,
                                  seed + i * 0x9e3779b9U);
        norm += amp;
        amp *= 0.5f;
        freq *= 2.0f;
    }
    return sum / norm;
}

inline float fbm3D(float x, float y, float z, int octaves = 5,
                   std::uint32_t seed = 0) {
    float sum = 0.0f;
    float amp = 1.0f;
    float norm = 0.0f;
    float freq = 1.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * valueNoise3D(x * freq, y * freq, z * freq,
                                  seed + i * 0x9e3779b9U);
        norm += amp;
        amp *= 0.5f;
        freq *= 2.0f;
    }
    return sum / norm;
}

// ---------------------------------------------------------------------------
// Voronoi / Worley noise (2D) — distance in cell units
// ---------------------------------------------------------------------------

// Random cell-feature origin inside a unit cell, from the lattice hash.
inline Vec2 cellOrigin2D(int ix, int iy, std::uint32_t seed) {
    std::uint32_t h = latticeHash2D(ix, iy, seed);
    float ox = hashToFloat(h);
    float oy = hashToFloat(hashUInt(h ^ 0x27d4eb2dU));
    return Vec2(ox, oy);
}

// Distance to the nearest cell feature (F1).
inline float voronoiF1(float x, float y, std::uint32_t seed = 0) {
    int ix = static_cast<int>(std::floor(x));
    int iy = static_cast<int>(std::floor(y));
    float fx = x - static_cast<float>(ix);
    float fy = y - static_cast<float>(iy);

    float best1 = 1.0e30f;
    float best2 = 1.0e30f;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            Vec2 o = cellOrigin2D(ix + dx, iy + dy, seed);
            float ddx = fx - o.x;
            float ddy = fy - o.y;
            float d = ddx * ddx + ddy * ddy;
            if (d < best1) {
                best2 = best1;
                best1 = d;
            } else if (d < best2) {
                best2 = d;
            }
        }
    }
    return std::sqrt(best1);
}

// Distance to the second-nearest cell feature (F2).
inline float voronoiF2(float x, float y, std::uint32_t seed = 0) {
    int ix = static_cast<int>(std::floor(x));
    int iy = static_cast<int>(std::floor(y));
    float fx = x - static_cast<float>(ix);
    float fy = y - static_cast<float>(iy);

    float best1 = 1.0e30f;
    float best2 = 1.0e30f;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            Vec2 o = cellOrigin2D(ix + dx, iy + dy, seed);
            float ddx = fx - o.x;
            float ddy = fy - o.y;
            float d = ddx * ddx + ddy * ddy;
            if (d < best1) {
                best2 = best1;
                best1 = d;
            } else if (d < best2) {
                best2 = d;
            }
        }
    }
    return std::sqrt(best2);
}

// ---------------------------------------------------------------------------
// WGSL noise functions (GPU procedural textures)
// ---------------------------------------------------------------------------
// Mirrors the CPU implementations above with the identical hash, so
// CPU and GPU evaluations produce the same values. Include this in
// material / texture shaders that need procedural noise.

inline const char* wgslSource() {
    return R"WGSL(
// FM Engine — noise functions (WGSL). Mirrors engine/rendering/Noise.h.
fn hashUInt(x: u32) -> u32 {
    var h = x;
    h = h ^ (h >> 16u);
    h = h * 0x7feb352du;
    h = h ^ (h >> 15u);
    h = h * 0x846ca68bu;
    h = h ^ (h >> 16u);
    return h;
}

fn hashToFloat(h: u32) -> f32 {
    return f32(h) / 4294967296.0;
}

fn latticeHash2D(ix: i32, iy: i32, seed: u32) -> u32 {
    var h = seed;
    h = hashUInt(h ^ u32(ix));
    h = hashUInt(h ^ (u32(iy) * 0x9e3779b9u));
    return h;
}

fn valueNoise2D(x: f32, y: f32, seed: u32) -> f32 {
    let ix = i32(floor(x));
    let iy = i32(floor(y));
    let fx = x - f32(ix);
    let fy = y - f32(iy);
    let v00 = hashToFloat(latticeHash2D(ix, iy, seed));
    let v10 = hashToFloat(latticeHash2D(ix + 1, iy, seed));
    let v01 = hashToFloat(latticeHash2D(ix, iy + 1, seed));
    let v11 = hashToFloat(latticeHash2D(ix + 1, iy + 1, seed));
    let sx = smoothstep(0.0, 1.0, fx);
    let sy = smoothstep(0.0, 1.0, fy);
    return lerp(lerp(v00, v10, sx), lerp(v01, v11, sx), sy);
}

fn gradient2D(h: u32) -> vec2f {
    let grads = array<vec2f, 8>(
        vec2f(1.0, 0.0), vec2f(-1.0, 0.0),
        vec2f(0.0, 1.0), vec2f(0.0, -1.0),
        vec2f(1.0, 1.0), vec2f(-1.0, 1.0),
        vec2f(1.0, -1.0), vec2f(-1.0, -1.0));
    return grads[u32(h) & 7u];
}

fn perlinNoise2D(x: f32, y: f32, seed: u32) -> f32 {
    let ix = i32(floor(x));
    let iy = i32(floor(y));
    let fx = x - f32(ix);
    let fy = y - f32(iy);
    let g00 = gradient2D(latticeHash2D(ix, iy, seed));
    let g10 = gradient2D(latticeHash2D(ix + 1, iy, seed));
    let g01 = gradient2D(latticeHash2D(ix, iy + 1, seed));
    let g11 = gradient2D(latticeHash2D(ix + 1, iy + 1, seed));
    let p00 = vec2f(fx, fy);
    let p10 = vec2f(fx - 1.0, fy);
    let p01 = vec2f(fx, fy - 1.0);
    let p11 = vec2f(fx - 1.0, fy - 1.0);
    let d00 = dot(g00, p00);
    let d10 = dot(g10, p10);
    let d01 = dot(g01, p01);
    let d11 = dot(g11, p11);
    let sx = smoothstep(0.0, 1.0, fx);
    let sy = smoothstep(0.0, 1.0, fy);
    return lerp(lerp(d00, d10, sx), lerp(d01, d11, sx), sy);
}

fn fbm2D(x: f32, y: f32, octaves: i32, seed: u32) -> f32 {
    var sum = 0.0;
    var amp = 1.0;
    var norm = 0.0;
    var freq = 1.0;
    for (var i = 0; i < octaves; i = i + 1) {
        sum = sum + amp * valueNoise2D(x * freq, y * freq,
                                       seed + u32(i) * 0x9e3779b9u);
        norm = norm + amp;
        amp = amp * 0.5;
        freq = freq * 2.0;
    }
    return sum / norm;
}

fn cellOrigin2D(ix: i32, iy: i32, seed: u32) -> vec2f {
    let h = latticeHash2D(ix, iy, seed);
    return vec2f(hashToFloat(h),
                 hashToFloat(hashUInt(h ^ 0x27d4eb2du)));
}

fn voronoiF1(x: f32, y: f32, seed: u32) -> f32 {
    let ix = i32(floor(x));
    let iy = i32(floor(y));
    let fx = x - f32(ix);
    let fy = y - f32(iy);
    var best1 = 1.0e30;
    var best2 = 1.0e30;
    for (var dy = -1; dy <= 1; dy = dy + 1) {
        for (var dx = -1; dx <= 1; dx = dx + 1) {
            let o = cellOrigin2D(ix + dx, iy + dy, seed);
            let dd = vec2f(fx - o.x, fy - o.y);
            let d = dot(dd, dd);
            if (d < best1) {
                best2 = best1;
                best1 = d;
            } else if (d < best2) {
                best2 = d;
            }
        }
    }
    return sqrt(best1);
}
)WGSL";
}

} // namespace noise
} // namespace fm
