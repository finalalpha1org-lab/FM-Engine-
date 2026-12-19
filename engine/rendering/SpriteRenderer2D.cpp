// ============================================================================
// FM Engine — 2D Sprite vertex generation (implementation)
// ============================================================================

#include "rendering/SpriteRenderer2D.h"

namespace fm {

std::vector<float> buildSpriteVertices(const std::vector<Sprite2D>& sprites) {
    // Painter's algorithm: back-to-front depth sort (higher z =
    // further away = drawn first) so overlapping sprites composite
    // correctly.
    std::vector<Sprite2D> sorted = sprites;
    std::stable_sort(sorted.begin(), sorted.end(),
                     [](const Sprite2D& a, const Sprite2D& b) {
                         return a.depth() > b.depth();
                     });

    std::vector<float> out;
    out.reserve(sorted.size() * 6 * 9);

    for (const Sprite2D& s : sorted) {
        if (!s.region.valid() || s.size.x <= 0.0f || s.size.y <= 0.0f)
            continue;

        // Local quad corners (centered on the origin, before rotation).
        const float hw = s.size.x * 0.5f;
        const float hh = s.size.y * 0.5f;
        // Rotation about Z (2D sprite rotation).
        const float c = std::cos(s.rotation);
        const float sn = std::sin(s.rotation);

        // Rotate each local corner about Z, then translate to the
        // sprite's world position:  new = position + Rz * corner.
        auto rotate = [&](float x, float y) {
            return Vec3(s.position.x + (x * c - y * sn),
                        s.position.y + (x * sn + y * c), s.depth());
        };
        // Four corners: bottom-left, bottom-right, top-right, top-left.
        Vec3 corners[4] = {rotate(-hw, -hh), rotate(hw, -hh),
                           rotate(hw, hh), rotate(-hw, hh)};

        // UVs: uv0 = bottom-left, uv1 = top-right.
        Vec2 uvBL = s.region.uv0;
        Vec2 uvTR = s.region.uv1;

        // Triangle 1: BL, BR, TR. Triangle 2: BL, TR, TL.
        struct V {
            Vec3 p;
            Vec2 uv;
        };
        V vs[4] = {{corners[0], uvBL}, {corners[1], Vec2(uvTR.x, uvBL.y)},
                   {corners[2], uvTR}, {corners[3], Vec2(uvBL.x, uvTR.y)}};

        const int order[6] = {0, 1, 2, 0, 2, 3};
        for (int i = 0; i < 6; ++i) {
            const V& v = vs[order[i]];
            out.push_back(v.p.x);
            out.push_back(v.p.y);
            out.push_back(v.p.z);
            out.push_back(v.uv.x);
            out.push_back(v.uv.y);
            out.push_back(s.tint.x);
            out.push_back(s.tint.y);
            out.push_back(s.tint.z);
            out.push_back(s.tint.w);
        }
    }
    return out;
}

} // namespace fm
