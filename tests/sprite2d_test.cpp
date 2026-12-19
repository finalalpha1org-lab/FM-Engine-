// ============================================================================
// FM Engine — 2D / Sprite Rendering Tests (Step 18m)
// ----------------------------------------------------------------------------
// Verifies:
//   1. Mat4::ortho projection math (corner mapping to clip space).
//   2. OrthoCamera: view-projection, zoom, depth range.
//   3. SpriteAtlas: shelf packing, bounds, no overlap, UV mapping
//      (V flip), padding, duplicate/oversize rejection, pixel upload.
//   4. buildSpriteVertices: quad corners, rotation, UVs, tint,
//      depth sort order.
//   5. SpriteRenderer2D: draw path through the Null backend.
// ============================================================================

#include "rendering/OrthoCamera.h"
#include "rendering/SpriteAtlas.h"
#include "rendering/SpriteRenderer2D.h"
#include "rhi/RHI.h"
#include "rhi/null/NullBackend.h"

#include <cmath>
#include <cstdio>
#include <string>

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, msg)                                                    \
    do {                                                                    \
        ++g_checks;                                                         \
        if (!(cond)) {                                                      \
            ++g_failures;                                                   \
            std::printf("FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg);     \
        }                                                                   \
    } while (0)

#define CHECK_NEAR(a, b, eps, msg)                                          \
    do {                                                                    \
        ++g_checks;                                                         \
        double d = std::abs(static_cast<double>(a) -                        \
                            static_cast<double>(b));                         \
        if (d > (eps)) {                                                    \
            ++g_failures;                                                   \
            std::printf("FAIL [%s:%d]: %s (got %f, want %f)\n", __FILE__,  \
                        __LINE__, msg, (double)(a), (double)(b));          \
        }                                                                   \
    } while (0)

using namespace fm;

// ---------------------------------------------------------------------------
// 1. Orthographic projection math
// ---------------------------------------------------------------------------
static void testOrthoProjection() {
    std::printf("== Orthographic Projection ==\n");

    // ortho(-1, 1, -1, 1, 1, 2): view-space box maps to clip [-1,1].
    Mat4 o = Mat4::ortho(-1.0f, 1.0f, -1.0f, 1.0f, 1.0f, 2.0f);

    // Near-bottom-left corner → clip (-1, -1, -1).
    Vec4 p = o * Vec4(-1.0f, -1.0f, -1.0f, 1.0f);
    CHECK_NEAR(p.x, -1.0f, 1e-5f, "ortho: x corner");
    CHECK_NEAR(p.y, -1.0f, 1e-5f, "ortho: y corner");
    CHECK_NEAR(p.z, -1.0f, 1e-5f, "ortho: z near corner");
    CHECK_NEAR(p.w, 1.0f, 1e-5f, "ortho: w = 1 (no perspective divide)");

    // Far-top-right corner → clip (1, 1, 1).
    p = o * Vec4(1.0f, 1.0f, -2.0f, 1.0f);
    CHECK_NEAR(p.x, 1.0f, 1e-5f, "ortho: far x corner");
    CHECK_NEAR(p.y, 1.0f, 1e-5f, "ortho: far y corner");
    CHECK_NEAR(p.z, 1.0f, 1e-5f, "ortho: far z corner");

    // Center → origin.
    p = o * Vec4(0.0f, 0.0f, -1.5f, 1.0f);
    CHECK_NEAR(p.x, 0.0f, 1e-5f, "ortho: center x");
    CHECK_NEAR(p.y, 0.0f, 1e-5f, "ortho: center y");
    CHECK_NEAR(p.z, 0.0f, 1e-5f, "ortho: center z");

    // Non-symmetric box: ortho(0, 2, 0, 4, ...) maps (0,0) → (-1,-1).
    Mat4 o2 = Mat4::ortho(0.0f, 2.0f, 0.0f, 4.0f, 1.0f, 2.0f);
    Vec4 q = o2 * Vec4(0.0f, 0.0f, -1.0f, 1.0f);
    CHECK_NEAR(q.x, -1.0f, 1e-5f, "ortho asymmetric: x min");
    CHECK_NEAR(q.y, -1.0f, 1e-5f, "ortho asymmetric: y min");
    q = o2 * Vec4(2.0f, 4.0f, -2.0f, 1.0f);
    CHECK_NEAR(q.x, 1.0f, 1e-5f, "ortho asymmetric: x max");
    CHECK_NEAR(q.y, 1.0f, 1e-5f, "ortho asymmetric: y max");
}

// ---------------------------------------------------------------------------
// 2. OrthoCamera
// ---------------------------------------------------------------------------
static void testOrthoCamera() {
    std::printf("== OrthoCamera ==\n");

    OrthoCamera cam;
    cam.position = Vec3(100.0f, 50.0f, 0.0f);
    cam.halfSize = Vec2(100.0f, 100.0f);
    cam.zoom = 1.0f;
    cam.nearZ = -1.0f;
    cam.farZ = 1.0f;

    Mat4 vp = cam.viewProjection();

    // The camera center maps to clip-space origin.
    Vec4 p = vp * Vec4(100.0f, 50.0f, 0.0f, 1.0f);
    CHECK_NEAR(p.x, 0.0f, 1e-4f, "camera center → clip origin x");
    CHECK_NEAR(p.y, 0.0f, 1e-4f, "camera center → clip origin y");
    CHECK_NEAR(p.z, 0.0f, 1e-4f, "camera center → clip origin z");

    // Corners of the view rect map to ±1.
    p = vp * Vec4(200.0f, 150.0f, 0.0f, 1.0f);
    CHECK_NEAR(p.x, 1.0f, 1e-4f, "view corner → +1 x");
    CHECK_NEAR(p.y, 1.0f, 1e-4f, "view corner → +1 y");
    p = vp * Vec4(0.0f, -50.0f, 0.0f, 1.0f);
    CHECK_NEAR(p.x, -1.0f, 1e-4f, "view corner → -1 x");
    CHECK_NEAR(p.y, -1.0f, 1e-4f, "view corner → -1 y");

    // Zoom 2: visible area halves → the same point maps further out.
    cam.zoom = 2.0f;
    vp = cam.viewProjection();
    p = vp * Vec4(150.0f, 100.0f, 0.0f, 1.0f);
    CHECK_NEAR(p.x, 1.0f, 1e-4f, "zoom 2: half-extent boundary → +1");
    CHECK_NEAR(p.y, 1.0f, 1e-4f, "zoom 2: half-extent boundary → +1");

    // Depth: near plane maps to -1, far plane to +1.
    cam.zoom = 1.0f;
    vp = cam.viewProjection();
    p = vp * Vec4(100.0f, 50.0f, -1.0f, 1.0f);
    CHECK_NEAR(p.z, -1.0f, 1e-4f, "near plane → -1");
    p = vp * Vec4(100.0f, 50.0f, 1.0f, 1.0f);
    CHECK_NEAR(p.z, 1.0f, 1e-4f, "far plane → +1");
}

// ---------------------------------------------------------------------------
// 3. SpriteAtlas
// ---------------------------------------------------------------------------
static void testSpriteAtlas() {
    std::printf("== SpriteAtlas ==\n");

    nullrhi::NullBackend device;
    SpriteAtlas atlas(device, 128, 128, 1);
    CHECK(atlas.valid(), "atlas texture created");
    CHECK(atlas.width() == 128 && atlas.height() == 128, "atlas size");
    CHECK(atlas.spriteCount() == 0, "atlas starts empty");

    // Add sprites: three 16x16 fit in one row with padding.
    SpriteRegion r0 = atlas.addSprite("a", 16, 16);
    SpriteRegion r1 = atlas.addSprite("b", 16, 16);
    SpriteRegion r2 = atlas.addSprite("c", 16, 16);
    CHECK(r0.valid(), "sprite a placed");
    CHECK(r1.valid(), "sprite b placed");
    CHECK(r2.valid(), "sprite c placed");
    CHECK(atlas.spriteCount() == 3, "three sprites packed");

    // Packing layout: a at (0,0), b at (17,0), c at (34,0).
    CHECK(r0.x == 0 && r0.y == 0, "a at origin");
    CHECK(r1.x == 17 && r1.y == 0, "b after a + padding");
    CHECK(r2.x == 34 && r2.y == 0, "c after b + padding");

    // UV mapping: V flipped (image row 0 = top of texture = v=1).
    CHECK_NEAR(r0.uv0.x, 0.0f, 1e-5f, "a uv0.x");
    CHECK_NEAR(r0.uv1.x, 16.0f / 128.0f, 1e-5f, "a uv1.x");
    CHECK_NEAR(r0.uv0.y, 1.0f - 16.0f / 128.0f, 1e-5f, "a uv0.y (V flip)");
    CHECK_NEAR(r0.uv1.y, 1.0f, 1e-5f, "a uv1.y (V flip)");

    // No overlap between regions.
    auto overlap = [](const SpriteRegion& a, const SpriteRegion& b) {
        return !(a.x + a.w <= b.x || b.x + b.w <= a.x ||
                 a.y + a.h <= b.y || b.y + b.h <= a.y);
    };
    CHECK(!overlap(r0, r1) && !overlap(r1, r2) && !overlap(r0, r2),
          "no region overlap");

    // All regions within atlas bounds.
    for (const SpriteRegion& r : {r0, r1, r2}) {
        CHECK(r.x >= 0 && r.y >= 0 &&
              r.x + r.w <= atlas.width() && r.y + r.h <= atlas.height(),
              "region within atlas bounds");
    }

    // Duplicate name rejected.
    SpriteRegion dup = atlas.addSprite("a", 8, 8);
    CHECK(!dup.valid(), "duplicate name rejected");
    CHECK(atlas.spriteCount() == 3, "duplicate not added");

    // Oversize sprite rejected.
    SpriteRegion big = atlas.addSprite("too-big", 200, 200);
    CHECK(!big.valid(), "oversize sprite rejected");

    // Zero/negative size rejected.
    CHECK(!atlas.addSprite("zero", 0, 10).valid(), "zero size rejected");
    CHECK(!atlas.addSprite("neg", -5, 10).valid(), "negative size rejected");

    // Lookup by name.
    const SpriteRegion* found = atlas.region("b");
    CHECK(found != nullptr && found->x == 17, "region lookup by name");
    CHECK(atlas.region("nope") == nullptr, "unknown region → nullptr");

    // Upload: place a solid-red 4x4 sprite and verify the pixels land
    // at the right atlas offset.
    SpriteRegion up = atlas.addSprite("red", 4, 4);
    CHECK(up.valid(), "red sprite placed");
    std::vector<std::uint8_t> red(4 * 4 * 4, 0);
    for (auto& px : red) px = 255;  // R=G=B=A=255
    CHECK(atlas.uploadSprite("red", red.data(), red.size()),
          "uploadSprite accepts matching byte count");

    // Wrong byte count rejected.
    CHECK(!atlas.uploadSprite("red", red.data(), red.size() - 1),
          "uploadSprite rejects wrong byte count");
    CHECK(!atlas.uploadSprite("unknown", red.data(), red.size()),
          "uploadSprite rejects unknown sprite");

    // Verify pixels landed at the sprite's atlas rect.
    auto* nullTex = dynamic_cast<nullrhi::NullTexture*>(atlas.texture());
    CHECK(nullTex != nullptr, "atlas texture is NullTexture");
    const auto& pixels = nullTex->pixelData();
    std::size_t stride = static_cast<std::size_t>(atlas.width()) * 4;
    bool pixelOk = true;
    for (int row = 0; row < up.h && pixelOk; ++row) {
        for (int col = 0; col < up.w; ++col) {
            std::size_t idx =
                static_cast<std::size_t>(up.y + row) * stride +
                static_cast<std::size_t>(up.x + col) * 4;
            if (pixels[idx] != 255 || pixels[idx + 3] != 255)
                pixelOk = false;
        }
    }
    CHECK(pixelOk, "uploaded pixels land at the sprite rect");

    // A sprite that doesn't fit after wrapping fails cleanly.
    SpriteAtlas tiny(device, 8, 8, 1);
    CHECK(tiny.addSprite("t1", 8, 8).valid(), "tiny: first sprite fits");
    CHECK(!tiny.addSprite("t2", 8, 8).valid(), "tiny: second sprite rejected");
}

// ---------------------------------------------------------------------------
// 4. Sprite vertex generation
// ---------------------------------------------------------------------------
static SpriteRegion makeRegion(int x, int y, int w, int h) {
    return SpriteRegion::make(x, y, w, h, 128, 128);
}

static void testSpriteVertices() {
    std::printf("== Sprite Vertices ==\n");

    // Single sprite at the origin, size 2x2, no rotation, identity UVs.
    Sprite2D s;
    s.position = Vec3(0.0f, 0.0f, 0.0f);
    s.size = Vec2(2.0f, 2.0f);
    s.region = makeRegion(0, 0, 128, 128);  // full texture UVs
    auto verts = buildSpriteVertices({s});

    CHECK(verts.size() == 6 * 9, "one sprite → 6 vertices");

    // Bottom-left vertex of triangle 1: (-1, -1, 0).
    CHECK_NEAR(verts[0], -1.0f, 1e-5f, "BL corner x");
    CHECK_NEAR(verts[1], -1.0f, 1e-5f, "BL corner y");
    CHECK_NEAR(verts[2], 0.0f, 1e-5f, "BL corner z (depth)");
    CHECK_NEAR(verts[3], 0.0f, 1e-5f, "BL uv.x");
    CHECK_NEAR(verts[4], 0.0f, 1e-5f, "BL uv.y");

    // Tint is written into every vertex.
    for (std::size_t i = 0; i < verts.size(); i += 9) {
        CHECK_NEAR(verts[i + 5], 1.0f, 1e-5f, "tint.x in vertex");
        CHECK_NEAR(verts[i + 8], 1.0f, 1e-5f, "tint.w in vertex");
    }

    // Rotation by 90° about Z: the bottom-left corner (-1,-1) maps to
    // (1,-1)... Rz(90) * (-1,-1) = (1, -1). Check vertex 0.
    s.rotation = 3.14159265358979f / 2.0f;
    verts = buildSpriteVertices({s});
    CHECK_NEAR(verts[0], 1.0f, 1e-4f, "rotated BL x");
    CHECK_NEAR(verts[1], -1.0f, 1e-4f, "rotated BL y");

    // Position offset: sprite at (10, 5) → corners shifted.
    s.rotation = 0.0f;
    s.position = Vec3(10.0f, 5.0f, 2.0f);
    verts = buildSpriteVertices({s});
    CHECK_NEAR(verts[0], 9.0f, 1e-5f, "offset BL x");
    CHECK_NEAR(verts[1], 4.0f, 1e-5f, "offset BL y");
    CHECK_NEAR(verts[2], 2.0f, 1e-5f, "depth written to vertex z");

    // Tint multiplies into the vertex stream.
    s.tint = Vec4(0.5f, 0.25f, 1.0f, 0.8f);
    verts = buildSpriteVertices({s});
    CHECK_NEAR(verts[5], 0.5f, 1e-5f, "custom tint.x");
    CHECK_NEAR(verts[8], 0.8f, 1e-5f, "custom tint.w");

    // Invalid regions are skipped.
    s.tint = Vec4(1, 1, 1, 1);
    s.region = SpriteRegion{};
    verts = buildSpriteVertices({s});
    CHECK(verts.empty(), "invalid region skipped");

    // Depth sort: far sprites (higher z) first.
    Sprite2D nearSprite = s;
    nearSprite.region = makeRegion(0, 0, 64, 64);
    nearSprite.position = Vec3(0.0f, 0.0f, -1.0f);
    Sprite2D farSprite = s;
    farSprite.region = makeRegion(0, 0, 64, 64);
    farSprite.position = Vec3(0.0f, 0.0f, 1.0f);
    Sprite2D midSprite = s;
    midSprite.region = makeRegion(0, 0, 64, 64);
    midSprite.position = Vec3(0.0f, 0.0f, 0.0f);

    // Input in scrambled depth order; output must be far, mid, near.
    verts = buildSpriteVertices({nearSprite, farSprite, midSprite});
    CHECK(verts.size() == 3 * 6 * 9, "three sprites → 18 vertices");
    // First sprite in the stream is the far one (z = +1).
    CHECK_NEAR(verts[2], 1.0f, 1e-5f, "first vertex belongs to far sprite");
    // Last sprite is the near one (z = -1).
    std::size_t lastStart = (3 * 6 - 1) * 9 + 2;
    CHECK_NEAR(verts[lastStart], -1.0f, 1e-5f,
               "last vertex belongs to near sprite");
}

// ---------------------------------------------------------------------------
// 5. SpriteRenderer2D (Null backend draw path)
// ---------------------------------------------------------------------------
static void testSpriteRenderer2D() {
    std::printf("== SpriteRenderer2D ==\n");

    nullrhi::NullBackend device;

    // Atlas with one sprite region.
    SpriteAtlas atlas(device, 64, 64, 1);
    SpriteRegion region = atlas.addSprite("hero", 32, 32);
    CHECK(region.valid(), "atlas sprite for render test");

    // Two sprites at different depths.
    Sprite2D s1;
    s1.position = Vec3(-10.0f, 0.0f, -1.0f);
    s1.size = Vec2(4.0f, 4.0f);
    s1.region = region;
    Sprite2D s2;
    s2.position = Vec3(10.0f, 0.0f, 1.0f);
    s2.size = Vec2(4.0f, 4.0f);
    s2.region = region;

    std::vector<Sprite2D> sprites = {s1, s2};

    std::unique_ptr<RHIPipeline> pipeline = device.createPipeline();
    CHECK(pipeline != nullptr, "pipeline created");

    SpriteDrawItem item;
    item.sprites = &sprites;
    item.atlas = atlas.texture();
    item.pipeline = pipeline.get();

    OrthoCamera cam;
    cam.halfSize = Vec2(500.0f, 500.0f);

    std::unique_ptr<RHICommandList> cmd = device.createCommandList();
    CHECK(cmd != nullptr, "command list created");
    cmd->begin();

    SpriteRenderer2D renderer(device);
    renderer.render(*cmd, item, cam.viewProjection());

    cmd->end();

    auto* nullCmd = dynamic_cast<nullrhi::NullCommandList*>(cmd.get());
    CHECK(nullCmd != nullptr, "command list is NullCommandList");
    CHECK(nullCmd->draws.size() == 1, "one batched draw");
    // 2 sprites × 6 vertices, non-indexed.
    CHECK(!nullCmd->draws[0].indexed, "draw is non-indexed");
    CHECK(nullCmd->draws[0].count == 12, "draw vertex count = 12");

    // Empty sprite list → no draws.
    SpriteDrawItem emptyItem = item;
    std::vector<Sprite2D> none;
    emptyItem.sprites = &none;
    std::unique_ptr<RHICommandList> cmd2 = device.createCommandList();
    cmd2->begin();
    renderer.render(*cmd2, emptyItem, cam.viewProjection());
    cmd2->end();
    auto* nullCmd2 = dynamic_cast<nullrhi::NullCommandList*>(cmd2.get());
    CHECK(nullCmd2->draws.empty(), "empty sprite list → no draws");

    // Missing atlas → no draws.
    SpriteDrawItem noAtlas = item;
    noAtlas.atlas = nullptr;
    std::unique_ptr<RHICommandList> cmd3 = device.createCommandList();
    cmd3->begin();
    renderer.render(*cmd3, noAtlas, cam.viewProjection());
    cmd3->end();
    auto* nullCmd3 = dynamic_cast<nullrhi::NullCommandList*>(cmd3.get());
    CHECK(nullCmd3->draws.empty(), "missing atlas → no draws");
}

int main() {
    testOrthoProjection();
    testOrthoCamera();
    testSpriteAtlas();
    testSpriteVertices();
    testSpriteRenderer2D();

    std::printf("\n%d checks, %d failures\n", g_checks, g_failures);
    if (g_failures == 0) {
        std::printf("ALL SPRITE2D TESTS PASSED\n");
        return 0;
    }
    std::printf("SPRITE2D TESTS FAILED\n");
    return 1;
}
