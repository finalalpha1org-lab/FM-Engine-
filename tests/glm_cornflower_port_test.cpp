// glm_cornflower_port_test.cpp — Tests for open-source ports:
// glm (math library, MIT) + Cornflower (shader/material system, MIT).

#include "math/GLM.h"
#include "material/Cornflower.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

static int g_pass = 0, g_fail = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while (0)

#define CHECK_NEAR(a, b, eps) \
    do { \
        float _a = (a), _b = (b); \
        if (std::fabs(_a - _b) < (eps)) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s ~= %s (got %f, expected %f, line %d)\n", \
                        #a, #b, _a, _b, __LINE__); } \
    } while (0)

int main() {
    std::printf("=== glm + Cornflower Port Tests ===\n");

    // ===================== GLM: vec2 =====================
    std::printf("\n-- GLM: vec2 --\n");
    {
        glm::vec2 a(3.0f, 4.0f);
        glm::vec2 b(1.0f, 2.0f);

        CHECK_NEAR(glm::dot(a, b), 11.0f, 0.001f);
        CHECK_NEAR(a.length(), 5.0f, 0.001f);
        CHECK_NEAR(a.lengthSq(), 25.0f, 0.001f);

        glm::vec2 n = glm::normalize(a);
        CHECK_NEAR(n.length(), 1.0f, 0.001f);

        glm::vec2 s = a + b;
        CHECK_NEAR(s.x, 4.0f, 0.001f);
        CHECK_NEAR(s.y, 6.0f, 0.001f);

        glm::vec2 d = a - b;
        CHECK_NEAR(d.x, 2.0f, 0.001f);
        CHECK_NEAR(d.y, 2.0f, 0.001f);

        glm::vec2 sc = a * 2.0f;
        CHECK_NEAR(sc.x, 6.0f, 0.001f);
        CHECK_NEAR(sc.y, 8.0f, 0.001f);

        glm::vec2 lc = a * b;
        CHECK_NEAR(lc.x, 3.0f, 0.001f);
        CHECK_NEAR(lc.y, 8.0f, 0.001f);

        glm::vec2 lerp = glm::lerp(a, b, 0.5f);
        CHECK_NEAR(lerp.x, 2.0f, 0.001f);
        CHECK_NEAR(lerp.y, 3.0f, 0.001f);

        glm::vec2 mx = glm::max(a, b);
        CHECK_NEAR(mx.x, 3.0f, 0.001f);
        CHECK_NEAR(mx.y, 4.0f, 0.001f);

        glm::vec2 mn = glm::min(a, b);
        CHECK_NEAR(mn.x, 1.0f, 0.001f);
        CHECK_NEAR(mn.y, 2.0f, 0.001f);

        glm::vec2 cl = glm::clamp(a, glm::vec2(0, 0), glm::vec2(2, 2));
        CHECK_NEAR(cl.x, 2.0f, 0.001f);
        CHECK_NEAR(cl.y, 2.0f, 0.001f);
    }

    // ===================== GLM: vec3 =====================
    std::printf("\n-- GLM: vec3 --\n");
    {
        glm::vec3 a(1.0f, 2.0f, 3.0f);
        glm::vec3 b(4.0f, 5.0f, 6.0f);

        CHECK_NEAR(glm::dot(a, b), 32.0f, 0.001f);  // 4+10+18

        glm::vec3 c = glm::cross(a, b);
        // cross = (2*6-3*5, 3*4-1*6, 1*5-2*4) = (-3, 6, -3)
        CHECK_NEAR(c.x, -3.0f, 0.001f);
        CHECK_NEAR(c.y, 6.0f, 0.001f);
        CHECK_NEAR(c.z, -3.0f, 0.001f);

        CHECK_NEAR(glm::length(a), std::sqrt(14.0f), 0.001f);
        CHECK_NEAR(glm::lengthSq(a), 14.0f, 0.001f);

        glm::vec3 n = glm::normalize(a);
        CHECK_NEAR(n.length(), 1.0f, 0.001f);

        glm::vec3 r = glm::reflect(a, glm::vec3(0.0f, 1.0f, 0.0f));
        CHECK_NEAR(r.x, 1.0f, 0.001f);
        CHECK_NEAR(r.y, -2.0f, 0.001f);
        CHECK_NEAR(r.z, 3.0f, 0.001f);

        glm::vec3 lerp = glm::lerp(a, b, 0.5f);
        CHECK_NEAR(lerp.x, 2.5f, 0.001f);
        CHECK_NEAR(lerp.y, 3.5f, 0.001f);
        CHECK_NEAR(lerp.z, 4.5f, 0.001f);

        float ang = glm::angle(a, b);
        CHECK(ang >= 0.0f);

        float dist = glm::distance(a, b);
        CHECK_NEAR(dist, std::sqrt(27.0f), 0.001f);  // sqrt(3^2+3^2+3^2)

        // Swizzle access
        CHECK_NEAR(a[0], 1.0f, 0.001f);
        CHECK_NEAR(a[1], 2.0f, 0.001f);
        CHECK_NEAR(a[2], 3.0f, 0.001f);
    }

    // ===================== GLM: vec4 =====================
    std::printf("\n-- GLM: vec4 --\n");
    {
        glm::vec4 a(1.0f, 2.0f, 3.0f, 4.0f);
        glm::vec4 b(2.0f, 3.0f, 4.0f, 5.0f);

        CHECK_NEAR(glm::dot(a, b), 40.0f, 0.001f);  // 2+6+12+20
        CHECK_NEAR(a.length(), std::sqrt(30.0f), 0.001f);
        CHECK_NEAR(a.lengthSq(), 30.0f, 0.001f);

        glm::vec4 n = glm::normalize(a);
        CHECK_NEAR(n.length(), 1.0f, 0.001f);

        glm::vec4 mix = glm::mix(a, b, 0.5f);
        CHECK_NEAR(mix.x, 1.5f, 0.001f);
        CHECK_NEAR(mix.y, 2.5f, 0.001f);
        CHECK_NEAR(mix.z, 3.5f, 0.001f);
        CHECK_NEAR(mix.w, 4.5f, 0.001f);

        glm::vec4 cl = glm::clamp(a, glm::vec4(0,0,0,0), glm::vec4(2,2,2,2));
        CHECK_NEAR(cl.x, 1.0f, 0.001f);
        CHECK_NEAR(cl.y, 2.0f, 0.001f);
        CHECK_NEAR(cl.z, 2.0f, 0.001f);
        CHECK_NEAR(cl.w, 2.0f, 0.001f);
    }

    // ===================== GLM: mat4 =====================
    std::printf("\n-- GLM: mat4 --\n");
    {
        glm::mat4 identity = glm::mat4::identity();
        CHECK_NEAR(identity.m[0][0], 1.0f, 0.001f);
        CHECK_NEAR(identity.m[1][1], 1.0f, 0.001f);
        CHECK_NEAR(identity.m[2][2], 1.0f, 0.001f);
        CHECK_NEAR(identity.m[3][3], 1.0f, 0.001f);

        // Translation
        glm::mat4 trans = glm::mat4::translation(glm::vec3(5.0f, 10.0f, 15.0f));
        glm::vec3 t = trans * glm::vec3(1.0f, 2.0f, 3.0f);
        CHECK_NEAR(t.x, 6.0f, 0.001f);
        CHECK_NEAR(t.y, 12.0f, 0.001f);
        CHECK_NEAR(t.z, 18.0f, 0.001f);

        // Scale
        glm::mat4 sc = glm::mat4::scale(glm::vec3(2.0f, 3.0f, 4.0f));
        glm::vec3 s = sc * glm::vec3(1.0f, 1.0f, 1.0f);
        CHECK_NEAR(s.x, 2.0f, 0.001f);
        CHECK_NEAR(s.y, 3.0f, 0.001f);
        CHECK_NEAR(s.z, 4.0f, 0.001f);

        // Multiply: T * S
        glm::mat4 combined = trans * sc;
        glm::vec3 r = combined * glm::vec3(1.0f, 1.0f, 1.0f);
        CHECK_NEAR(r.x, 7.0f, 0.001f);
        CHECK_NEAR(r.y, 13.0f, 0.001f);
        CHECK_NEAR(r.z, 19.0f, 0.001f);

        // Determinant of identity = 1
        CHECK_NEAR(identity.determinant(), 1.0f, 0.001f);

        // Inverse of identity = identity
        glm::mat4 invI = identity.inverse();
        CHECK_NEAR(invI.m[0][0], 1.0f, 0.001f);
        CHECK_NEAR(invI.m[1][1], 1.0f, 0.001f);
        CHECK_NEAR(invI.m[3][3], 1.0f, 0.001f);

        // Inverse of translation
        glm::mat4 invT = trans.inverse();
        glm::vec3 back = invT * glm::vec3(6.0f, 12.0f, 18.0f);
        CHECK_NEAR(back.x, 1.0f, 0.001f);
        CHECK_NEAR(back.y, 2.0f, 0.001f);
        CHECK_NEAR(back.z, 3.0f, 0.001f);

        // Inverse of scale
        glm::mat4 invS = sc.inverse();
        glm::vec3 backS = invS * glm::vec3(2.0f, 3.0f, 4.0f);
        CHECK_NEAR(backS.x, 1.0f, 0.001f);
        CHECK_NEAR(backS.y, 1.0f, 0.001f);
        CHECK_NEAR(backS.z, 1.0f, 0.001f);

        // Transpose of identity = identity
        glm::mat4 trI = identity.transpose();
        CHECK_NEAR(trI.m[0][0], 1.0f, 0.001f);
        CHECK_NEAR(trI.m[3][3], 1.0f, 0.001f);

        // getTranslation / getScale
        glm::vec3 gt = combined.getTranslation();
        CHECK_NEAR(gt.x, 5.0f, 0.001f);
        CHECK_NEAR(gt.y, 10.0f, 0.001f);
        CHECK_NEAR(gt.z, 15.0f, 0.001f);

        glm::vec3 gs = combined.getScale();
        CHECK_NEAR(gs.x, 2.0f, 0.001f);
        CHECK_NEAR(gs.y, 3.0f, 0.001f);
        CHECK_NEAR(gs.z, 4.0f, 0.001f);
    }

    // ===================== GLM: mat4 perspective/lookAt/ortho =====================
    std::printf("\n-- GLM: mat4 Projections --\n");
    {
        // Perspective: transform a point in front of camera
        glm::mat4 proj = glm::mat4::perspective(
            glm::radians(90.0f), 1.0f, 0.1f, 100.0f);
        // Point at origin looking down -Z (camera looks down -Z by default)
        // With 90° fov and near=0.1, far=100, a point at (0,0,-1) should
        // be inside the frustum.
        glm::vec4 clip = proj * glm::vec4(0.0f, 0.0f, -1.0f, 1.0f);
        // After perspective divide: w = -z = 1
        CHECK(clip.w > 0.0f);
        CHECK(std::abs(clip.x) <= 1.0f);
        CHECK(std::abs(clip.y) <= 1.0f);

        // Ortho: 2D transform. ortho(0,800,600,0) maps (0,0)->(-1,1),
        // (800,600)->(1,-1). Center (400,300) -> (0,0).
        glm::mat4 ortho = glm::mat4::ortho(0.0f, 800.0f, 600.0f, 0.0f, -1.0f, 1.0f);
        glm::vec3 p = ortho * glm::vec3(400.0f, 300.0f, 0.0f);
        CHECK(std::abs(p.x) < 0.01f);
        CHECK(std::abs(p.y) < 0.01f);

        // LookAt: view matrix
        glm::mat4 view = glm::mat4::lookAt(
            glm::vec3(0.0f, 0.0f, 5.0f),
            glm::vec3(0.0f, 0.0f, 0.0f),
            glm::vec3(0.0f, 1.0f, 0.0f));
        // Camera at (0,0,5) looking at origin: origin should be at -Z in view space
        glm::vec3 originView = view * glm::vec3(0.0f, 0.0f, 0.0f);
        CHECK_NEAR(originView.z, -5.0f, 0.001f);
    }

    // ===================== GLM: quat =====================
    std::printf("\n-- GLM: quat --\n");
    {
        glm::quat id = glm::quat::identity();
        CHECK_NEAR(id.w, 1.0f, 0.001f);

        // 90° rotation around Y
        glm::quat rot = glm::quat::fromAxisAngle(glm::vec3(0.0f, 1.0f, 0.0f),
                                                 glm::radians(90.0f));
        CHECK_NEAR(rot.w, std::cos(glm::radians(45.0f)), 0.001f);

        // Rotate vector: (1,0,0) rotated 90° around Y -> (0,0,-1)
        glm::vec3 v = rot.rotate(glm::vec3(1.0f, 0.0f, 0.0f));
        CHECK_NEAR(v.x, 0.0f, 0.001f);
        CHECK_NEAR(v.y, 0.0f, 0.001f);
        CHECK_NEAR(v.z, -1.0f, 0.001f);

        // Quaternion multiply: rot * rot = 180° rotation
        glm::quat rot2 = rot * rot;
        glm::vec3 v2 = rot2.rotate(glm::vec3(1.0f, 0.0f, 0.0f));
        CHECK_NEAR(v2.x, -1.0f, 0.001f);
        CHECK_NEAR(v2.y, 0.0f, 0.001f);
        CHECK_NEAR(v2.z, 0.0f, 0.001f);

        // Slerp from identity to rot at t=0.5
        glm::quat half = glm::quat::slerp(id, rot, 0.5f);
        CHECK_NEAR(half.length(), 1.0f, 0.001f);

        // Conjugate of identity = identity
        glm::quat conj = id.conjugate();
        CHECK_NEAR(conj.x, 0.0f, 0.001f);
        CHECK_NEAR(conj.w, 1.0f, 0.001f);

        // Dot product
        CHECK_NEAR(glm::dot(id, id), 1.0f, 0.001f);

        // Normalized quaternion
        glm::quat unNorm = glm::quat(1.0f, 2.0f, 3.0f, 4.0f);
        glm::quat norm = unNorm.normalized();
        CHECK_NEAR(norm.length(), 1.0f, 0.001f);
    }

    // ===================== GLM: mat3 =====================
    std::printf("\n-- GLM: mat3 --\n");
    {
        glm::mat3 id3 = glm::mat3::identity();
        CHECK_NEAR(id3.determinant(), 1.0f, 0.001f);

        glm::mat3 t3 = glm::mat3::fromMat4(glm::mat4::translation(glm::vec3(5, 10, 15)));
        // mat3 doesn't include translation, so this should be identity
        CHECK_NEAR(t3.determinant(), 1.0f, 0.001f);

        // Scale mat3
        glm::mat3 sc3 = glm::mat3::fromMat4(glm::mat4::scale(glm::vec3(2, 3, 4)));
        glm::vec3 v = sc3 * glm::vec3(1, 1, 1);
        CHECK_NEAR(v.x, 2.0f, 0.001f);
        CHECK_NEAR(v.y, 3.0f, 0.001f);
        CHECK_NEAR(v.z, 4.0f, 0.001f);

        // Inverse of scale mat3
        glm::mat3 invSc3 = sc3.inverse();
        glm::vec3 back3 = invSc3 * glm::vec3(2, 3, 4);
        CHECK_NEAR(back3.x, 1.0f, 0.001f);
        CHECK_NEAR(back3.y, 1.0f, 0.001f);
        CHECK_NEAR(back3.z, 1.0f, 0.001f);

        // Transpose
        glm::mat3 tr3 = id3.transpose();
        CHECK_NEAR(tr3.m[0][0], 1.0f, 0.001f);
    }

    // ===================== GLM: mat2 =====================
    std::printf("\n-- GLM: mat2 --\n");
    {
        glm::mat2 id2 = glm::mat2::identity();
        CHECK_NEAR(id2.determinant(), 1.0f, 0.001f);

        // Scale
        glm::mat2 sc2 = glm::mat2(2.0f, 0.0f, 0.0f, 3.0f);
        glm::vec2 v = sc2 * glm::vec2(1.0f, 1.0f);
        CHECK_NEAR(v.x, 2.0f, 0.001f);
        CHECK_NEAR(v.y, 3.0f, 0.001f);

        // Inverse
        glm::mat2 inv2 = sc2.inverse();
        glm::vec2 back2 = inv2 * glm::vec2(2.0f, 3.0f);
        CHECK_NEAR(back2.x, 1.0f, 0.001f);
        CHECK_NEAR(back2.y, 1.0f, 0.001f);
    }

    // ===================== GLM: free functions =====================
    std::printf("\n-- GLM: Free Functions --\n");
    {
        // clamp scalar
        CHECK_NEAR(glm::clamp(5.0f, 0.0f, 10.0f), 5.0f, 0.001f);
        CHECK_NEAR(glm::clamp(15.0f, 0.0f, 10.0f), 10.0f, 0.001f);
        CHECK_NEAR(glm::clamp(-5.0f, 0.0f, 10.0f), 0.0f, 0.001f);

        // step
        CHECK_NEAR(glm::step(0.5f, 0.3f), 0.0f, 0.001f);
        CHECK_NEAR(glm::step(0.5f, 0.7f), 1.0f, 0.001f);

        // smoothstep
        CHECK_NEAR(glm::smoothstep(0.0f, 1.0f, 0.0f), 0.0f, 0.001f);
        CHECK_NEAR(glm::smoothstep(0.0f, 1.0f, 1.0f), 1.0f, 0.001f);
        CHECK_NEAR(glm::smoothstep(0.0f, 1.0f, 0.5f), 0.5f, 0.001f);

        // sign
        CHECK_NEAR(glm::sign(-3.0f), -1.0f, 0.001f);
        CHECK_NEAR(glm::sign(0.0f), 0.0f, 0.001f);
        CHECK_NEAR(glm::sign(3.0f), 1.0f, 0.001f);

        // radians/degrees
        CHECK_NEAR(glm::radians(180.0f), 3.14159f, 0.001f);
        CHECK_NEAR(glm::degrees(3.14159f), 180.0f, 0.001f);

        // abs
        glm::vec3 av = glm::abs(glm::vec3(-1, -2, -3));
        CHECK_NEAR(av.x, 1.0f, 0.001f);
        CHECK_NEAR(av.y, 2.0f, 0.001f);
        CHECK_NEAR(av.z, 3.0f, 0.001f);

        // fract
        glm::vec2 fr = glm::fract(glm::vec2(1.7f, 2.3f));
        CHECK_NEAR(fr.x, 0.7f, 0.001f);
        CHECK_NEAR(fr.y, 0.3f, 0.001f);

        // mod
        CHECK_NEAR(glm::mod(7.0f, 3.0f), 1.0f, 0.001f);

        // refract (total internal reflection case)
        glm::vec3 r = glm::refract(glm::vec3(0.0f, -1.0f, 0.0f),
                                   glm::vec3(0.0f, 1.0f, 0.0f), 1.5f);
        CHECK(r.x == 0.0f);  // TIR

        // refract (normal case, eta=1.0: direction unchanged)
        glm::vec3 r2 = glm::refract(glm::vec3(1.0f, -1.0f, 0.0f),
                                    glm::vec3(0.0f, 1.0f, 0.0f), 1.0f);
        CHECK_NEAR(r2.x, 1.0f, 0.001f);
        CHECK_NEAR(r2.y, -1.0f, 0.001f);
    }

    // ===================== Cornflower: Shader =====================
    std::printf("\n-- Cornflower: Shader --\n");
    {
        fm::Shader shader;
        shader.name = "test_shader";
        shader.updateSource("#version 450\nvoid main() {}",
                            "#version 450\nvoid main() {}");
        CHECK(shader.source.find("void main()") != std::string::npos);
        CHECK(shader.lastModified == 1);
        CHECK(!shader.compiled);

        shader.addUniform("u_model", 5, 0);
        shader.addUniform("u_view", 5, 1);
        shader.addUniform("u_proj", 5, 2);
        shader.addAttribute("a_position", 0, 3);
        shader.addAttribute("a_normal", 1, 3);

        CHECK(shader.uniforms.size() == 3);
        CHECK(shader.attributes.size() == 2);
        CHECK(shader.findUniform("u_model") != nullptr);
        CHECK(shader.findUniform("u_view") != nullptr);
        CHECK(shader.findUniform("u_missing") == nullptr);
        CHECK(shader.findAttribute("a_position") != nullptr);
        CHECK(shader.findAttribute("a_missing") == nullptr);

        // Update uniform
        shader.addUniform("u_extra", 3, 3);
        CHECK(shader.uniforms.size() == 4);

        // Invalidate
        shader.invalidate();
        CHECK(!shader.compiled);

        // Comparison
        fm::Shader same;
        same.name = "test_shader";
        same.updateSource("same", "same");
        CHECK(!(shader == same));  // different source
    }

    // ===================== Cornflower: ShaderManager =====================
    std::printf("\n-- Cornflower: ShaderManager --\n");
    {
        fm::ShaderManager sm;
        CHECK(sm.empty());

        fm::Shader* s1 = sm.addShader("shader_a");
        CHECK(s1 != nullptr);
        CHECK(sm.size() == 1);

        // Duplicate name
        fm::Shader* s2 = sm.addShader("shader_a");
        CHECK(s2 == nullptr);
        CHECK(sm.size() == 1);

        s1->updateSource("vert_a", "frag_a");

        fm::Shader* s3 = sm.addShader("shader_b");
        CHECK(s3 != nullptr);
        s3->updateSource("vert_b", "frag_b");
        CHECK(sm.size() == 2);

        // Get
        CHECK(sm.getShader("shader_a") != nullptr);
        CHECK(sm.getShader("missing") == nullptr);

        // Compile
        CHECK(!s1->compiled);
        bool compiled = sm.compileShader("shader_a");
        CHECK(compiled);
        CHECK(s1->compiled);

        // Recompile already-compiled
        CHECK(!sm.compileShader("shader_a"));

        // Dirty check: s1 compiled, s3 not — so there ARE dirty shaders
        CHECK(sm.hasDirtyShaders());
        CHECK(s3->compiled == false);

        // compileAll
        std::uint32_t n = sm.compileAll();
        CHECK(n == 1);  // only s3 was dirty
        CHECK(s3->compiled);
        CHECK(!sm.hasDirtyShaders());

        // Reload
        s1->updateSource("new_vert", "new_frag");
        CHECK(!s1->compiled);
        CHECK(sm.hasDirtyShaders());

        bool reloaded = sm.reloadShader("shader_a");
        CHECK(reloaded);
        CHECK(!s1->compiled);

        // reloadAll
        std::uint32_t rn = sm.reloadAll();
        CHECK(rn == 2);
        CHECK(!sm.hasDirtyShaders());

        // Remove
        CHECK(sm.removeShader("shader_a"));
        CHECK(!sm.removeShader("shader_a"));  // already gone
        CHECK(sm.size() == 1);

        // forEach
        int count = 0;
        sm.forEach([&](const std::string&, fm::Shader&) { ++count; });
        bool cnt1 = (count == 1);
        CHECK(cnt1);
    }

    // ===================== Cornflower: Material =====================
    std::printf("\n-- Cornflower: Material --\n");
    {
        fm::Material mat;
        mat.name = "mat_a";
        mat.shaderName = "shader_a";

        mat.setUniform("u_time", 1.5f);
        CHECK(mat.hasUniform("u_time"));
        CHECK(mat.getUniform("u_time") != nullptr);
        CHECK_NEAR(mat.getUniform("u_time")->values[0], 1.5f, 0.001f);
        CHECK_NEAR(mat.getUniform("u_time")->count, 1.0f, 0.001f);

        float vals[3] = {1.0f, 2.0f, 3.0f};
        mat.setUniform("u_pos", vals, 3);
        CHECK(mat.getUniform("u_pos")->count == 3);
        CHECK_NEAR(mat.getUniform("u_pos")->values[0], 1.0f, 0.001f);
        CHECK_NEAR(mat.getUniform("u_pos")->values[2], 3.0f, 0.001f);

        // Blend state
        mat.setBlend(true, 1.0f, 0.0f, 1.0f, 0.0f);
        CHECK(mat.blendEnabled);
        CHECK_NEAR(mat.srcColor, 1.0f, 0.001f);

        // Depth state
        mat.setDepth(true, false);
        CHECK(mat.depthTest);
        CHECK(!mat.depthWrite);

        // Cull state
        mat.setCull(true, 0);
        CHECK(mat.cullEnabled);
        CHECK(mat.cullFace == 0);

        // Comparison
        fm::Material same;
        same.name = "mat_a";
        same.shaderName = "shader_a";
        CHECK(mat == same);
    }

    // ===================== Cornflower: MaterialManager =====================
    std::printf("\n-- Cornflower: MaterialManager --\n");
    {
        fm::MaterialManager mm;
        CHECK(mm.empty());

        fm::Material* m1 = mm.createMaterial("mat_a", "shader_a");
        CHECK(m1 != nullptr);
        CHECK(mm.size() == 1);

        // Duplicate name
        CHECK(mm.createMaterial("mat_a") == nullptr);

        m1->setUniform("u_time", 5.0f);

        fm::Material* m2 = mm.createMaterial("mat_b", "shader_b");
        CHECK(m2 != nullptr);

        // Get
        CHECK(mm.getMaterial("mat_a") != nullptr);
        CHECK(mm.getMaterial("missing") == nullptr);

        // Bind
        fm::ShaderManager sm;
        sm.addShader("shader_a");
        sm.addShader("shader_b");

        CHECK(mm.bindMaterial("mat_a", &sm));
        CHECK(mm.getBoundMaterial() == "mat_a");

        CHECK(mm.bindMaterial("mat_b", &sm));
        CHECK(mm.getBoundMaterial() == "mat_b");

        // Bind missing
        CHECK(!mm.bindMaterial("missing", &sm));

        // Unbind
        mm.unbindMaterial();
        CHECK(mm.getBoundMaterial().empty());

        // Bind with non-existent shader
        fm::Material* m3 = mm.createMaterial("mat_bad", "missing_shader");
        CHECK(m3 != nullptr);
        CHECK(!mm.bindMaterial("mat_bad", &sm));  // shader doesn't exist

        // Apply uniforms
        fm::Shader* shader = sm.getShader("shader_a");
        shader->addUniform("u_time", 3, 0);
        mm.applyUniforms(*m1, shader);
        CHECK(shader->findUniform("u_time")->active);

        // Duplicate
        fm::Material* dup = mm.duplicateMaterial("mat_a", "mat_a_copy");
        CHECK(dup != nullptr);
        CHECK(dup->name == "mat_a_copy");
        CHECK(dup->shaderName == "shader_a");
        CHECK_NEAR(dup->getUniform("u_time")->values[0], 5.0f, 0.001f);

        // Duplicate with existing name
        CHECK(mm.duplicateMaterial("mat_a", "mat_b") == nullptr);

        // Remove
        CHECK(mm.removeMaterial("mat_a"));
        CHECK(!mm.removeMaterial("mat_a"));
        CHECK(mm.size() == 3);  // mat_b, mat_bad, mat_a_copy

        // forEach
        int count = 0;
        mm.forEach([&](const std::string&, fm::Material&) { ++count; });
        bool cnt2 = (count == 3);
        CHECK(cnt2);
    }

    // ===================== Cornflower: Integration =====================
    std::printf("\n-- Cornflower: Integration --\n");
    {
        fm::ShaderManager sm;
        fm::MaterialManager mm;

        // Create shader with uniforms
        fm::Shader* shader = sm.addShader("pbr_shader");
        shader->addUniform("u_albedo", 2, 0);     // vec2
        shader->addUniform("u_roughness", 0, 1);  // float
        shader->addUniform("u_metallic", 0, 2);   // float
        shader->addAttribute("a_position", 0, 3);
        shader->addAttribute("a_uv", 1, 2);

        // Create material bound to shader
        fm::Material* mat = mm.createMaterial("pbr_mat", "pbr_shader");
        { float v2[2] = {0.8f, 0.2f}; mat->setUniform("u_albedo", v2, 2); }
        mat->setUniform("u_roughness", 0.5f);
        mat->setUniform("u_metallic", 0.3f);
        mat->setBlend(true, 1.0f, 1.0f, 1.0f, 1.0f);  // additive

        // Bind and apply
        CHECK(mm.bindMaterial("pbr_mat", &sm));
        mm.applyUniforms(*mat, shader);

        // Verify all uniforms are active
        CHECK(shader->findUniform("u_albedo")->active);
        CHECK(shader->findUniform("u_roughness")->active);
        CHECK(shader->findUniform("u_metallic")->active);

        // Hot-reload shader
        shader->updateSource("new_vert", "new_frag");
        CHECK(!shader->compiled);
        CHECK(sm.hasDirtyShaders());

        // Recompile
        std::uint32_t compiled = sm.compileAll();
        CHECK(compiled == 1);
        CHECK(shader->compiled);

        // Material still bound correctly
        CHECK(mm.getBoundMaterial() == "pbr_mat");
    }

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
