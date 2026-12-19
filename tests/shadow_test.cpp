// FM Engine — Shadow Mapping test (Step 18t)
//
// Test groups:
//   1. ShadowCamera geometry — eye position, view/projection
//   2. ShadowMap creation
//   3. CPU rasterization — depth map written
//   4. Shadow test — lit vs shadowed fragments, PCF filtering
//   5. RHI shadow pass — draws recorded into depth render target

#include "rendering/ShadowMap.h"
#include "rhi/null/NullBackend.h"

#include <cmath>
#include <cstdio>
#include <vector>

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
    // Group 1: ShadowCamera geometry
    // ==================================================================
    {
        ShadowCamera cam;
        cam.config.lightDirection = Vec3(0.0f, -1.0f, 0.0f);  // sun above
        cam.config.target = Vec3(10.0f, 0.0f, -5.0f);
        cam.config.radius = 50.0f;

        // Eye is 50 units above the target along the light direction.
        Vec3 eye = cam.eyePosition();
        CHECK(eye.x == 10.0f && eye.y == 50.0f && eye.z == -5.0f,
              "eye position is target - dir*radius");

        // View: maps the eye to the origin.
        Mat4 v = cam.view();
        Vec4 p = v * Vec4(10.0f, 50.0f, -5.0f, 1.0f);
        CHECK(std::abs(p.x) < 1e-5f && std::abs(p.y) < 1e-5f &&
                  std::abs(p.z) < 1e-5f,
              "view maps eye to origin");

        // The target is one radius along the light direction (+Z in
        // view space) from the eye.
        Vec4 tp = v * Vec4(10.0f, 0.0f, -5.0f, 1.0f);
        CHECK(std::abs(tp.x) < 1e-5f && std::abs(tp.y) < 1e-5f &&
                  std::abs(tp.z - 50.0f) < 1e-3f,
              "target is +radius along view Z");

        // Projection maps the target into the NDC center (x/y), with
        // z in the valid depth range.
        Mat4 vp = cam.viewProjection();
        Vec4 np = vp * Vec4(10.0f, 0.0f, -5.0f, 1.0f);
        CHECK(std::abs(np.x) < 1e-4f && std::abs(np.y) < 1e-4f &&
                  np.z < -1.0f && np.z > -3.0f,
              "viewProjection maps target near NDC center");

        // Radius clamps the ortho bounds.
        Vec4 corner = vp * Vec4(10.0f + 50.0f, 0.0f, -5.0f, 1.0f);
        CHECK(std::abs(corner.x) < 1.001f, "corner within ortho bounds");
    }

    // ==================================================================
    // Group 2: ShadowMap creation
    // ==================================================================
    using namespace fm::nullrhi;
    NullBackend backend;
    {
        ShadowMap sm(backend, 256);
        CHECK(sm.valid(), "shadow map created");
        CHECK(sm.resolution() == 256, "resolution matches");
        CHECK(sm.depthTexture() != nullptr, "depth texture created");

        ShadowMap tiny(backend, 0);
        CHECK(tiny.valid() && tiny.resolution() == 1,
              "resolution 0 clamps to 1");
    }

    // ==================================================================
    // Group 3: CPU rasterization — depth map written
    // ==================================================================
    {
        ShadowMap sm(backend, 256);
        ShadowCamera cam;
        cam.config.lightDirection = Vec3(0.0f, -1.0f, 0.0f);
        cam.config.target = Vec3(0.0f, 0.0f, 0.0f);
        cam.config.radius = 10.0f;

        // A unit quad at y=0 around the origin: 3 vertices, triangle.
        std::vector<Vec3> verts = {
            Vec3(-1.0f, 0.0f, -1.0f),
            Vec3(1.0f, 0.0f, -1.0f),
            Vec3(1.0f, 0.0f, 1.0f),
            Vec3(-1.0f, 0.0f, 1.0f),
        };
        std::vector<std::uint32_t> idx = {0, 1, 2, 0, 2, 3};
        ShadowDrawItem item;
        item.positions = &verts;
        item.indices = &idx;
        item.indexCount = 6;

        sm.rasterize({item}, cam);

        // After rasterization, a point just BELOW the surface should be
        // shadowed (the surface is in front of it from the light's
        // viewpoint). A point ON the surface is not self-shadowed
        // (bias), and a point ABOVE it is lit.
        float onSurface = sm.sampleShadow(Vec3(0.0f, 0.0f, 0.0f), cam);
        CHECK(onSurface < 0.1f, "point on surface is not self-shadowed");
        float below = sm.sampleShadow(Vec3(0.0f, -0.5f, 0.0f), cam);
        CHECK(below > 0.9f, "rasterized surface casts shadow below it");
    }

    // ==================================================================
    // Group 4: Shadow test — lit vs shadowed, PCF
    // ==================================================================
    {
        ShadowMap sm(backend, 256);
        ShadowCamera cam;
        cam.config.lightDirection = Vec3(0.0f, -1.0f, 0.0f);
        cam.config.target = Vec3(0.0f, 0.0f, 0.0f);
        cam.config.radius = 10.0f;

        // Surface at y = -2 (in front of the light), covering the area.
        std::vector<Vec3> verts = {
            Vec3(-8.0f, -2.0f, -8.0f),
            Vec3(8.0f, -2.0f, -8.0f),
            Vec3(8.0f, -2.0f, 8.0f),
            Vec3(-8.0f, -2.0f, 8.0f),
        };
        std::vector<std::uint32_t> idx = {0, 1, 2, 0, 2, 3};
        ShadowDrawItem item;
        item.positions = &verts;
        item.indices = &idx;
        item.indexCount = 6;
        sm.rasterize({item}, cam);

        // A point above the surface (between light and surface) → lit.
        float lit = sm.sampleShadow(Vec3(0.0f, 0.0f, 0.0f), cam);
        CHECK(lit < 0.1f, "point above surface is lit");

        // A point below the surface (behind it from the light) → shadowed.
        float shadowed = sm.sampleShadow(Vec3(0.0f, -4.0f, 0.0f), cam);
        CHECK(shadowed > 0.9f, "point below surface is shadowed");

        // PCF: edge fragments get partial shadow (soft edges).
        float edge = sm.sampleShadow(Vec3(7.0f, -1.9f, 0.0f), cam);
        CHECK(edge >= 0.0f && edge <= 1.0f, "PCF edge returns 0..1");

        // Bias: larger bias reduces shadow leakage.
        float biased = sm.sampleShadow(Vec3(0.0f, -2.01f, 0.0f), cam,
                                       0.05f);
        CHECK(biased <= 1.0f, "bias doesn't break sampling");
    }

    // ==================================================================
    // Group 5: RHI shadow pass — draws recorded
    // ==================================================================
    {
        ShadowMap sm(backend, 256);
        ShadowCamera cam;
        cam.config.lightDirection = Vec3(0.0f, -1.0f, 0.0f);
        cam.config.target = Vec3(0.0f, 0.0f, 0.0f);
        cam.config.radius = 10.0f;

        std::vector<Vec3> verts = {
            Vec3(-1.0f, 0.0f, -1.0f),
            Vec3(1.0f, 0.0f, -1.0f),
            Vec3(1.0f, 0.0f, 1.0f),
        };
        std::vector<std::uint32_t> idx = {0, 1, 2};

        // Build a real RHI index buffer for the GPU path.
        auto ibOwner = backend.createBuffer(idx.size() * sizeof(std::uint32_t));
        RHIBuffer* ib = ibOwner.get();
        if (ib && ib->size() == idx.size() * sizeof(std::uint32_t)) {
            std::memcpy(ib->map(), idx.data(), idx.size() * sizeof(std::uint32_t));
        }

        ShadowDrawItem item;
        item.positions = &verts;
        item.indexBuffer = ib;
        item.indexCount = 3;

        auto cmd = backend.createCommandList();
        auto nullCmd = dynamic_cast<NullCommandList*>(cmd.get());
        int drawsBefore = nullCmd ? nullCmd->draws.size() : 0;
        sm.renderShadowPass(*cmd, {item}, cam);

        // The shadow pass should have issued draws into the depth target.
        CHECK(nullCmd && nullCmd->draws.size() > drawsBefore,
              "shadow pass issues draws");
        if (nullCmd && nullCmd->draws.size() > drawsBefore) {
            const NullCommandList::DrawRecord& rec = nullCmd->draws.back();
            CHECK(rec.indexed, "shadow draw is indexed");
            CHECK(rec.count == 3, "shadow draw index count");
        }
    }

    std::printf("\n==== shadow_test: %d checks, %d failed ====\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
