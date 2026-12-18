// FM Engine — Step 18f foundation: math helpers + noise library tests.
//
// Covers:
//   Scalar math helpers (Math.h): clamp, lerp, mix, smoothstep, step,
//   sign — scalar + vector (Vec2/Vec3/Vec4) variants
//   Noise library (rendering/Noise.h):
//     - hashUInt / hashToFloat determinism
//     - value noise 1D/2D/3D: range [0,1], determinism, continuity
//     - perlin noise 2D/3D: range, zero-mean, determinism
//     - fbm 1D/2D/3D: range [0,1], determinism, octave sensitivity
//     - voronoi F1/F2: range, F1 <= F2, determinism
//     - WGSL noise source: present, contains the key functions

#include "core/Math.h"
#include "rendering/Noise.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>

using namespace fm;

// ============================================================
// Scalar math helpers
// ============================================================

static void test_clamp_scalar() {
    assert(clamp(0.5f, 0.0f, 1.0f) == 0.5f);
    assert(clamp(-0.5f, 0.0f, 1.0f) == 0.0f);
    assert(clamp(1.5f, 0.0f, 1.0f) == 1.0f);
    assert(clamp(2.0f, 2.0f, 5.0f) == 2.0f);  // lower edge
    assert(clamp(5.0f, 2.0f, 5.0f) == 5.0f);  // upper edge
    std::cout << "  [PASS] test_clamp_scalar\n";
}

static void test_lerp_mix_scalar() {
    assert(lerp(0.0f, 10.0f, 0.0f) == 0.0f);
    assert(lerp(0.0f, 10.0f, 1.0f) == 10.0f);
    assert(lerp(0.0f, 10.0f, 0.5f) == 5.0f);
    assert(lerp(-5.0f, 5.0f, 0.25f) == -2.5f);
    // mix is an alias of lerp.
    assert(mix(0.0f, 10.0f, 0.5f) == 5.0f);
    std::cout << "  [PASS] test_lerp_mix_scalar\n";
}

static void test_smoothstep_scalar() {
    assert(smoothstep(0.0f, 1.0f, -0.5f) == 0.0f);
    assert(smoothstep(0.0f, 1.0f, 1.5f) == 1.0f);
    assert(smoothstep(0.0f, 1.0f, 0.0f) == 0.0f);
    assert(smoothstep(0.0f, 1.0f, 1.0f) == 1.0f);
    // Midpoint is exactly 0.5.
    assert(smoothstep(0.0f, 1.0f, 0.5f) == 0.5f);
    // Degenerate edges.
    assert(smoothstep(2.0f, 2.0f, 1.0f) == 0.0f);
    assert(smoothstep(2.0f, 2.0f, 3.0f) == 1.0f);
    std::cout << "  [PASS] test_smoothstep_scalar\n";
}

static void test_step_sign_scalar() {
    assert(step(0.5f, 0.4f) == 0.0f);
    assert(step(0.5f, 0.6f) == 1.0f);
    assert(step(0.5f, 0.5f) == 1.0f);  // x < edge is false at equality
    assert(sign(-3.0f) == -1.0f);
    assert(sign(3.0f) == 1.0f);
    assert(sign(0.0f) == 0.0f);
    std::cout << "  [PASS] test_step_sign_scalar\n";
}

static void test_vector_math_helpers() {
    // Vec2.
    Vec2 a(0.0f, 0.0f), b(10.0f, 20.0f);
    Vec2 m = lerp(a, b, 0.5f);
    assert(m.x == 5.0f && m.y == 10.0f);
    assert(mix(a, b, 0.5f) == m);
    Vec2 c = clamp(Vec2(-1.0f, 15.0f), Vec2(0.0f, 0.0f), Vec2(10.0f, 10.0f));
    assert(c.x == 0.0f && c.y == 10.0f);

    // Vec3.
    Vec3 a3(0.0f, 0.0f, 0.0f), b3(2.0f, 4.0f, 6.0f);
    Vec3 m3 = lerp(a3, b3, 0.5f);
    assert(m3.x == 1.0f && m3.y == 2.0f && m3.z == 3.0f);
    Vec3 c3 = clamp(Vec3(-1.0f, 2.0f, 9.0f), Vec3(0.0f, 0.0f, 0.0f),
                    Vec3(5.0f, 5.0f, 5.0f));
    assert(c3.x == 0.0f && c3.y == 2.0f && c3.z == 5.0f);

    // Vec4.
    Vec4 a4(0.0f, 0.0f, 0.0f, 0.0f), b4(1.0f, 2.0f, 3.0f, 4.0f);
    Vec4 m4 = lerp(a4, b4, 0.5f);
    assert(m4.x == 0.5f && m4.y == 1.0f && m4.z == 1.5f && m4.w == 2.0f);
    Vec4 c4 = clamp(Vec4(-1.0f, 0.5f, 5.5f, 2.0f),
                    Vec4(0.0f, 0.0f, 0.0f, 0.0f), Vec4(1.0f, 1.0f, 1.0f, 1.0f));
    assert(c4.x == 0.0f && c4.y == 0.5f && c4.z == 1.0f && c4.w == 1.0f);
    std::cout << "  [PASS] test_vector_math_helpers\n";
}

// ============================================================
// Noise library
// ============================================================

static void test_hash_determinism() {
    assert(noise::hashUInt(12345U) == noise::hashUInt(12345U));
    assert(noise::hashUInt(12345U) != noise::hashUInt(54321U));
    float f = noise::hashToFloat(noise::hashUInt(7U));
    assert(f >= 0.0f && f < 1.0f);
    std::cout << "  [PASS] test_hash_determinism\n";
}

static void test_value_noise_2d() {
    // Range [0, 1].
    for (float x = 0.0f; x < 5.0f; x += 0.37f) {
        for (float y = 0.0f; y < 5.0f; y += 0.31f) {
            float v = noise::valueNoise2D(x, y, 42U);
            assert(v >= 0.0f && v <= 1.0f);
        }
    }
    // Determinism.
    assert(noise::valueNoise2D(1.23f, 4.56f, 42U) ==
           noise::valueNoise2D(1.23f, 4.56f, 42U));
    // Different seeds produce different fields.
    bool anyDiff = false;
    for (float x = 0.0f; x < 3.0f; x += 0.2f) {
        for (float y = 0.0f; y < 3.0f; y += 0.2f) {
            if (noise::valueNoise2D(x, y, 1U) !=
                noise::valueNoise2D(x, y, 2U)) {
                anyDiff = true;
                break;
            }
        }
        if (anyDiff)
            break;
    }
    assert(anyDiff);
    // Continuity: nearby samples are close.
    float v0 = noise::valueNoise2D(1.0f, 1.0f, 7U);
    float v1 = noise::valueNoise2D(1.01f, 1.0f, 7U);
    assert(std::fabs(v1 - v0) < 0.05f);
    std::cout << "  [PASS] test_value_noise_2d\n";
}

static void test_value_noise_1d_3d() {
    for (float x = 0.0f; x < 4.0f; x += 0.3f) {
        float v1 = noise::valueNoise1D(x, 9U);
        assert(v1 >= 0.0f && v1 <= 1.0f);
    }
    assert(noise::valueNoise1D(2.5f, 9U) == noise::valueNoise1D(2.5f, 9U));

    for (float x = 0.0f; x < 3.0f; x += 0.4f) {
        for (float y = 0.0f; y < 3.0f; y += 0.4f) {
            for (float z = 0.0f; z < 3.0f; z += 0.4f) {
                float v = noise::valueNoise3D(x, y, z, 5U);
                assert(v >= 0.0f && v <= 1.0f);
            }
        }
    }
    assert(noise::valueNoise3D(1.0f, 2.0f, 3.0f, 5U) ==
           noise::valueNoise3D(1.0f, 2.0f, 3.0f, 5U));
    std::cout << "  [PASS] test_value_noise_1d_3d\n";
}

static void test_perlin_noise_2d() {
    // Range roughly [-1, 1].
    for (float x = 0.0f; x < 4.0f; x += 0.23f) {
        for (float y = 0.0f; y < 4.0f; y += 0.19f) {
            float v = noise::perlinNoise2D(x, y, 11U);
            assert(v >= -1.1f && v <= 1.1f);
        }
    }
    // Determinism.
    assert(noise::perlinNoise2D(0.7f, 1.3f, 11U) ==
           noise::perlinNoise2D(0.7f, 1.3f, 11U));
    // Zero mean over a large sample.
    float sum = 0.0f;
    int count = 0;
    for (float x = 0.0f; x < 10.0f; x += 0.1f) {
        for (float y = 0.0f; y < 10.0f; y += 0.1f) {
            sum += noise::perlinNoise2D(x, y, 11U);
            ++count;
        }
    }
    float mean = sum / static_cast<float>(count);
    assert(mean > -0.15f && mean < 0.15f);
    std::cout << "  [PASS] test_perlin_noise_2d\n";
}

static void test_perlin_noise_3d() {
    for (float x = 0.0f; x < 2.0f; x += 0.3f) {
        for (float y = 0.0f; y < 2.0f; y += 0.3f) {
            for (float z = 0.0f; z < 2.0f; z += 0.3f) {
                float v = noise::perlinNoise3D(x, y, z, 3U);
                assert(v >= -1.1f && v <= 1.1f);
            }
        }
    }
    assert(noise::perlinNoise3D(0.5f, 0.5f, 0.5f, 3U) ==
           noise::perlinNoise3D(0.5f, 0.5f, 0.5f, 3U));
    std::cout << "  [PASS] test_perlin_noise_3d\n";
}

static void test_fbm() {
    // Range [0, 1].
    for (float x = 0.0f; x < 4.0f; x += 0.2f) {
        for (float y = 0.0f; y < 4.0f; y += 0.2f) {
            float v = noise::fbm2D(x, y, 5, 21U);
            assert(v >= 0.0f && v <= 1.0f);
        }
    }
    // Determinism.
    assert(noise::fbm2D(1.5f, 2.5f, 5, 21U) ==
           noise::fbm2D(1.5f, 2.5f, 5, 21U));
    // More octaves add detail (different result).
    bool anyDiff = false;
    for (float x = 0.0f; x < 2.0f; x += 0.1f) {
        for (float y = 0.0f; y < 2.0f; y += 0.1f) {
            if (noise::fbm2D(x, y, 2, 21U) != noise::fbm2D(x, y, 6, 21U)) {
                anyDiff = true;
                break;
            }
        }
        if (anyDiff)
            break;
    }
    assert(anyDiff);

    // 1D / 3D variants.
    for (float x = 0.0f; x < 3.0f; x += 0.2f) {
        float v1 = noise::fbm1D(x, 4, 8U);
        assert(v1 >= 0.0f && v1 <= 1.0f);
        float v3 = noise::fbm3D(x, x * 0.5f, x * 0.25f, 4, 8U);
        assert(v3 >= 0.0f && v3 <= 1.0f);
    }
    assert(noise::fbm1D(1.0f, 4, 8U) == noise::fbm1D(1.0f, 4, 8U));
    std::cout << "  [PASS] test_fbm\n";
}

static void test_voronoi() {
    // F1 in [0, sqrt(2) ~ 1.414], F1 <= F2.
    for (float x = 0.0f; x < 3.0f; x += 0.13f) {
        for (float y = 0.0f; y < 3.0f; y += 0.17f) {
            float f1 = noise::voronoiF1(x, y, 33U);
            float f2 = noise::voronoiF2(x, y, 33U);
            assert(f1 >= 0.0f && f1 < 1.5f);
            assert(f2 >= 0.0f && f2 < 2.0f);
            assert(f1 <= f2 + 1e-6f);
        }
    }
    // Determinism.
    assert(noise::voronoiF1(0.5f, 0.5f, 33U) ==
           noise::voronoiF1(0.5f, 0.5f, 33U));
    // Different seeds differ.
    bool anyDiff = false;
    for (float x = 0.0f; x < 2.0f; x += 0.1f) {
        for (float y = 0.0f; y < 2.0f; y += 0.1f) {
            if (noise::voronoiF1(x, y, 1U) != noise::voronoiF1(x, y, 2U)) {
                anyDiff = true;
                break;
            }
        }
        if (anyDiff)
            break;
    }
    assert(anyDiff);
    std::cout << "  [PASS] test_voronoi\n";
}

static void test_wgsl_noise_source() {
    const char* src = noise::wgslSource();
    assert(src != nullptr);
    std::string s(src);
    assert(!s.empty());
    // Contains the key functions (mirror of the CPU library).
    assert(s.find("fn valueNoise2D") != std::string::npos);
    assert(s.find("fn perlinNoise2D") != std::string::npos);
    assert(s.find("fn fbm2D") != std::string::npos);
    assert(s.find("fn voronoiF1") != std::string::npos);
    assert(s.find("fn hashUInt") != std::string::npos);
    std::cout << "  [PASS] test_wgsl_noise_source\n";
}

int main() {
    std::cout << "=== Step 18f foundation: math helpers + noise tests ===\n";

    // Scalar + vector math helpers
    test_clamp_scalar();
    test_lerp_mix_scalar();
    test_smoothstep_scalar();
    test_step_sign_scalar();
    test_vector_math_helpers();

    // Noise library
    test_hash_determinism();
    test_value_noise_2d();
    test_value_noise_1d_3d();
    test_perlin_noise_2d();
    test_perlin_noise_3d();
    test_fbm();
    test_voronoi();
    test_wgsl_noise_source();

    std::cout << "\n=== All math + noise tests passed! ===\n";
    return 0;
}
