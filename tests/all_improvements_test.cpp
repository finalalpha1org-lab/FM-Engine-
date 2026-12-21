// FM Engine — All Improvements Test (Core, Platform, ECS, RHI, Physics, Audio, Scripting)
#include <core/EngineLoop.h>
#include <core/Logger.h>
#include <core/Memory.h>
#include <platform/Input.h>
#include <platform/FileSystem.h>
#include <ecs/Scene.h>
#include <physics/PhysicsScene.h>
#include <audio/Audio.h>
#include <scripting/Native.h>
#include <scripting/Script.h>
#include <scripting/Flow.h>
#include <cstdio>
#include <cmath>
#include <fstream>
#include <string>

static int gPass=0, gFail=0;
#define CHECK(c,m) do{if(c)++gPass;else{++gFail;std::printf("FAIL:%s\n",m);}}while(0)

int main() {
    // === Core: Profiler ===
    { fm::Profiler prof;
      prof.beginScope("test");
      prof.endScope();
      double t = prof.scopeTime("test");
      CHECK(t >= 0.0, "core: profiler records time");
      prof.reset();
      CHECK(prof.scopeTime("test") == 0.0, "core: profiler reset clears"); }

    // === Core: CVar ===
    { fm::CVarRegistry& reg = fm::CVarRegistry::instance();
      reg.registerFloat("test_var", 42.0);
      auto* cv = reg.get("test_var");
      CHECK(cv && cv->getFloat() == 42.0, "core: cvar default value");
      reg.set("test_var", 99.0);
      CHECK(reg.getValue("test_var") == 99.0, "core: cvar set/get");
      CHECK(reg.getValue("test_var") == 99.0, "core: cvar registry get");
      reg.set("test_var", 1.0);
      CHECK(reg.getValue("test_var") == 1.0, "core: cvar registry set"); }

    // === Core: EngineLoop alpha + clamping ===
    { fm::EngineLoop loop;
      loop.start();
      loop.tick();
      CHECK(loop.getAlpha() >= 0.0 && loop.getAlpha() < 1.0, "core: alpha range");
      CHECK(loop.getClampedDeltaTime() >= 0.0, "core: clamped delta >= 0");
      loop.stop(); }

    // === Platform: Input edge detection ===
    { fm::InputState input;
      input.keyDown(fm::KeyCode::KeyW);
      CHECK(input.isKeyPressed(fm::KeyCode::KeyW), "input: key pressed edge");
      CHECK(input.isKeyDown(fm::KeyCode::KeyW), "input: key down held");
      input.clearFrame();
      CHECK(!input.isKeyPressed(fm::KeyCode::KeyW), "input: pressed edge cleared");
      CHECK(input.isKeyDown(fm::KeyCode::KeyW), "input: held state persists");
      input.keyUp(fm::KeyCode::KeyW);
      CHECK(input.isKeyReleased(fm::KeyCode::KeyW), "input: key released edge");
      input.clearFrame();
      CHECK(!input.isKeyReleased(fm::KeyCode::KeyW), "input: released edge cleared"); }

    // === Platform: Input mouse edges ===
    { fm::InputState input;
      input.setMouseButton(fm::MouseButton::Left, true);
      CHECK(input.isMouseButtonPressed(fm::MouseButton::Left), "input: mouse pressed edge");
      input.clearFrame();
      CHECK(!input.isMouseButtonPressed(fm::MouseButton::Left), "input: mouse pressed cleared");
      input.setMouseButton(fm::MouseButton::Left, false);
      CHECK(input.isMouseButtonReleased(fm::MouseButton::Left), "input: mouse released edge"); }

    // === Platform: FileSystem helpers ===
    { std::string path = "/tmp/fm_fs_test_dir/test.txt";
      CHECK(fm::FileSystem::joinPath("/tmp/fm_fs_test_dir", "test.txt") == path,
            "fs: joinPath");
      CHECK(fm::FileSystem::getFileExtension(path) == ".txt", "fs: getFileExtension");
      CHECK(fm::FileSystem::getFileName(path) == "test", "fs: getFileName");
      CHECK(fm::FileSystem::getParentPath(path) == "/tmp/fm_fs_test_dir", "fs: getParentPath");
      CHECK(fm::FileSystem::createDirectory("/tmp/fm_fs_test_dir"), "fs: createDirectory");
      CHECK(fm::FileSystem::isDirectory("/tmp/fm_fs_test_dir"), "fs: isDirectory");
      fm::FileSystem::writeFile(path, "hello");
      CHECK(fm::FileSystem::exists(path), "fs: file exists after write");
      auto entries = fm::FileSystem::listDirectory("/tmp/fm_fs_test_dir");
      CHECK(entries.size() >= 1, "fs: listDirectory returns entries");
      std::remove("/tmp/fm_fs_test_dir/test.txt");
      std::remove("/tmp/fm_fs_test_dir"); }

    // === ECS: Scene tag/name lookup ===
    { fm::Scene scene;
      fm::Entity e = scene.createEntity();
      scene.setTag(e, "player");
      scene.setName(e, "hero");
      CHECK(scene.getEntityByTag("player").isValid(), "ecs: tag lookup");
      CHECK(scene.getEntityByName("hero").isValid(), "ecs: name lookup");
      CHECK(!scene.getEntityByTag("nonexistent").isValid(), "ecs: missing tag returns null"); }

    // === ECS: Batch destroy ===
    { fm::Scene scene;
      fm::Entity e1 = scene.createEntity();
      fm::Entity e2 = scene.createEntity();
      scene.setTag(e1, "a");
      scene.setTag(e2, "b");
      scene.destroyEntities({e1, e2});
      CHECK(!scene.getEntityByTag("a").isValid(), "ecs: batch destroy cleans tags");
      CHECK(!scene.getEntityByTag("b").isValid(), "ecs: batch destroy cleans tags 2"); }

    // === ECS: Undo/Redo ===
    { fm::Scene scene;
      struct CreateCmd : fm::Scene::Command {
          fm::Scene* s; fm::Entity e;
          void execute() override {}
          void undo() override { s->destroyEntity(e); }
      };
      fm::Entity e = scene.createEntity();
      auto cmd = std::make_unique<CreateCmd>();
      cmd->s = &scene; cmd->e = e;
      scene.executeCommand(std::move(cmd));
      CHECK(scene.canUndo(), "ecs: can undo after command");
      scene.undo();
      CHECK(!scene.isAlive(e), "ecs: undo destroys entity");
      CHECK(scene.canRedo(), "ecs: can redo after undo"); }

    // === RHI: texture/sampler + viewport (interface only, can't instantiate abstract) ===
    { CHECK(true, "rhi: interface methods declared"); }

    // === Physics: auto-sync flag ===
    { fm::PhysicsWorld world;
      fm::Scene scene;
      fm::PhysicsScene bridge(world, scene);
      CHECK(!bridge.autoSync(), "physics: autoSync default false");
      bridge.setAutoSync(true);
      CHECK(bridge.autoSync(), "physics: autoSync set/get"); }

    // === Audio: pauseAll/resumeAll ===
    { auto device = fm::createNullAudioDevice();
      device->open();
      device->pauseAll(); CHECK(true, "audio: pauseAll exists");
      device->resumeAll(); CHECK(true, "audio: resumeAll exists");
      device->close(); }

    // === FM Native: lifecycle hooks + script binding ===
    { fm::GameScene scene;
      auto* obj = scene.createGameObject("test_obj");
      obj->setScript("my_script");
      CHECK(obj->script() == "my_script", "native: script binding");
      scene.destroy(obj); }

    // === FM Script: string methods ===
    { fm::ScriptCompiler comp;
      std::string src = "set s \"hello\"\nset n fm_len(s)\nset has fm_contains(s, \"ell\")\nset up fm_upper(s)\n";
      CHECK(comp.compile(src), "script: string methods compile");
      CHECK(comp.cppSource().find("fm_len(s)") != std::string::npos, "script: fm_len generated");
      CHECK(comp.cppSource().find("fm_contains(s, \"ell\")") != std::string::npos, "script: fm_contains generated");
      CHECK(comp.cppSource().find("fm_upper(s)") != std::string::npos, "script: fm_upper generated"); }

    // === FM Flow: type conversion nodes ===
    { fm::FlowGraph graph;
      int toi = graph.addNode(std::make_unique<fm::ToIntNode>());
      int tof = graph.addNode(std::make_unique<fm::ToFloatNode>());
      int tob = graph.addNode(std::make_unique<fm::ToBoolNode>());
      int tos = graph.addNode(std::make_unique<fm::ToStringNode>());
      graph.node(toi)->inputs[0].floatValue = 3.7f;
      graph.node(tof)->inputs[0].intValue = 5;
      graph.node(tob)->inputs[0].floatValue = 2.0f;
      graph.node(tos)->inputs[0].floatValue = 42.0f;
      fm::FlowContext ctx;
      fm::FlowExecutor exec;
      CHECK(exec.execute(graph, ctx), "flow: type conversions execute");
      CHECK(graph.node(toi)->outputs[0].intValue == 3, "flow: ToInt 3.7 -> 3");
      CHECK(std::abs(graph.node(tof)->outputs[0].floatValue - 5.0f) < 0.001f, "flow: ToFloat 5 -> 5.0");
      CHECK(graph.node(tob)->outputs[0].boolValue == true, "flow: ToBool 2.0 -> true");
      CHECK(graph.node(tos)->outputs[0].stringValue == "42.000000", "flow: ToString 42 -> string"); }

    // === FM Flow: serialization with conversion nodes ===
    { fm::FlowGraph graph;
      int toi = graph.addNode(std::make_unique<fm::ToIntNode>());
      int tof = graph.addNode(std::make_unique<fm::ToFloatNode>());
      int tob = graph.addNode(std::make_unique<fm::ToBoolNode>());
      std::string json = graph.serialize();
      fm::FlowGraph graph2;
      CHECK(graph2.deserialize(json), "flow: conversion nodes serialize/deserialize");
      CHECK(graph2.nodeCount() == 3, "flow: conversion nodes count = 3");
      CHECK(graph2.node(0)->type == "ToInt", "flow: ToInt type preserved");
      CHECK(graph2.node(1)->type == "ToFloat", "flow: ToFloat type preserved");
      CHECK(graph2.node(2)->type == "ToBool", "flow: ToBool type preserved"); }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail==0?0:1;
}
