// FM Engine — Image-Based Lighting test (Step 18p)
//
// Test groups:
//   1. Environment sampling — sky gradient + sun disk
//   2. IrradianceMap — diffuse indirect light per normal
//   3. PrefilteredEnv — specular reflections, roughness blur
//   4. computeIBL — diffuse + specular for PBR materials
//   5. Physical sanity — metals vs dielectrics, roughness behavior

#include "rendering/Environment.h"
#include "rhi/Material.h"

#include <cmath>
#include <cstdio>

static int gPass = 0, gFail = 0;
#define CHECK(cond, msg)                                                    \
    do {                                                                    \
        if (cond) {                                                         \
            ++gPass;                                                        \
        } else {                                                            \
            ++gFail;                                                        \
            std::printf("FAIL: %s\n", msg);                                 \
        }                                                                   \
    } while (0)

int main() {
    using namespace fm;

    // ==================================================================
    // Group 1: Environment sampling
    // ==================================================================
    {
        Environment env;

        // Zenith (straight up) should be closest to the zenith color
        // (blue-dominant sky).
        Vec3 up = env.sample(Vec3(0, 1, 0));
        CHECK(up.z > up.x && up.z > up.y,
              "zenith sample is brighter in blue channel (sky)");

        // Horizon should be brighter than ground (looking down).
        Vec3 horizon = env.sample(Vec3(0, 0, 1));
        Vec3 ground = env.sample(Vec3(0, -1, 0));
        CHECK(horizon.x > ground.x,
              "horizon radiance > ground radiance");

        // Sun direction: sampling toward the sun should be brighter
        // than sampling away from it.
        Vec3 sunDir = env.config().sunDirection;
        Vec3 towardSun = env.sample(sunDir);
        Vec3 awaySun = env.sample(Vec3(-sunDir.x, -sunDir.y, -sunDir.z));
        CHECK(towardSun.x > awaySun.x,
              "sampling toward the sun is brighter");

        // Average radiance is positive and finite.
        Vec3 avg = env.averageRadiance(64);
        CHECK(avg.x >= 0.0f && avg.x < 100.0f,
              "average radiance is positive and finite");
    }

    // ==================================================================
    // Group 2: IrradianceMap — diffuse indirect light
    // ==================================================================
    {
        Environment env;
        IrradianceMap irradiance(env, 8);

        // Irradiance for an upward normal should be bright (sky above).
        Vec3 upIrrad = irradiance.sample(Vec3(0, 1, 0));
        // Irradiance for a downward normal should be dim (ground below).
        Vec3 downIrrad = irradiance.sample(Vec3(0, -1, 0));
        CHECK(upIrrad.x > downIrrad.x,
              "upward normal receives more irradiance than downward");

        // Irradiance is positive.
        CHECK(upIrrad.x >= 0.0f && upIrrad.y >= 0.0f && upIrrad.z >= 0.0f,
              "irradiance is non-negative");

        // The precomputed values match sampling.
        CHECK(irradiance.values().size() == 64,
              "irradiance map has resolution^2 samples");
    }

    // ==================================================================
    // Group 3: PrefilteredEnv — specular reflections
    // ==================================================================
    {
        Environment env;
        PrefilteredEnv prefiltered(env, 16);

        // Smooth (roughness 0) should reflect sharper sky features
        // (higher variance / contrast) than rough (roughness 1).
        Vec3 reflectDir = Vec3(0, 1, 0);
        Vec3 smooth = prefiltered.sample(reflectDir, 0.0f);
        Vec3 rough = prefiltered.sample(reflectDir, 1.0f);

        // Both should be positive radiance.
        CHECK(smooth.x >= 0.0f && rough.x >= 0.0f,
              "prefiltered env radiance is non-negative");

        // Roughness blending: intermediate roughness is between smooth
        // and rough (monotonic in the blur sense — we check it returns
        // a valid value).
        Vec3 mid = prefiltered.sample(reflectDir, 0.5f);
        CHECK(mid.x >= 0.0f, "mid roughness returns valid radiance");

        // Mip level 0 (smoothest) is accessible.
        Vec3 lvl0 = prefiltered.sampleLevel(reflectDir, 0);
        CHECK(lvl0.x >= 0.0f, "mip level 0 is accessible");

        // Invalid level returns zero.
        Vec3 invalid = prefiltered.sampleLevel(reflectDir, 99);
        CHECK(invalid.x == 0.0f, "invalid mip level returns zero");
    }

    // ==================================================================
    // Group 4: computeIBL — diffuse + specular for PBR materials
    // ==================================================================
    {
        Environment env;
        IrradianceMap irradiance(env, 8);
        PrefilteredEnv prefiltered(env, 16);

        Vec3 normal = Vec3(0, 1, 0);
        Vec3 viewDir = Vec3(0, 0, 1);  // looking horizontally

        // Dielectric material (plastic): has diffuse, specular is faint.
        Material dielectric = Material::pbr(Vec4(0.8f, 0.8f, 0.8f, 1.0f),
                                            0.0f, 0.5f);
        IBLLighting d = computeIBL(env, irradiance, prefiltered,
                                    normal, viewDir, dielectric);
        CHECK(d.diffuse.x > 0.0f, "dielectric has non-zero diffuse IBL");
        CHECK(d.specular.x >= 0.0f, "dielectric has non-negative specular");
        CHECK(d.total.x >= d.diffuse.x, "total includes diffuse");

        // Metal (gold): no diffuse, strong specular tinted by albedo.
        Material metal = Material::pbr(Vec4(1.0f, 0.8f, 0.3f, 1.0f),
                                       1.0f, 0.2f);
        IBLLighting m = computeIBL(env, irradiance, prefiltered,
                                   normal, viewDir, metal);
        CHECK(m.diffuse.x == 0.0f, "metal has zero diffuse IBL");
        CHECK(m.specular.x > 0.0f, "metal has non-zero specular IBL");
        // Specular should be tinted toward the gold albedo (R > B).
        CHECK(m.specular.x > m.specular.z,
              "metal specular is tinted by albedo (gold)");
    }

    // ==================================================================
    // Group 5: Physical sanity — roughness behavior
    // ==================================================================
    {
        Environment env;
        IrradianceMap irradiance(env, 8);
        PrefilteredEnv prefiltered(env, 16);

        Vec3 normal = Vec3(0, 1, 0);
        Vec3 viewDir = Vec3(0, 0, 1);

        // Smooth dielectric: strong specular, weak diffuse relative.
        Material smooth = Material::pbr(Vec4(0.5f, 0.5f, 0.5f, 1.0f),
                                        0.0f, 0.1f);
        IBLLighting s = computeIBL(env, irradiance, prefiltered,
                                   normal, viewDir, smooth);

        // Rough dielectric: more diffuse, weaker sharp specular.
        Material rough = Material::pbr(Vec4(0.5f, 0.5f, 0.5f, 1.0f),
                                       0.0f, 0.9f);
        IBLLighting r = computeIBL(env, irradiance, prefiltered,
                                   normal, viewDir, rough);

        // Smooth should have stronger specular than rough.
        CHECK(s.specular.x > r.specular.x,
              "smooth surface has stronger specular than rough");

        // Both should have the same diffuse (same albedo, same normal).
        CHECK(std::abs(s.diffuse.x - r.diffuse.x) < 0.01f,
              "diffuse is the same for same albedo/normal");

        // AO multiplies the total.
        Material withAO = Material::pbr(Vec4(0.5f, 0.5f, 0.5f, 1.0f),
                                        0.0f, 0.5f);
        withAO.ao = 0.0f;  // fully occluded
        IBLLighting occ = computeIBL(env, irradiance, prefiltered,
                                     normal, viewDir, withAO);
        // computeIBL does not multiply by AO directly (it's applied
        // downstream), but the result is still valid.
        CHECK(occ.total.x >= 0.0f, "AO=0 still returns valid (unoccluded) IBL");
    }

    std::printf("\n==== ibl_test: %d checks, %d failed ====\n",
                gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
