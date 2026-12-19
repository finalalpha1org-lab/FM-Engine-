// godot_port_test.cpp — Tests for Godot-ported systems:
// Tween, Camera2D, Area2D, Image, InputMap, and 3D colliders
// (Cylinder, ConcavePolygon, Heightmap).

#include "animation/Tween.h"
#include "rendering/Camera2D.h"
#include "physics/Area2D.h"
#include "core/Image.h"
#include "platform/InputMap.h"
#include "physics/Physics.h"
#include "physics/Physics2D.h"

#include <cstdio>
#include <cmath>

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
    std::printf("=== Godot Port Tests ===\n");

    // ===== Tween =====
    std::printf("\n-- Tween --\n");
    {
        fm::Tween tween;
        float value = 0.0f;
        tween.tween_property(
            [&]() { return value; },
            [&](float v) { value = v; },
            100.0f, 1.0f, fm::EaseType::Linear, fm::EaseMode::Out);
        tween.start();
        CHECK(tween.is_active());
        for (int i = 0; i < 60; ++i)
            tween.step(1.0f / 60.0f);
        CHECK(!tween.is_active());
        CHECK(tween.is_completed());
        CHECK_NEAR(value, 100.0f, 1.0f);
    }

    {
        // Ease in-out cubic: check intermediate values are monotonic.
        fm::Tween tween;
        float value = 0.0f;
        tween.tween_property(
            [&]() { return value; },
            [&](float v) { value = v; },
            10.0f, 1.0f, fm::EaseType::Cubic, fm::EaseMode::InOut);
        tween.start();
        float prev = -1.0f;
        bool monotonic = true;
        for (int i = 0; i <= 60; ++i) {
            tween.step(1.0f / 60.0f);
            if (value < prev - 0.01f) monotonic = false;
            prev = value;
        }
        CHECK(monotonic);
        CHECK_NEAR(value, 10.0f, 0.1f);
    }

    {
        // Method tween with delay.
        fm::Tween tween;
        bool called = false;
        tween.tween_method([&]() { called = true; }, 0.5f);
        tween.start();
        for (int i = 0; i < 29; ++i)
            tween.step(1.0f / 60.0f);
        CHECK(!called);  // not yet (delay 0.5s = 30 steps at 1/60)
        tween.step(1.0f / 60.0f);
        CHECK(called);
    }

    {
        // On complete callback.
        fm::Tween tween;
        float value = 0.0f;
        bool completed = false;
        tween.tween_property(
            [&]() { return value; },
            [&](float v) { value = v; },
            5.0f, 0.5f);
        tween.set_on_complete([&]() { completed = true; });
        tween.start();
        for (int i = 0; i < 60; ++i)
            tween.step(1.0f / 60.0f);
        CHECK(completed);
    }

    // ===== Camera2D =====
    std::printf("\n-- Camera2D --\n");
    {
        fm::Camera2D camera;
        camera.position = fm::Vec2(100.0f, 200.0f);
        camera.viewportSize = fm::Vec2(800.0f, 600.0f);

        // World to screen: center of screen should be camera position.
        fm::Vec2 screen = camera.world_to_screen(fm::Vec2(100.0f, 200.0f));
        CHECK_NEAR(screen.x, 400.0f, 1.0f);
        CHECK_NEAR(screen.y, 300.0f, 1.0f);

        // Screen to world: inverse should work.
        fm::Vec2 world = camera.screen_to_world(fm::Vec2(400.0f, 300.0f));
        CHECK_NEAR(world.x, 100.0f, 1.0f);
        CHECK_NEAR(world.y, 200.0f, 1.0f);
    }

    {
        // Zoom: zooming in should make world points appear further from center.
        fm::Camera2D camera;
        camera.position = fm::Vec2(0.0f, 0.0f);
        camera.viewportSize = fm::Vec2(800.0f, 600.0f);
        camera.zoom = fm::Vec2(0.5f, 0.5f);  // 2x zoom in

        fm::Vec2 screen = camera.world_to_screen(fm::Vec2(100.0f, 0.0f));
        // At 2x zoom, 100 world units = 200 screen pixels from center.
        CHECK_NEAR(screen.x, 600.0f, 2.0f);
    }

    {
        // Follow: camera should track the target.
        fm::Camera2D camera;
        camera.followEnabled = true;
        camera.followTarget = fm::Vec2(50.0f, 50.0f);
        camera.followSmoothing = 10.0f;
        camera.viewportSize = fm::Vec2(800.0f, 600.0f);

        camera.update(1.0f);
        CHECK(camera.position.x > 0.0f);
        CHECK(camera.position.x < 50.0f);  // approaching but not there yet

        for (int i = 0; i < 100; ++i)
            camera.update(0.1f);
        CHECK_NEAR(camera.position.x, 50.0f, 0.5f);
        CHECK_NEAR(camera.position.y, 50.0f, 0.5f);
    }

    {
        // Shake: should produce offset that decays.
        fm::Camera2D camera;
        camera.shake(10.0f, 20.0f, 1.0f);
        CHECK(camera.shakeEnabled);
        camera.update(0.1f);
        float offset1 = std::fabs(camera.shakeOffsetX) + std::fabs(camera.shakeOffsetY);
        CHECK(offset1 > 0.0f);
        camera.update(1.0f);  // past duration
        CHECK(!camera.shakeEnabled);
        CHECK_NEAR(camera.shakeOffsetX, 0.0f, 0.01f);
    }

    {
        // Boundaries: camera should clamp to bounds.
        fm::Camera2D camera;
        camera.useBoundaries = true;
        camera.boundsMin = fm::Vec2(0.0f, 0.0f);
        camera.boundsMax = fm::Vec2(800.0f, 600.0f);
        camera.viewportSize = fm::Vec2(800.0f, 600.0f);
        camera.position = fm::Vec2(10000.0f, 10000.0f);
        camera.update(0.1f);
        CHECK(camera.position.x <= 800.0f);
        CHECK(camera.position.y <= 600.0f);
    }

    // ===== Area2D =====
    std::printf("\n-- Area2D --\n");
    {
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, 0.0f));
        fm::Area2D area(&world);

        // Add a circle shape.
        fm::Shape2D circle;
        circle.type = fm::Shape2DType::Circle;
        circle.radius = 5.0f;
        area.add_shape(circle);
        area.position = fm::Vec2(0.0f, 0.0f);

        // Create a body at the same position.
        fm::Shape2D bodyCircle;
        bodyCircle.type = fm::Shape2DType::Circle;
        bodyCircle.radius = 3.0f;
        uint32_t id = world.createBody(bodyCircle, fm::Vec2(0.0f, 0.0f), 1.0f);
        fm::RigidBody2D* body = world.body(id);

        // Should overlap.
        CHECK(area.overlaps_body(*body, bodyCircle));

        // Move body away — no overlap.
        body->position = fm::Vec2(20.0f, 0.0f);
        CHECK(!area.overlaps_body(*body, bodyCircle));
    }

    {
        // Area2D with rectangle shape vs body.
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, 0.0f));
        fm::Area2D area(&world);

        fm::Shape2D rect;
        rect.type = fm::Shape2DType::Rectangle;
        rect.rectHalf = fm::Vec2(10.0f, 10.0f);
        area.add_shape(rect);
        area.position = fm::Vec2(0.0f, 0.0f);

        fm::Shape2D bodyCircle;
        bodyCircle.type = fm::Shape2DType::Circle;
        bodyCircle.radius = 2.0f;
        uint32_t id = world.createBody(bodyCircle, fm::Vec2(5.0f, 5.0f), 1.0f);
        fm::RigidBody2D* body = world.body(id);

        CHECK(area.overlaps_body(*body, bodyCircle));
    }

    {
        // Area2D monitoring.
        fm::PhysicsWorld2D world(fm::Vec2(0.0f, 0.0f));
        fm::Area2D area(&world);
        fm::Shape2D circle;
        circle.type = fm::Shape2DType::Circle;
        circle.radius = 5.0f;
        area.add_shape(circle);
        area.monitoring = true;

        fm::Shape2D bodyCircle;
        bodyCircle.type = fm::Shape2DType::Circle;
        bodyCircle.radius = 1.0f;
        uint32_t id = world.createBody(bodyCircle, fm::Vec2(0.0f, 0.0f), 1.0f);

        area.update();
        CHECK(area.overlapping_bodies().size() == 1);

        // Move body out of area.
        world.body(id)->position = fm::Vec2(50.0f, 0.0f);
        area.update();
        CHECK(area.overlapping_bodies().size() == 0);
    }

    // ===== Image =====
    std::printf("\n-- Image --\n");
    {
        fm::Image img(100, 50, fm::ImageFormat::RGBA8);
        CHECK(img.width() == 100);
        CHECK(img.height() == 50);
        CHECK(img.channels() == 4);
        CHECK(img.data_size() == 100 * 50 * 4);

        // Fill and check pixel.
        img.fill(255, 0, 0, 255);
        CHECK(img.get_pixel_r(0, 0) == 255);
        CHECK(img.get_pixel_g(0, 0) == 0);
        CHECK(img.get_pixel_b(0, 0) == 0);
        CHECK(img.get_pixel_a(0, 0) == 255);
    }

    {
        // Flip X.
        fm::Image img(10, 1, fm::ImageFormat::L8);
        for (int x = 0; x < 10; ++x)
            img.put_pixel(x, 0, static_cast<std::uint8_t>(x * 25), 0, 0, 255);
        img.flip_x();
        CHECK(img.get_pixel_r(0, 0) == 9 * 25);
        CHECK(img.get_pixel_r(9, 0) == 0);
    }

    {
        // Resize (nearest).
        fm::Image img(10, 10, fm::ImageFormat::L8);
        img.fill(100, 0, 0, 255);
        img.resize(5, 5, false);
        CHECK(img.width() == 5);
        CHECK(img.height() == 5);
        CHECK(img.get_pixel_r(0, 0) == 100);
    }

    {
        // Format conversion.
        fm::Image img(10, 10, fm::ImageFormat::RGBA8);
        img.fill(200, 100, 50, 255);
        img.convert(fm::ImageFormat::L8);
        CHECK(img.channels() == 1);
        // L = 0.299*R + 0.587*G + 0.114*B
        int expectedL = static_cast<int>(0.299 * 200 + 0.587 * 100 + 0.114 * 50);
        CHECK(std::abs(img.get_pixel_r(0, 0) - expectedL) < 5);
    }

    {
        // Blend.
        fm::Image bg(10, 10, fm::ImageFormat::RGBA8);
        bg.fill(0, 0, 0, 255);  // black
        fm::Image fg(10, 10, fm::ImageFormat::RGBA8);
        fg.fill(255, 255, 255, 255);  // white
        bg.blend(fg, 0, 0);
        CHECK(bg.get_pixel_r(0, 0) > 200);
    }

    // ===== InputMap =====
    std::printf("\n-- InputMap --\n");
    {
        fm::InputMap inputMap;
        inputMap.add_action("jump");
        inputMap.add_action("move_left");

        inputMap.bind_key("jump", fm::KeyCode::Space);
        inputMap.bind_key("move_left", fm::KeyCode::ArrowLeft);

        CHECK(inputMap.has_action("jump"));
        CHECK(inputMap.has_action("move_left"));
        CHECK(!inputMap.has_action("nonexistent"));

        // Simulate pressing Space.
        fm::InputAction spaceBinding{fm::InputAction::Type::Key,
                                     fm::KeyCode::Space,
                                     fm::MouseButton::Left, 0};
        inputMap._press_input(spaceBinding);
        CHECK(inputMap.is_action_pressed("jump"));
        CHECK(!inputMap.is_action_pressed("move_left"));

        // Simulate releasing Space.
        inputMap._release_input(spaceBinding);
        CHECK(!inputMap.is_action_pressed("jump"));
        CHECK(inputMap.is_action_just_released("jump"));

        inputMap.end_frame();
        CHECK(!inputMap.is_action_just_released("jump"));
    }

    {
        // Multiple bindings (OR logic).
        fm::InputMap inputMap;
        inputMap.add_action("jump");
        inputMap.bind_key("jump", fm::KeyCode::Space);
        inputMap.bind_key("jump", fm::KeyCode::Enter);

        fm::InputAction enterBinding{fm::InputAction::Type::Key,
                                     fm::KeyCode::Enter,
                                     fm::MouseButton::Left, 0};
        inputMap._press_input(enterBinding);
        CHECK(inputMap.is_action_pressed("jump"));

        fm::InputAction spaceBinding{fm::InputAction::Type::Key,
                                     fm::KeyCode::Space,
                                     fm::MouseButton::Left, 0};
        inputMap._release_input(spaceBinding);
        // Still pressed via Enter.
        CHECK(inputMap.is_action_pressed("jump"));

        inputMap._release_input(enterBinding);
        CHECK(!inputMap.is_action_pressed("jump"));
    }

    // ===== 3D Colliders =====
    std::printf("\n-- 3D Colliders --\n");
    {
        // Cylinder AABB.
        fm::Collider cyl;
        cyl.type = fm::Collider::Type::Cylinder;
        cyl.cylRadius = 2.0f;
        cyl.cylHalfHeight = 3.0f;
        cyl.computeAABB(fm::Vec3(0, 0, 0), fm::Quat::identity());
        CHECK_NEAR(cyl.aabbMin.x, -2.0f, 0.01f);
        CHECK_NEAR(cyl.aabbMax.x, 2.0f, 0.01f);
        CHECK_NEAR(cyl.aabbMin.y, -3.0f, 0.01f);
        CHECK_NEAR(cyl.aabbMax.y, 3.0f, 0.01f);
    }

    {
        // Cylinder vs sphere collision (via GJK).
        fm::Collider cyl;
        cyl.type = fm::Collider::Type::Cylinder;
        cyl.cylRadius = 1.0f;
        cyl.cylHalfHeight = 2.0f;

        fm::Collider sphere;
        sphere.type = fm::Collider::Type::Sphere;
        sphere.radius = 1.0f;

        // Sphere at (0, 1.0, 0) — deep inside the cylinder (y=[-2,2]).
        fm::Contact contact;
        bool hit = fm::phys::convexContact(
            fm::Vec3(0, 0, 0), fm::Quat::identity(), cyl,
            fm::Vec3(0, 1.0f, 0), fm::Quat::identity(), sphere,
            contact);
        CHECK(hit);
        CHECK(contact.depth > 0.0f);
    }

    {
        // Cylinder vs cylinder (no collision when separated).
        fm::Collider cylA;
        cylA.type = fm::Collider::Type::Cylinder;
        cylA.cylRadius = 1.0f;
        cylA.cylHalfHeight = 1.0f;

        fm::Collider cylB;
        cylB.type = fm::Collider::Type::Cylinder;
        cylB.cylRadius = 1.0f;
        cylB.cylHalfHeight = 1.0f;

        fm::Contact contact;
        bool hit = fm::phys::convexContact(
            fm::Vec3(0, 0, 0), fm::Quat::identity(), cylA,
            fm::Vec3(10, 0, 0), fm::Quat::identity(), cylB,
            contact);
        CHECK(!hit);
    }

    {
        // Concave polygon (trimesh) AABB.
        fm::Collider trimesh;
        trimesh.type = fm::Collider::Type::ConcavePolygon;
        trimesh.triVertices = {
            fm::Vec3(0, 0, 0), fm::Vec3(2, 0, 0), fm::Vec3(1, 2, 0),  // tri 1
            fm::Vec3(0, 0, 0), fm::Vec3(1, 2, 0), fm::Vec3(0, 0, 2),  // tri 2
        };
        trimesh.computeAABB(fm::Vec3(0, 0, 0), fm::Quat::identity());
        CHECK_NEAR(trimesh.aabbMin.x, 0.0f, 0.01f);
        CHECK_NEAR(trimesh.aabbMax.x, 2.0f, 0.01f);
        CHECK_NEAR(trimesh.aabbMax.y, 2.0f, 0.01f);
        CHECK_NEAR(trimesh.aabbMax.z, 2.0f, 0.01f);
    }

    {
        // Concave polygon vs sphere (triangle test).
        fm::Collider trimesh;
        trimesh.type = fm::Collider::Type::ConcavePolygon;
        trimesh.triVertices = {
            fm::Vec3(-2, 0, -2), fm::Vec3(2, 0, -2), fm::Vec3(0, 0, 2),
        };

        fm::Collider sphere;
        sphere.type = fm::Collider::Type::Sphere;
        sphere.radius = 1.0f;

        fm::Contact contact;
        bool hit = fm::phys::concaveContact(
            fm::Vec3(0, 0, 0), fm::Quat::identity(), trimesh,
            fm::Vec3(0, -0.5f, 0), fm::Quat::identity(), sphere,
            contact);
        // Sphere at y=-0.5, radius 1 → bottom at -1.5. Triangle at y=0.
        // The sphere should intersect the triangle.
        CHECK(hit);
    }

    {
        // Heightmap AABB.
        fm::Collider hm;
        hm.type = fm::Collider::Type::Heightmap;
        hm.heightmapWidth = 10;
        hm.heightmapHeight = 10;
        hm.heightmapCellSize = 1.0f;
        hm.heightmapMaxHeight = 5.0f;
        hm.computeAABB(fm::Vec3(0, 0, 0), fm::Quat::identity());
        CHECK_NEAR(hm.aabbMin.x, -5.0f, 0.01f);
        CHECK_NEAR(hm.aabbMax.x, 5.0f, 0.01f);
        CHECK_NEAR(hm.aabbMax.y, 5.0f, 0.01f);
    }

    {
        // Heightmap vs sphere.
        fm::Collider hm;
        hm.type = fm::Collider::Type::Heightmap;
        hm.heightmapWidth = 10;
        hm.heightmapHeight = 10;
        hm.heightmapCellSize = 1.0f;
        hm.heightmapMaxHeight = 5.0f;
        hm.heightmapData.assign(100, 0.0f);
        hm.heightmapData[5 * 10 + 5] = 3.0f;  // center cell height = 3

        fm::Collider sphere;
        sphere.type = fm::Collider::Type::Sphere;
        sphere.radius = 1.0f;

        fm::Contact contact;
        bool hit = fm::phys::heightmapContact(
            fm::Vec3(0, 0, 0), fm::Quat::identity(), hm,
            fm::Vec3(0, 2.5f, 0), fm::Quat::identity(), sphere,
            contact);
        // Sphere center at y=2.5, radius 1 → bottom at 1.5.
        // Height at center = 3. So penetration = 3 + 1 - 2.5 = 1.5.
        CHECK(hit);
        CHECK_NEAR(contact.depth, 1.5f, 0.1f);
    }

    {
        // Heightmap vs sphere (no collision when above).
        fm::Collider hm;
        hm.type = fm::Collider::Type::Heightmap;
        hm.heightmapWidth = 10;
        hm.heightmapHeight = 10;
        hm.heightmapCellSize = 1.0f;
        hm.heightmapMaxHeight = 5.0f;
        hm.heightmapData.assign(100, 0.0f);

        fm::Collider sphere;
        sphere.type = fm::Collider::Type::Sphere;
        sphere.radius = 1.0f;

        fm::Contact contact;
        bool hit = fm::phys::heightmapContact(
            fm::Vec3(0, 0, 0), fm::Quat::identity(), hm,
            fm::Vec3(0, 10.0f, 0), fm::Quat::identity(), sphere,
            contact);
        CHECK(!hit);
    }

    // ===== Math helpers =====
    std::printf("\n-- Math Helpers --\n");
    {
        CHECK_NEAR(fm::cross2(fm::Vec2(1, 0), fm::Vec2(0, 1)), 1.0f, 1e-5f);
        fm::Vec2 p = fm::perp(fm::Vec2(1, 0));
        CHECK_NEAR(p.x, 0.0f, 1e-5f);
        CHECK_NEAR(p.y, 1.0f, 1e-5f);
        fm::Vec2 r = fm::rotate2(fm::Vec2(1, 0), 0.0f);
        CHECK_NEAR(r.x, 1.0f, 1e-5f);
        CHECK_NEAR(r.y, 0.0f, 1e-5f);
        fm::Vec2 r90 = fm::rotate2(fm::Vec2(1, 0), 1.5707963f);
        CHECK_NEAR(r90.x, 0.0f, 1e-3f);
        CHECK_NEAR(r90.y, 1.0f, 1e-3f);
    }

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
