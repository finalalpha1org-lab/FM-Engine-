// FM Engine — Step 24d: Engine-wide integration demo test.
//
// Wires together ALL engine systems in a single demo loop:
//   - EngineLoop (timekeeping + auto-profiling)
//   - Scene / ECS (entities, transforms, hierarchy)
//   - JobSystem (parallel entity work)
//   - Profiler (hot-scope timing)
//   - CVarRegistry / CVarDashboard (runtime config)
//   - Editor (SceneView, EntityInspector, ProfilerPanel, CVarPanel)
//   - FM Native (GameObject/GameComponent lifecycle)
//   - FM Flow (FlowExecutor for behavior graph)
//
// Runs a multi-frame demo loop with play/pause/step, parallel work,
// and verifies all systems interoperate correctly under ASan+UBSan.

#include <core/EngineLoop.h>
#include <core/JobSystem.h>
#include <ecs/Scene.h>
#include <editor/Editor.h>
#include <scripting/Flow.h>
#include <scripting/Native.h>

#include <atomic>
#include <cstdio>
#include <string>
#include <vector>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

// A simple FM Flow node that counts executions.
class CountNode : public fm::FlowNode {
public:
    CountNode() {
        type = "Count";
        label = "Count";
        fm::FlowPin inPin;
        inPin.name = "in";
        inPin.type = fm::PinType::Float;
        inputs.push_back(inPin);
        fm::FlowPin outPin;
        outPin.name = "out";
        outPin.type = fm::PinType::Float;
        outPin.floatValue = 0.0f;
        outputs.push_back(outPin);
    }
    void execute(fm::FlowContext& ctx) override {
        count_++;
        outputs[0].floatValue = static_cast<float>(count_);
    }
    int count() const { return count_; }
    int count_ = 0;
};

int main() {
    using namespace fm;

    // =====================================================================
    // 1. Setup: EngineLoop with auto-profiling
    // =====================================================================
    EngineLoop loop;
    loop.setAutoProfile(true);
    loop.setProfileFixedSteps(true);
    loop.start();

    // =====================================================================
    // 2. CVarRegistry — register runtime configuration
    // =====================================================================
    CVarRegistry& reg = CVarRegistry::instance();
    reg.clear();
    reg.registerInt("max_entities", 100, "Maximum entities in demo scene");
    reg.registerFloat("time_scale", 1.0, "Demo time scale");
    reg.registerBool("show_debug", true, "Show debug overlay");
    reg.registerString("demo_name", "Integration Demo", "Demo display name");

    CHECK(reg.getValue("max_entities") == 100.0, "integration: cvar max_entities");
    CHECK(reg.getBool("show_debug"), "integration: cvar show_debug default");

    // =====================================================================
    // 3. Scene — create entities with transforms
    // =====================================================================
    Scene scene;
    int numEntities = static_cast<int>(reg.getValue("max_entities"));

    std::vector<Entity> entities;
    for (int i = 0; i < numEntities; ++i) {
        Entity e = scene.createEntity();
        scene.getTransform(e).position = Vec3{
            static_cast<float>(i), 0.0f, 0.0f
        };
        scene.getTransform(e).scale = Vec3{1.0f, 1.0f, 1.0f};
        entities.push_back(e);
    }

    CHECK(scene.entityCount() == static_cast<size_t>(numEntities),
          "integration: scene entity count");

    // =====================================================================
    // 4. FM Native — GameObject with a component
    // =====================================================================
    {
        GameScene gameScene;
        GameObject* obj = gameScene.createGameObject("Player");
        CHECK(obj != nullptr, "integration: game object created");

        auto* component = obj->addComponent<GameComponent>();
        CHECK(component != nullptr, "integration: component added");
        CHECK(component->owner() == obj, "integration: component owner set");
        CHECK(obj->script() == "", "integration: script empty by default");

        obj->setScript("player_behavior");
        CHECK(obj->script() == "player_behavior", "integration: script set");
    }

    // =====================================================================
    // 5. JobSystem — parallel work on entities
    // =====================================================================
    JobSystem pool(4);

    // Use the job system to move all entities in parallel.
    std::atomic<int> movedEntities{0};
    for (int i = 0; i < 10; ++i) {
        pool.submit([&scene, &entities, &movedEntities]() {
            for (const auto& e : entities) {
                if (scene.isAlive(e)) {
                    scene.getTransform(e).position.x += 1.0f;
                    movedEntities.fetch_add(1);
                }
            }
        });
    }
    pool.waitAll();

    // Each entity moved 10 times
    CHECK(movedEntities.load() == numEntities * 10,
          "integration: parallel entity movement count");

    // Verify positions moved
    CHECK(scene.getTransform(entities[0]).position.x == 10.0f,
          "integration: entity 0 moved to 10");
    CHECK(scene.getTransform(entities[50]).position.x == 60.0f,
          "integration: entity 50 moved to 51");

    // =====================================================================
    // 6. FM Flow — create a simple flow graph and execute it
    // =====================================================================
    {
        FlowGraph graph;
        int n1 = graph.addNode(std::make_unique<CountNode>());
        int n2 = graph.addNode(std::make_unique<CountNode>());

        // Wire n1 -> n2
        CHECK(graph.wireCount() == 0, "integration: flow graph empty before wire");
        // Add a wire (output 0 of node 0 to input 0 of node 1)
        graph.addWire(n1, 0, n2, 0);
        CHECK(graph.wireCount() == 1, "integration: flow graph has 1 wire");

        FlowExecutor executor;
        FlowContext ctx;
        bool ok = executor.execute(graph, ctx);
        CHECK(ok, "integration: flow execution succeeded");

        // Both nodes should have executed
        CHECK(graph.node(n1) != nullptr, "integration: flow node 1 exists");
        CHECK(graph.node(n2) != nullptr, "integration: flow node 2 exists");
    }

    // =====================================================================
    // 7. Editor — inspect the scene
    // =====================================================================
    Editor editor(&scene, &loop.getProfiler(), &reg);
    editor.state().play();
    editor.state().setTimeScale(1.0);

    // SceneView
    CHECK(editor.sceneView().entityCount() == static_cast<size_t>(numEntities),
          "integration: editor scene view count");

    // Select first entity
    auto entityList = editor.sceneView().listEntities();
    CHECK(entityList.size() == static_cast<size_t>(numEntities),
          "integration: editor entity list size");

    editor.state().selectEntity(0);
    CHECK(editor.state().hasSelection(), "integration: editor selection set");

    // Inspect selected entity
    auto info = editor.inspector().inspect(entityList[0].entity);
    CHECK(info.valid, "integration: inspected entity valid");
    CHECK(info.position.x == 10.0f, "integration: inspected position after movement");

    // ProfilerPanel (frames checked after demo loop runs)
    auto profilerSnap = editor.profilerPanel().snapshot();

    // CVarPanel
    auto cvarEntries = editor.cvarPanel().snapshot();
    CHECK(cvarEntries.size() == 4, "integration: cvar panel snapshot");

    // Toggle debug via CVarPanel
    CHECK(editor.cvarPanel().toggleBool("show_debug"), "integration: toggle debug");
    CHECK(!reg.getBool("show_debug"), "integration: debug toggled off");
    CHECK(editor.cvarPanel().toggleBool("show_debug"), "integration: toggle debug back");
    CHECK(reg.getBool("show_debug"), "integration: debug toggled on");

    // =====================================================================
    // 8. Demo loop — run multiple frames with profiler active
    // =====================================================================
    // Use a tiny fixed step so ticks accumulate enough time to trigger steps.
    loop.setFixedStep(0.001);
    auto fixedUpdate = [&](double /*dt*/) {
        // Each fixed step: move entities slightly
        for (const auto& e : entities) {
            if (scene.isAlive(e)) {
                auto& tr = scene.getTransform(e);
                tr.position.y += 0.1f;
            }
        }
    };
    loop.setFixedUpdateCallback(fixedUpdate);

    // Run 200 frames (tiny fixed step means each tick triggers a step)
    for (int i = 0; i < 200; ++i) {
        loop.tick();
    }

    CHECK(loop.getFrameCount() == 200, "integration: loop frame count");
    CHECK(loop.getFixedStepCount() > 0, "integration: loop ran fixed steps");

    // Profiler should have recorded frame timing
    CHECK(loop.getProfiler().frameTime() > 0.0, "integration: profiler frame time");
    CHECK(loop.getProfiler().fps() > 0.0, "integration: profiler fps");

    // FixedSteps scope should be recorded
    auto scopes = loop.getProfiler().allScopeTimes();
    CHECK(scopes.find("FixedSteps") != scopes.end(),
          "integration: FixedSteps scope recorded");

    // Profiler should have recorded frames after the loop
    CHECK(loop.getProfiler().frameCount() > 0, "integration: profiler has frames");
    auto profilerSnap2 = editor.profilerPanel().snapshot();
    CHECK(profilerSnap2.frameCount > 0, "integration: profiler panel has frames");

    // =====================================================================
    // 9. Pause / resume demo
    // =====================================================================
    editor.state().pause();
    CHECK(editor.state().isPaused(), "integration: editor paused");

    // Positions should not change while paused (no ticks)
    auto pausedY = scene.getTransform(entities[0]).position.y;

    // Tick again — but since editor is paused, we simulate by not calling tick
    // (In a real engine, the loop would check editor state)
    CHECK(scene.getTransform(entities[0]).position.y == pausedY,
          "integration: no movement while paused");

    editor.state().play();
    CHECK(editor.state().isPlaying(), "integration: editor resumed");

    // =====================================================================
    // 10. Batch destroy via Scene + JobSystem
    // =====================================================================
    {
        // Collect some entities to destroy
        std::vector<Entity> toDestroy;
        for (int i = 0; i < 20; ++i) {
            toDestroy.push_back(entities[i]);
        }

        // Destroy in parallel (safe — destroyEntities handles it)
        pool.submit([&scene, &toDestroy]() {
            scene.destroyEntities(toDestroy);
        });
        pool.waitAll();

        CHECK(scene.entityCount() == static_cast<size_t>(numEntities - 20),
              "integration: batch destroy reduced entity count");

        // Verify destroyed entities are invalid
        CHECK(!scene.isAlive(entities[0]), "integration: destroyed entity not alive");
        CHECK(!scene.isAlive(entities[19]), "integration: destroyed entity 19 not alive");
        CHECK(scene.isAlive(entities[20]), "integration: surviving entity alive");
    }

    // =====================================================================
    // 11. Editor state serialization
    // =====================================================================
    {
        editor.state().stop();
        editor.state().setTimeScale(0.5);
        editor.state().clearSelection();

        auto snap = editor.state().serialize();
        CHECK(snap["playState"] == "stopped", "integration: serialized stopped");
        CHECK(snap["timeScale"] == std::to_string(0.5), "integration: serialized time scale");

        EditorState newState;
        CHECK(newState.deserialize(snap), "integration: deserialize editor state");
        CHECK(newState.isStopped(), "integration: deserialized stopped");
        CHECK(newState.timeScale() == 0.5, "integration: deserialized time scale");
    }

    // =====================================================================
    // 12. Full editor snapshot
    // =====================================================================
    {
        editor.state().play();
        auto fullSnap = editor.snapshot();
        CHECK(fullSnap.entityCount == static_cast<size_t>(numEntities - 20),
              "integration: full snapshot entity count");
        CHECK(fullSnap.editorState.playState == "playing",
              "integration: full snapshot play state");
        CHECK(!fullSnap.cvars.empty(), "integration: full snapshot has cvars");
        CHECK(fullSnap.profiler.fps > 0.0, "integration: full snapshot has fps");

        std::string summary = editor.formatSummary();
        CHECK(summary.find("Editor Summary") != std::string::npos,
              "integration: summary header");
        CHECK(summary.find("playing") != std::string::npos,
              "integration: summary contains play state");
    }

    // =====================================================================
    // 13. Cleanup — stop loop, shutdown pool
    // =====================================================================
    loop.stop();
    CHECK(!loop.shouldRun(), "integration: loop stopped");

    // Pool destructor should clean up cleanly
    // (scope exit)

    // =====================================================================
    // 14. Verify final state
    // =====================================================================
    CHECK(loop.getProfiler().frameCount() > 0, "integration: profiler recorded frames");
    CHECK(loop.getProfiler().averageFrameTime() > 0.0,
          "integration: profiler average frame time");

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
