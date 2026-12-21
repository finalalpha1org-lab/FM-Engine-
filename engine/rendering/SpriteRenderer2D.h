// ============================================================================
// FM Engine — 2D Sprite Renderer (Step 18m)
// ----------------------------------------------------------------------------
// Renders 2D sprites (quads with a texture region, size, rotation and
// tint) through the RHI with an orthographic camera.
//
//   - Sprites are sorted by depth (painter's algorithm: far sprites
//     first) so overlapping sprites composite back-to-front.
//   - Every sprite's quad is generated on the CPU (world-space
//     corners from position/size/rotation, UVs from the atlas region,
//     vertex color from the tint), packed into one vertex buffer and
//     drawn in a single non-indexed draw call. This keeps the pipeline
//     complete and testable headless (Null backend); a GPU-instanced
//     variant can later reuse the same sort + quad math.
//
// Vertex layout (32 bytes per vertex, matching the engine's default
// mesh layout): position (3) + uv (2) + tint (4) floats.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rhi/RHI.h"
#include "SpriteAtlas.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace fm {

// One drawable 2D sprite.
struct Sprite2D {
    Vec3 position{0.0f, 0.0f, 0.0f};  // world-space center
    Vec2 size{1.0f, 1.0f};            // world-space quad size
    float rotation = 0.0f;            // radians about the Z axis
    Vec4 tint{1.0f, 1.0f, 1.0f, 1.0f};  // vertex color
    SpriteRegion region;               // atlas UV rect

    float depth() const { return position.z; }
};

// One 2D sprite draw: geometry + atlas texture + pipeline state.
struct SpriteDrawItem {
    const std::vector<Sprite2D>* sprites = nullptr;
    RHITexture* atlas = nullptr;
    RHIPipeline* pipeline = nullptr;
    Material material;
};

// Generates the vertex stream for `sprites`, sorted back-to-front by
// depth (painter's algorithm). Output is 6 vertices per sprite (two
// triangles), interleaved as position(3) + uv(2) + tint(4).
std::vector<float> buildSpriteVertices(const std::vector<Sprite2D>& sprites);

// Renders a batch of 2D sprites through the RHI.
class SpriteRenderer2D {
public:
    explicit SpriteRenderer2D(RHIDevice& device) : device_(device) {}

    void render(RHICommandList& cmd, const SpriteDrawItem& item,
                const Mat4& viewProjection) {
        if (!item.sprites || !item.atlas || !item.pipeline ||
            item.sprites->empty())
            return;

        // buildSpriteVertices handles the back-to-front depth sort
        // (painter's algorithm) internally.
        std::vector<float> vertices = buildSpriteVertices(*item.sprites);
        if (vertices.empty())
            return;

        std::vector<std::uint8_t> bytes(vertices.size() * sizeof(float), 0);
        std::memcpy(bytes.data(), vertices.data(), bytes.size());

        std::unique_ptr<RHIBuffer> vertexBuffer =
            device_.createBuffer(bytes.size());
        if (!vertexBuffer)
            return;
        vertexBuffer->upload(bytes.data(), bytes.size());

        item.pipeline->setViewProjection(viewProjection);
        item.pipeline->setMaterial(item.material);
        cmd.setPipeline(item.pipeline);
        cmd.setTexture(item.atlas, 0);
        cmd.setVertexBuffer(vertexBuffer.get(), 0);
        cmd.draw(static_cast<std::uint32_t>(vertices.size() / 9));
    }

private:
    RHIDevice& device_;
};

} // namespace fm
