// FM Engine — Step 24i: Editor End-to-End Workflow & Roundtrip test.
//
// Wires together ALL editor tools (Steps 24c–24h) with the core engine
// systems in a realistic multi-phase workflow:
//
//   Phase 1: Scene + Hierarchy — create entities, build hierarchy,
//            verify SceneInspector + HierarchyEditor agree.
//   Phase 2: Physics — add bodies via PhysicsSceneEditor, step world,
//            verify PhysicsInspector stats, contacts, step history.
//   Phase 3: Flow — build a graph, wire nodes, execute, verify
//            FlowInspector execution state and output values.
//   Phase 4: Serialization roundtrip — serialize scene, deserialize
//            into a fresh scene, diff, verify no drift.
//   Phase 5: Editor commands — reparent, batch destroy, undo/redo
//            across scene + physics, verify consistency.
//   Phase 6: Full integration — all inspectors report consistent
//            state after the complete workflow.

#include <editor/Editor.h>
#include <editor/HierarchyEditor.h>
#include <editor/HierarchyEditor.h>
#include <editor/FlowInspector.h>
#include <editor/PhysicsInspector.h>
#include <editor/SceneInspector.h>
#include <core/EngineLoop.h>
#include <ecs/Scene.h>
#include <physics/Physics.h>
#include <physics/PhysicsScene.h>
#include <scripting/Flow.h>

#include <cstdio>
#include <string>
#include <vector>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

// ============================================================================
// Test node helpers
// ============================================================================
class TestNode : public fm::FlowNode {
public:
    TestNode(const std::string& t, const std::string& l) {
        type = t;
        label = l;
        fm::FlowPin in;
        in.name = "in";
        in.type = fm::PinType::Float;
        inputs.push_back(in);
        fm::FlowPin out;
        out.name = "out";
        out.type = fm::PinType::Float;
        outputs.push_back(out);
    }
    void execute(fm::FlowContext& ctx) override {
        outputs[0].floatValue = inputs[0].floatValue * 2.0f;
    }
};

class SourceNode : public fm::FlowNode {
public:
    SourceNode() {
        type = "Source";
        label = "Source";
        fm::FlowPin out;
        out.name = "out";
        out.type = fm::PinType::Float;
        out.floatValue = 42.0f;
        outputs.push_back(out);
    }
    void execute(fm::FlowContext&) override {}
};

// ============================================================================
// Main
// ============================================================================
int main() {
    using namespace fm;

    // =====================================================================
    // Phase 1: Scene + Hierarchy
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor hier(&scene);

        // Create nodes via HierarchyEditor
        Entity root = hier.createNode("Root");
        Entity child = hier.createNode("Child", root);
        Entity grandchild = hier.createNode("Grandchild", child);

        CHECK(scene.entityCount() == 3, "workflow: 3 entities created via hierarchy");

        // Verify hierarchy tree via HierarchyView
        HierarchyView hview(&scene);
        auto tree = hview.buildTree();
        CHECK(tree.size() == 1, "workflow: hierarchy tree has 1 root");
        CHECK(tree[0].entity.isValid(), "workflow: root entity valid");
        CHECK(tree[0].children.size() == 1, "workflow: root has 1 child");

        // Verify SceneInspector agrees
        SceneInspector sinsp(scene);
        auto entities = sinsp.listEntities();
        CHECK(entities.size() == 3, "workflow: inspector sees 3 entities");

        auto hs = sinsp.hierarchyStats();
        CHECK(hs.totalEntities == 3, "workflow: hierarchy stats 3 entities");
        CHECK(hs.rootCount == 1, "workflow: hierarchy stats 1 root");
        CHECK(hs.maxDepth == 2, "workflow: hierarchy stats max depth 2");

        // Verify HierarchyView flat list
        auto flat = hview.flatList();
        CHECK(flat.size() == 3, "workflow: flat list has 3 entries");
    }

    // =====================================================================
    // Phase 2: Physics — bodies, stepping, contacts
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        PhysicsScene pscene(world, scene);
        HierarchyEditor hier(&scene);
        PhysicsSceneEditor physEditor(world, &pscene);
        PhysicsInspector physInsp(world);

        world.setGravity(fm::Vec3(0, -9.81f, 0));

        // Create a hierarchy with physics
        Entity root = hier.createNode("Ground");
        Entity ball = hier.createNode("Ball", root);

        // Place ball above ground
        scene.getTransform(ball).position = fm::Vec3(0, 5, 0);

        // Add physics bodies
        Collider groundC;
        groundC.type = Collider::Type::Box;
        groundC.halfExtents = fm::Vec3(5, 0.5f, 5);
        physEditor.addBody(root, groundC, 1.0f, true);

        Collider ballC;
        ballC.type = Collider::Type::Sphere;
        ballC.radius = 0.5f;
        uint32_t ballBody = physEditor.addBody(ball, ballC, 1.0f, false);

        // Verify physics inspector sees the bodies
        auto pstats = physInsp.stats();
        CHECK(pstats.bodyCount == 2, "workflow: physics 2 bodies");
        CHECK(pstats.dynamicCount == 1, "workflow: physics 1 dynamic");
        CHECK(pstats.staticCount == 1, "workflow: physics 1 static");

        // Verify physics is linked to scene
        CHECK(pscene.hasBody(root), "workflow: ground has physics body");
        CHECK(pscene.hasBody(ball), "workflow: ball has physics body");

        // Step the world and verify ball falls
        for (int i = 0; i < 60; ++i) {
            physInsp.step(1.0f / 60.0f);
        }

        CHECK(physInsp.contactCount() > 0, "workflow: ball contacts ground");
        CHECK(physInsp.stepRecorded(), "workflow: physics step history recorded");

        // Verify ball position after falling
        auto ballDetail = physInsp.getBody(ballBody);
        CHECK(ballDetail.position.y < 1.5f, "workflow: ball fell to ground");
        CHECK(ballDetail.position.y > 0.3f, "workflow: ball resting above ground");

        // Verify auto-sync: physics state reflected in scene transform
        pscene.syncToTransforms();
        const Transform& ballT = scene.getTransform(ball);
        CHECK(ballT.position.y < 1.5f, "workflow: scene transform synced from physics");

        // Verify formatPanel
        std::string panel = physInsp.formatPanel();
        CHECK(panel.find("Physics World") != std::string::npos, "workflow: physics panel header");
        CHECK(panel.find("Bodies: 2") != std::string::npos, "workflow: physics panel body count");

        // Verify SceneInspector still consistent
        SceneInspector sinsp(scene);
        CHECK(sinsp.meta().entityCount == 2, "workflow: scene still 2 entities after physics");
    }

    // =====================================================================
    // Phase 3: Flow Graph — build, wire, execute, inspect
    // =====================================================================
    {
        Scene scene;
        FlowGraph graph;
        FlowExecutor executor;
        FlowContext ctx;
        FlowGraphEditor flowEditor(&graph);
        FlowInspector flowInsp(&graph);

        // Build a 3-node chain: Source -> Test1 -> Test2
        // Add nodes directly (FlowGraphEditor uses GenericFlowNode which
        // doesn't execute — for execution tests, use graph.addNode).
        int src = graph.addNode(std::make_unique<SourceNode>());
        int t1 = graph.addNode(std::make_unique<TestNode>("Test", "Double1"));
        int t2 = graph.addNode(std::make_unique<TestNode>("Test", "Double2"));

        CHECK(graph.nodeCount() == 3, "workflow: flow 3 nodes");
        graph.addWire(src, 0, t1, 0);
        graph.addWire(t1, 0, t2, 0);
        CHECK(graph.wireCount() == 2, "workflow: flow 2 wires");

        // Verify FlowInspector sees the graph
        auto fstats = flowInsp.stats();
        CHECK(fstats.nodeCount == 3, "workflow: flow inspector 3 nodes");
        CHECK(fstats.wireCount == 2, "workflow: flow inspector 2 wires");

        auto nodes = flowInsp.listNodes();
        CHECK(nodes.size() == 3, "workflow: flow inspector node list size");
        CHECK(nodes[0].type == "Source", "workflow: flow inspector node 0 type");

        // Execute
        CHECK(flowEditor.runGraph(executor, ctx, &flowInsp), "workflow: flow execution succeeds");

        // Verify execution state
        auto execState = flowInsp.getExecutionState();
        CHECK(execState.hasExecuted, "workflow: flow execution recorded");
        CHECK(execState.lastRunSuccessful, "workflow: flow execution successful");
        CHECK(execState.executedNodeCount == 3, "workflow: flow 3 nodes executed");

        // Verify value propagation: 42 * 2 * 2 = 168
        const FlowNode* t2Node = graph.node(t2);
        CHECK(t2Node != nullptr, "workflow: flow node t2 exists");
        CHECK(t2Node->outputs[0].floatValue == 168.0f,
              "workflow: flow value propagated (42*2*2=168)");

        // Verify formatPanel
        std::string panel = flowInsp.formatPanel();
        CHECK(panel.find("Flow Graph") != std::string::npos, "workflow: flow panel header");
        CHECK(panel.find("Nodes: 3") != std::string::npos, "workflow: flow panel node count");
    }

    // =====================================================================
    // Phase 4: Serialization roundtrip
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor hier(&scene);

        // Build a hierarchy
        Entity root = hier.createNode("Root");
        Entity child = hier.createNode("Child", root);
        scene.getTransform(root).position = fm::Vec3(1, 2, 3);
        scene.getTransform(child).position = fm::Vec3(4, 5, 6);

        SceneInspector sinsp(scene);
        SceneSerializer ser(scene);

        // Serialize
        std::string json = ser.serialize();
        CHECK(!json.empty(), "workflow: serialize produces JSON");

        // Deserialize into fresh scene
        Scene scene2;
        SceneSerializer ser2(scene2);
        CHECK(ser2.deserialize(json), "workflow: deserialize succeeds");
        CHECK(scene2.entityCount() == 2, "workflow: 2 entities after deserialize");

        // Verify positions preserved
        bool found1 = false, found2 = false;
        scene2.forEachEntity([&](const Entity& e, const Transform& t) {
            if (t.position.x == 1.0f && t.position.y == 2.0f && t.position.z == 3.0f)
                found1 = true;
            if (t.position.x == 4.0f && t.position.y == 5.0f && t.position.z == 6.0f)
                found2 = true;
        });
        CHECK(found1, "workflow: serialized position 1 preserved");
        CHECK(found2, "workflow: serialized position 2 preserved");

        // Diff: no changes
        auto diff = ser2.diffAgainstJson(json);
        CHECK(diff.positionChanged == 0, "workflow: no position drift after roundtrip");
        CHECK(diff.entityCountA == 2 && diff.entityCountB == 2, "workflow: diff counts match");

        // Inspect scene2
        SceneInspector sinsp2(scene2);
        auto hs2 = sinsp2.hierarchyStats();
        CHECK(hs2.totalEntities == 2, "workflow: scene2 hierarchy stats");
    }

    // =====================================================================
    // Phase 5: Editor commands — undo/redo across scene + physics
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        PhysicsScene pscene(world, scene);
        HierarchyEditor hier(&scene);
        PhysicsSceneEditor physEditor(world, &pscene);
        PhysicsInspector physInsp(world);
        SceneInspector sinsp(scene);

        // Create hierarchy
        Entity a = hier.createNode("A");
        Entity b = hier.createNode("B", a);

        // Add physics to b
        Collider boxC;
        boxC.type = Collider::Type::Box;
        boxC.halfExtents = fm::Vec3(1, 1, 1);
        uint32_t bBody = physEditor.addBody(b, boxC, 1.0f, false);

        CHECK(scene.entityCount() == 2, "workflow: 2 entities before undo");
        CHECK(world.bodyCount() == 1, "workflow: 1 body before undo");

        // Undo the physics addBody
        physEditor.undo();
        CHECK(world.bodyCount() == 0, "workflow: undo removes physics body");
        CHECK(!pscene.hasBody(b), "workflow: undo clears physics mapping");
        CHECK(scene.entityCount() == 2, "workflow: entities still present after physics undo");

        // Redo
        physEditor.redo();
        CHECK(world.bodyCount() == 1, "workflow: redo re-adds physics body");
        CHECK(pscene.hasBody(b), "workflow: redo re-maps physics");

        // Hierarchy reparent with undo. Reparenting to the current parent is
        // a no-op and records no history entry (Godot behaviour); a real
        // reparent (b -> scene root) round-trips through undo/redo.
        std::size_t undoBefore = scene.undoCount();
        CHECK(!hier.reparentNode(b, a), "workflow: same-parent reparent is a no-op");
        CHECK(scene.undoCount() == undoBefore, "workflow: no-op reparent records no undo step");
        CHECK(scene.getHierarchy(b).parent == a, "workflow: hierarchy parent is a");

        CHECK(hier.reparentNode(b, nullEntity), "workflow: reparent b to the scene root");
        CHECK(!scene.getHierarchy(b).parent.isValid(), "workflow: b is now a root");

        hier.undo();
        CHECK(scene.getHierarchy(b).parent == a, "workflow: hierarchy undo (parent was a)");

        hier.redo();
        CHECK(!scene.getHierarchy(b).parent.isValid(), "workflow: hierarchy redo");
        hier.undo();
        CHECK(scene.getHierarchy(b).parent == a, "workflow: parent restored for the checks below");

        // Verify inspectors agree
        CHECK(sinsp.meta().entityCount == 2, "workflow: scene inspector consistent");
        CHECK(physInsp.stats().bodyCount == 1, "workflow: physics inspector consistent");
    }

    // =====================================================================
    // Phase 6: Full integration — all systems in one workflow
    // =====================================================================
    {
        // EngineLoop for timekeeping
        EngineLoop loop;
        loop.start();

        Scene scene;
        PhysicsWorld world;
        PhysicsScene pscene(world, scene);
        HierarchyEditor hier(&scene);
        PhysicsSceneEditor physEditor(world, &pscene);
        PhysicsInspector physInsp(world);
        SceneInspector sinsp(scene);

        // Flow system
        FlowGraph graph;
        FlowExecutor executor;
        FlowContext ctx;
        FlowGraphEditor flowEditor(&graph);
        FlowInspector flowInsp(&graph);

        world.setGravity(fm::Vec3(0, -9.81f, 0));

        // --- Build a complete scene ---
        Entity ground = hier.createNode("Ground");
        Entity wall = hier.createNode("Wall", ground);
        Entity ball = hier.createNode("Ball", ground);
        scene.getTransform(wall).position = fm::Vec3(2, 0, 0);
        scene.getTransform(ball).position = fm::Vec3(0, 5, 0);

        // Add physics
        Collider groundC;
        groundC.type = Collider::Type::Box;
        groundC.halfExtents = fm::Vec3(5, 0.5f, 5);
        physEditor.addBody(ground, groundC, 1.0f, true);

        Collider wallC;
        wallC.type = Collider::Type::Box;
        wallC.halfExtents = fm::Vec3(0.5f, 2, 2);
        physEditor.addBody(wall, wallC, 1.0f, true);

        Collider ballC;
        ballC.type = Collider::Type::Sphere;
        ballC.radius = 0.5f;
        uint32_t ballBody = physEditor.addBody(ball, ballC, 1.0f, false);

        // --- Build a flow graph ---
        int src = graph.addNode(std::make_unique<SourceNode>());
        int dbl = graph.addNode(std::make_unique<TestNode>("Test", "Double"));
        graph.addWire(src, 0, dbl, 0);

        // --- Verify all inspectors agree ---
        CHECK(sinsp.meta().entityCount == 3, "integration: scene 3 entities");
        CHECK(physInsp.stats().bodyCount == 3, "integration: physics 3 bodies");
        CHECK(flowInsp.stats().nodeCount == 2, "integration: flow 2 nodes");
        CHECK(flowInsp.stats().wireCount == 1, "integration: flow 1 wire");

        // --- Run multiple frames ---
        for (int frame = 0; frame < 30; ++frame) {
            // Physics step
            physInsp.step(1.0f / 60.0f);

            // Flow execution
            flowEditor.runGraph(executor, ctx, &flowInsp);

            // Sync physics to scene
            pscene.syncToTransforms();
        }

        // --- Verify final state ---
        CHECK(physInsp.contactCount() > 0, "integration: ball contacts ground");
        CHECK(physInsp.stepHistory().size() == 30, "integration: 30 physics steps");

        auto execState = flowInsp.getExecutionState();
        CHECK(execState.hasExecuted, "integration: flow executed");
        CHECK(execState.lastRunSuccessful, "integration: flow execution successful");

        // --- Serialize scene ---
        SceneSerializer ser(scene);
        std::string json = ser.serialize();
        CHECK(!json.empty(), "integration: scene serialized");

        // --- Serialize flow graph ---
        std::string flowJson = graph.serialize();
        CHECK(!flowJson.empty(), "integration: flow serialized");

        // --- Serialize physics state summary ---
        std::string physPanel = physInsp.formatPanel();
        CHECK(physPanel.find("Physics World") != std::string::npos, "integration: physics panel");

        // --- Serialize scene panel ---
        std::string scenePanel = sinsp.formatPanel();
        CHECK(scenePanel.find("Scene") != std::string::npos, "integration: scene panel");

        // --- Deserialize into fresh scene and verify ---
        Scene scene2;
        SceneSerializer ser2(scene2);
        CHECK(ser2.deserialize(json), "integration: scene deserialized");
        CHECK(scene2.entityCount() == 3, "integration: 3 entities after deserialize");

        // --- Full consistency check across all inspectors ---
        SceneInspector sinsp2(scene2);
        CHECK(sinsp2.meta().entityCount == 3, "integration: scene2 inspector consistent");

        // --- EngineLoop still running ---
        loop.tick();
        CHECK(loop.shouldRun(), "integration: engine loop still running");
        loop.stop();
        CHECK(!loop.shouldRun(), "integration: engine loop stopped");
    }

    // =====================================================================
    // Phase 7: Error handling — invalid operations
    // =====================================================================
    {
        Scene scene;
        PhysicsWorld world;
        PhysicsScene pscene(world, scene);
        HierarchyEditor hier(&scene);
        PhysicsSceneEditor physEditor(world, &pscene);
        SceneEditor senEditor(scene);

        // Remove non-existent body
        Entity ghost;
        CHECK(!physEditor.removeBody(ghost), "workflow: remove ghost body fails");

        // Reparent to invalid entity
        Entity e = hier.createNode("E");
        senEditor.reparent(e, Entity{0, 0});
        // Entity{0,0} is nullEntity — parent stays as-is
        CHECK(scene.getHierarchy(e).parent == nullEntity, "workflow: reparent to null is no-op");

        // Undo/redo on empty stacks
        senEditor.undo();
        senEditor.redo();
        CHECK(true, "workflow: undo/redo on empty stack no crash");

        // Phys editor undo/redo on empty
        physEditor.undo();
        physEditor.redo();
        CHECK(true, "workflow: physics undo/redo on empty no crash");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
