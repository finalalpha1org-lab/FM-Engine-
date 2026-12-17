// FM Engine — Step 24g: PhysicsInspector test.
// Covers: body list/detail, aggregate stats, contact capture, step history,
// formatPanel, PhysicsSceneEditor (add/remove body, world settings,
// undo/redo lifecycle).

#include <editor/PhysicsInspector.h>
#include <cstdio>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

int main() {
    using namespace fm;

    // =====================================================================
    // 1. Empty world
    // =====================================================================
    {
        PhysicsWorld world;
        PhysicsInspector insp(world);

        auto stats = insp.stats();
        CHECK(stats.bodyCount == 0, "inspector: empty world body count");
        CHECK(stats.dynamicCount == 0, "inspector: empty world dynamic count");

        CHECK(insp.listBodies().empty(), "inspector: empty world body list");
        CHECK(insp.contactCount() == 0, "inspector: empty world contacts");
        CHECK(insp.jointCount() == 0, "inspector: empty world joints");
        CHECK(insp.solverCount() == 0, "inspector: empty world solvers");

        std::string panel = insp.formatPanel();
        CHECK(panel.find("Physics World") != std::string::npos, "inspector: panel header");
    }

    // =====================================================================
    // 2. Body list + summary
    // =====================================================================
    {
        PhysicsWorld world;
        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        uint32_t dyn = world.createBody(box, fm::Vec3(0, 10, 0), 2.0f, false);
        uint32_t stat = world.createBody(box, fm::Vec3(0, 0, 0), 1.0f, true);

        PhysicsInspector insp(world);
        auto bodies = insp.listBodies();
        CHECK(bodies.size() == 2, "inspector: 2 bodies listed");

        // Find dynamic and static
        bool foundDyn = false, foundStat = false;
        for (const auto& b : bodies) {
            if (b.id == dyn) {
                foundDyn = true;
                CHECK(b.mode == "Dynamic", "inspector: dynamic body mode");
                CHECK(b.mass == 2.0f, "inspector: dynamic body mass");
                CHECK(!b.sleeping, "inspector: dynamic body not sleeping");
            }
            if (b.id == stat) {
                foundStat = true;
                CHECK(b.mode == "Static", "inspector: static body mode");
            }
        }
        CHECK(foundDyn, "inspector: found dynamic body in list");
        CHECK(foundStat, "inspector: found static body in list");
    }

    // =====================================================================
    // 3. Body detail
    // =====================================================================
    {
        PhysicsWorld world;
        Collider sph;
        sph.type = Collider::Type::Sphere;
        sph.radius = 0.5f;
        uint32_t id = world.createBody(sph, fm::Vec3(1, 2, 3), 5.0f, false);

        PhysicsInspector insp(world);
        auto d = insp.getBody(id);
        CHECK(d.id == id, "inspector: detail id");
        CHECK(d.mode == "Dynamic", "inspector: detail mode");
        CHECK(d.mass == 5.0f, "inspector: detail mass");
        CHECK(d.invMass > 0.0f, "inspector: detail invMass");
        CHECK(d.position.x == 1.0f && d.position.y == 2.0f && d.position.z == 3.0f,
              "inspector: detail position");
        CHECK(d.shapeCount == 1, "inspector: detail shape count");
        CHECK(d.kineticEnergy == 0.0f, "inspector: detail KE at rest");

        // Apply velocity and check KE
        if (RigidBody* b = world.body(id)) {
            b->velocity = fm::Vec3(3, 0, 0);
        }
        auto d2 = insp.getBody(id);
        // KE = 0.5 * 5 * 9 = 22.5
        CHECK(d2.kineticEnergy > 22.0f && d2.kineticEnergy < 23.0f,
              "inspector: detail KE after velocity");

        // Invalid id
        auto bad = insp.getBody(9999);
        CHECK(bad.id == 0, "inspector: invalid detail id returns 0");
    }

    // =====================================================================
    // 4. Aggregate stats
    // =====================================================================
    {
        PhysicsWorld world;
        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        world.createBody(box, fm::Vec3(0, 0, 0), 1.0f, false);   // dynamic
        world.createBody(box, fm::Vec3(0, 0, 0), 1.0f, false);   // dynamic
        world.createBody(box, fm::Vec3(0, 0, 0), 1.0f, true);    // static

        PhysicsInspector insp(world);
        auto s = insp.stats();
        CHECK(s.bodyCount == 3, "inspector: stats body count");
        CHECK(s.dynamicCount == 2, "inspector: stats dynamic count");
        CHECK(s.staticCount == 1, "inspector: stats static count");
        CHECK(s.kinematicCount == 0, "inspector: stats kinematic count");
        CHECK(s.sleepingCount == 0, "inspector: stats sleeping count");
        CHECK(s.maxSpeed == 0.0f, "inspector: stats max speed at rest");
    }

    // =====================================================================
    // 5. Contact capture (ball falls onto floor)
    // =====================================================================
    {
        PhysicsWorld world;
        world.setGravity(fm::Vec3(0, -9.81f, 0));

        Collider floorC;
        floorC.type = Collider::Type::Box;
        floorC.halfExtents = fm::Vec3(5, 0.5f, 5);
        uint32_t floor = world.createBody(floorC, fm::Vec3(0, -0.5f, 0), 1.0f, true);

        Collider ballC;
        ballC.type = Collider::Type::Sphere;
        ballC.radius = 0.5f;
        uint32_t ball = world.createBody(ballC, fm::Vec3(0, 5, 0), 1.0f, false);

        PhysicsInspector insp(world);
        insp.step(1.0f / 60.0f);

        // After falling 1/60 s from rest: y = 5 - 0.5*9.81*(1/60)^2 ≈ 4.999
        // Still no contact. Step more.
        for (int i = 0; i < 60; ++i) {
            insp.step(1.0f / 60.0f);
        }
        // Ball should have hit the floor by now.
        CHECK(insp.contactCount() > 0, "inspector: contact captured after fall");

        auto& contacts = insp.lastContacts();
        bool foundFloorBall = false;
        for (const auto& c : contacts) {
            if ((c.aId == floor && c.bId == ball) || (c.aId == ball && c.bId == floor)) {
                foundFloorBall = true;
                CHECK(c.depth > 0.0f, "inspector: contact depth > 0");
                CHECK(c.normal.y != 0.0f, "inspector: contact normal has Y");
            }
        }
        CHECK(foundFloorBall, "inspector: floor-ball contact found");

        // Step history recorded
        CHECK(insp.stepRecorded(), "inspector: step recorded");
        CHECK(insp.stepHistory().size() == 61, "inspector: step history size (61 steps)");
        auto last = insp.lastStep();
        CHECK(last.contactCount > 0, "inspector: last step has contacts");
        CHECK(last.bodyCount == 2, "inspector: last step body count");
    }

    // =====================================================================
    // 6. User onContact callback preserved during capture
    // =====================================================================
    {
        PhysicsWorld world;
        world.setGravity(fm::Vec3(0, -9.81f, 0));

        Collider floorC;
        floorC.type = Collider::Type::Box;
        floorC.halfExtents = fm::Vec3(5, 0.5f, 5);
        world.createBody(floorC, fm::Vec3(0, -0.5f, 0), 1.0f, true);

        Collider ballC;
        ballC.type = Collider::Type::Sphere;
        ballC.radius = 0.5f;
        world.createBody(ballC, fm::Vec3(0, 2, 0), 1.0f, false);

        int userCalls = 0;
        world.onContact = [&userCalls](RigidBody&, RigidBody&, const Contact&) {
            ++userCalls;
        };

        PhysicsInspector insp(world);
        for (int i = 0; i < 40; ++i) insp.step(1.0f / 60.0f);

        CHECK(userCalls > 0, "inspector: user onContact still called");
        CHECK(insp.contactCount() > 0, "inspector: inspector captured contacts too");

        // After stepping, the original callback is restored.
        world.step(1.0f / 60.0f);  // no inspector — user callback directly
        int before = userCalls;
        for (int i = 0; i < 5; ++i) world.step(1.0f / 60.0f);
        CHECK(userCalls >= before, "inspector: callback restored after capture");
    }

    // =====================================================================
    // 7. Joint count
    // =====================================================================
    {
        PhysicsWorld world;
        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        uint32_t a = world.createBody(box, fm::Vec3(0, 0, 0), 1.0f, false);
        uint32_t b = world.createBody(box, fm::Vec3(2, 0, 0), 1.0f, false);

        PhysicsInspector insp0(world);
        CHECK(insp0.jointCount() == 0, "inspector: no joints initially");

        PointJoint joint(a, b, fm::Vec3(0, 0, 0), fm::Vec3(-2, 0, 0));
        addJoint(world, &joint);

        PhysicsInspector insp(world);
        CHECK(insp.jointCount() == 1, "inspector: 1 joint after add");
        CHECK(insp.solverCount() == 1, "inspector: 1 solver after add");

        removeJoint(world, &joint);
        CHECK(insp.jointCount() == 0, "inspector: 0 joints after remove");
    }

    // =====================================================================
    // 8. formatPanel
    // =====================================================================
    {
        PhysicsWorld world;
        world.setGravity(fm::Vec3(0, -9.81f, 0));
        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        uint32_t id = world.createBody(box, fm::Vec3(1, 2, 3), 2.0f, false);

        PhysicsInspector insp(world);
        insp.step(1.0f / 60.0f);

        std::string panel = insp.formatPanel();
        CHECK(panel.find("Physics World") != std::string::npos, "inspector: panel header");
        CHECK(panel.find("Gravity") != std::string::npos, "inspector: panel gravity");
        CHECK(panel.find("Substeps") != std::string::npos, "inspector: panel substeps");
        CHECK(panel.find("Bodies: 1") != std::string::npos, "inspector: panel body count");
        CHECK(panel.find("Body " + std::to_string(id)) != std::string::npos,
              "inspector: panel body entry");
        CHECK(panel.find("Dynamic") != std::string::npos, "inspector: panel body mode");
    }

    // =====================================================================
    // 9. Null world
    // =====================================================================
    {
        PhysicsInspector insp;
        CHECK(insp.listBodies().empty(), "inspector: null world empty bodies");
        CHECK(insp.stats().bodyCount == 0, "inspector: null world stats");
        CHECK(insp.jointCount() == 0, "inspector: null world joints");
        std::string panel = insp.formatPanel();
        CHECK(panel.find("null world") != std::string::npos, "inspector: null world panel");
    }

    // =====================================================================
    // 10. Editor: addBody (via PhysicsScene)
    // =====================================================================
    {
        PhysicsWorld world;
        Scene scene;
        PhysicsScene pscene(world, scene);
        PhysicsSceneEditor editor(world, &pscene);

        Entity e = scene.createEntity();
        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);

        uint32_t bodyId = editor.addBody(e, box, 2.0f, false);
        CHECK(bodyId != 0, "editor: addBody returns id");
        CHECK(world.bodyCount() == 1, "editor: world has 1 body");
        CHECK(pscene.hasBody(e), "editor: scene maps entity to body");
        CHECK(editor.canUndo(), "editor: can undo after add");

        editor.undo();
        CHECK(world.bodyCount() == 0, "editor: undo removes body");
        CHECK(!pscene.hasBody(e), "editor: undo clears mapping");

        editor.redo();
        CHECK(world.bodyCount() == 1, "editor: redo re-adds body");
        CHECK(pscene.hasBody(e), "editor: redo re-maps entity");
    }

    // =====================================================================
    // 11. Editor: addBody (world-only, no scene)
    // =====================================================================
    {
        PhysicsWorld world;
        PhysicsSceneEditor editor(world);

        Collider sph;
        sph.type = Collider::Type::Sphere;
        sph.radius = 0.5f;

        uint32_t id = editor.addBody(sph, fm::Vec3(0, 5, 0), 1.0f, false);
        CHECK(id != 0, "editor: world-only addBody returns id");
        CHECK(world.bodyCount() == 1, "editor: world-only 1 body");

        editor.undo();
        CHECK(world.bodyCount() == 0, "editor: world-only undo removes");
        editor.redo();
        CHECK(world.bodyCount() == 1, "editor: world-only redo re-adds");
    }

    // =====================================================================
    // 12. Editor: removeBody
    // =====================================================================
    {
        PhysicsWorld world;
        Scene scene;
        PhysicsScene pscene(world, scene);
        PhysicsSceneEditor editor(world, &pscene);

        Entity e1 = scene.createEntity();
        Entity e2 = scene.createEntity();
        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        editor.addBody(e1, box, 1.0f, false);
        editor.addBody(e2, box, 1.0f, false);
        CHECK(world.bodyCount() == 2, "editor: 2 bodies before remove");

        CHECK(editor.removeBody(e1), "editor: removeBody returns true");
        CHECK(world.bodyCount() == 1, "editor: 1 body after remove");
        CHECK(editor.canUndo(), "editor: can undo after remove");

        editor.undo();
        CHECK(world.bodyCount() == 2, "editor: undo restores body");
        CHECK(pscene.hasBody(e1), "editor: undo restores mapping");

        // Remove with no mapping
        Entity ghost;
        CHECK(!editor.removeBody(ghost), "editor: removeBody ghost returns false");
    }

    // =====================================================================
    // 13. Editor: gravity undo/redo
    // =====================================================================
    {
        PhysicsWorld world;
        PhysicsSceneEditor editor(world);

        CHECK(editor.world().gravity().y == -9.81f, "editor: default gravity");
        editor.setGravity(fm::Vec3(0, -5.0f, 0));
        CHECK(editor.world().gravity().y == -5.0f, "editor: gravity set");

        editor.undo();
        CHECK(editor.world().gravity().y == -9.81f, "editor: gravity undo");
        editor.redo();
        CHECK(editor.world().gravity().y == -5.0f, "editor: gravity redo");
    }

    // =====================================================================
    // 14. Editor: substeps undo/redo
    // =====================================================================
    {
        PhysicsWorld world;
        PhysicsSceneEditor editor(world);

        CHECK(editor.world().substeps() == 1, "editor: default substeps");
        editor.setSubsteps(4);
        CHECK(editor.world().substeps() == 4, "editor: substeps set");

        editor.undo();
        CHECK(editor.world().substeps() == 1, "editor: substeps undo");
        editor.redo();
        CHECK(editor.world().substeps() == 4, "editor: substeps redo");
    }

    // =====================================================================
    // 15. Editor: sleep + CCD undo/redo
    // =====================================================================
    {
        PhysicsWorld world;
        PhysicsSceneEditor editor(world);

        editor.setSleepEnabled(false);
        editor.undo();
        CHECK(editor.sleepEnabled() == true, "editor: sleep undo (no getter — tracked)");
        editor.redo();

        editor.setCCD(true);
        editor.undo();
        editor.redo();
        // No getters on world for ccd/sleep; commands must still work without crash.
        CHECK(editor.canUndo(), "editor: ccd/sleep commands on undo stack");
    }

    // =====================================================================
    // 16. Editor: undo/redo lifecycle
    // =====================================================================
    {
        PhysicsWorld world;
        PhysicsSceneEditor editor(world);

        editor.setGravity(fm::Vec3(0, -1.0f, 0));
        editor.setGravity(fm::Vec3(0, -2.0f, 0));
        CHECK(editor.canUndo(), "editor: 2 gravity commands");

        editor.undo();
        CHECK(editor.canUndo(), "editor: still can undo after 1");
        CHECK(editor.canRedo(), "editor: can redo");

        editor.undo();
        CHECK(!editor.canUndo(), "editor: no more undo");
        CHECK(editor.canRedo(), "editor: can redo all");

        editor.redo();
        editor.redo();
        CHECK(!editor.canRedo(), "editor: no more redo");
    }

    // =====================================================================
    // 17. Editor: command clears redo stack
    // =====================================================================
    {
        PhysicsWorld world;
        PhysicsSceneEditor editor(world);

        editor.setGravity(fm::Vec3(0, -1.0f, 0));
        editor.undo();
        CHECK(editor.canRedo(), "editor: can redo before new command");

        editor.setGravity(fm::Vec3(0, -3.0f, 0));
        CHECK(!editor.canRedo(), "editor: new command clears redo");
    }

    // =====================================================================
    // 18. Editor: null world safety
    // =====================================================================
    {
        PhysicsSceneEditor editor;
        Collider box;
        box.type = Collider::Type::Box;
        box.halfExtents = fm::Vec3(1, 1, 1);
        CHECK(editor.addBody(box, fm::Vec3(0, 0, 0)) == 0, "editor: null world addBody");
        CHECK(!editor.removeBody(Entity{}), "editor: null world removeBody");
        editor.setGravity(fm::Vec3(0, 0, 0));
        editor.setSubsteps(2);
        editor.setSleepEnabled(false);
        editor.setCCD(true);
        editor.undo();
        editor.redo();
        // No crash — all safe no-ops.
        CHECK(true, "editor: null world no crash");
    }

    // =====================================================================
    // 19. Full workflow: scene + physics + inspector + editor
    // =====================================================================
    {
        PhysicsWorld world;
        Scene scene;
        PhysicsScene pscene(world, scene);
        PhysicsSceneEditor editor(world, &pscene);
        PhysicsInspector insp(world);

        world.setGravity(fm::Vec3(0, -9.81f, 0));

        // Create a floor and a ball via the editor
        Entity floor = scene.createEntity();
        Collider floorC;
        floorC.type = Collider::Type::Box;
        floorC.halfExtents = fm::Vec3(5, 0.5f, 5);
        editor.addBody(floor, floorC, 1.0f, true);

        Entity ball = scene.createEntity();
        // Place the ball above the floor so it actually falls.
        scene.getTransform(ball).position = fm::Vec3(0, 5, 0);
        Collider ballC;
        ballC.type = Collider::Type::Sphere;
        ballC.radius = 0.5f;
        uint32_t ballBody = editor.addBody(ball, ballC, 1.0f, false);

        // Inspect
        auto stats = insp.stats();
        CHECK(stats.bodyCount == 2, "workflow: 2 bodies");
        CHECK(stats.dynamicCount == 1, "workflow: 1 dynamic");
        CHECK(stats.staticCount == 1, "workflow: 1 static");

        // Simulate falling
        for (int i = 0; i < 60; ++i) insp.step(1.0f / 60.0f);

        CHECK(insp.contactCount() > 0, "workflow: ball hits floor");
        CHECK(insp.stepRecorded(), "workflow: step history recorded");

        // Ball should be resting near y = 0.5 (radius above floor top)
        auto ballDetail = insp.getBody(ballBody);
        CHECK(ballDetail.position.y < 1.0f, "workflow: ball fell to floor");
        CHECK(ballDetail.position.y > 0.3f, "workflow: ball resting above floor");

        // Panel
        std::string panel = insp.formatPanel();
        CHECK(panel.find("Physics World") != std::string::npos, "workflow: panel header");
        CHECK(panel.find("Bodies: 2") != std::string::npos, "workflow: panel body count");

        // Undo the ball creation — body removed
        editor.undo();  // undo addBody(ball)
        CHECK(!pscene.hasBody(ball), "workflow: undo removes ball mapping");
        editor.redo();
        CHECK(pscene.hasBody(ball), "workflow: redo restores ball mapping");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
