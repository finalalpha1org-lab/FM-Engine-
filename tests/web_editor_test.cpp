// ============================================================================
// FM Engine — Web editor host test (engine/editor/WebEditor.h)
// ----------------------------------------------------------------------------
// Drives the exact command / snapshot / render / input API the browser
// editor uses (web_main.cpp is a thin C ABI over it):
//   scene root + node create / rename / duplicate / delete / reparent
//   undo / redo / history goto, transforms, properties, groups, signals,
//   .fm scene + project containers (round trip, CRC / magic errors),
//   viewport picking + gizmo drag (undoable), modes / tools,
//   Play: physics, FM Script update + natives + signals, Stop restores,
//   render buffers, log drain, strict errors,
//   dock layout (PanelLayout docking + panel.* commands + persistence),
//   RHI recording of the editor frame (WebGL2 command stream vs Null RHI).
// ============================================================================
#include "editor/WebEditor.h"
#include "editor/WebRenderPass.h"
#include "rhi/null/NullBackend.h"
#include "rhi/webgl2/WebGL2CommandStream.h"

#include <cmath>
#include <algorithm>
#include <cstdio>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s (line %d)\n", m, __LINE__); } } while (0)

using fm::web::WebEditorHost;
using fm::JsonValue;

static JsonValue parse(const std::string& s) {
    JsonValue v;
    if (!fm::parseJson(s, v)) std::printf("JSON PARSE FAILED: %.200s\n", s.c_str());
    return v;
}
static bool ok(const std::string& r) {
    JsonValue v = parse(r);
    const JsonValue* o = v.find("ok");
    return o && o->asBool();
}
static std::uint64_t idOf(const std::string& r) {
    JsonValue v = parse(r);
    const JsonValue* o = v.find("id");
    return o ? std::uint64_t(o->asNumber()) : 0;
}
static std::string errOf(const std::string& r) {
    JsonValue v = parse(r);
    const JsonValue* o = v.find("error");
    return o ? o->asString() : "";
}
static std::string q(std::uint64_t id) { return std::to_string(id); }

int main() {
    WebEditorHost h;
    auto run = [&](const std::string& id, const std::string& args = "{}") { return h.executeCommand(id, args); };

    // ---- empty scene, root creation --------------------------------------
    {
        JsonValue s = parse(h.snapshot());
        CHECK(s.find("sceneTitle")->asString() == "[empty]", "empty scene tab is [empty]");
        CHECK(s.find("nodes")->asArray().empty(), "no nodes");
        CHECK(!ok(run("node.delete", "{\"id\":5}")), "delete missing node fails");
        CHECK(!ok(run("no.such.command")), "unknown command fails");
        CHECK(errOf(run("no.such.command")).find("unknown command") != std::string::npos, "unknown command message");
        CHECK(!ok(run("node.create", "[1,2]")), "non-object args rejected");
        CHECK(!ok(run("scene.save")), "saving an empty scene is refused");
    }
    std::uint64_t root = idOf(run("scene.create_root", "{\"type\":\"Node3D\",\"name\":\"World\"}"));
    CHECK(root != 0, "root created");
    CHECK(!ok(run("scene.create_root", "{\"type\":\"Node3D\"}")), "second root refused");
    std::uint64_t floor = idOf(run("node.create", "{\"type\":\"StaticBody3D\",\"name\":\"Floor\"}"));
    std::uint64_t ball = idOf(run("node.create", "{\"type\":\"RigidBody3D\",\"name\":\"Ball\",\"parent\":" + q(root) + "}"));
    CHECK(floor && ball, "children created");
    CHECK(!ok(run("node.create", "{\"type\":\"Banana3D\"}")), "unknown type rejected");
    {
        JsonValue s = parse(h.snapshot());
        const auto& nodes = s.find("nodes")->asArray();
        CHECK(nodes.size() == 3, "three nodes in tree");
        CHECK(nodes[0].find("name")->asString() == "World" && nodes[0].find("depth")->asNumber() == 0, "root first");
        CHECK(nodes[1].find("parent")->asNumber() == double(root), "floor added under root");
        CHECK(s.find("selection")->asNumber() == double(ball), "new node selected");
        CHECK(s.find("sceneTitle")->asString() == "World", "tab shows root name");
        CHECK(s.find("dirty")->asBool(), "scene dirty");
        const JsonValue* insp = s.find("inspector");
        CHECK(insp && insp->find("type")->asString() == "RigidBody3D", "inspector shows selection");
        CHECK(insp->find("body")->asString() == "rigid" && insp->find("mesh")->asString() == "sphere", "rigid defaults");
        bool hasBodyEntered = false;
        for (const auto& sig : insp->find("signals")->asArray()) hasBodyEntered |= sig.asString() == "body_entered";
        CHECK(hasBodyEntered, "RigidBody3D lists body_entered");
    }

    // ---- transform / properties / rename / validation ---------------------
    CHECK(ok(run("node.set_transform", "{\"id\":" + q(floor) + ",\"position\":[0,-0.5,0],\"scale\":[10,1,10]}")), "floor transform");
    CHECK(ok(run("node.set_transform", "{\"id\":" + q(ball) + ",\"position\":[0,3,0],\"rotation\":[0,90,0]}")), "ball transform");
    {
        JsonValue s = parse(h.snapshot());
        const JsonValue* rot = s.find("inspector")->find("rotation");
        CHECK(std::fabs(rot->asArray()[1].asNumber() - 90.0) < 1e-3, "euler round trip (YXZ)");
    }
    CHECK(!ok(run("node.set_transform", "{\"id\":" + q(ball) + ",\"position\":[0,\"x\",0]}")), "bad vector rejected");
    CHECK(ok(run("node.set_property", "{\"id\":" + q(ball) + ",\"key\":\"color\",\"value\":[1,0,0]}")), "set color");
    CHECK(!ok(run("node.set_property", "{\"id\":" + q(ball) + ",\"key\":\"mesh\",\"value\":\"teapot\"}")), "unknown mesh rejected");
    CHECK(!ok(run("node.set_property", "{\"id\":" + q(ball) + ",\"key\":\"warp\",\"value\":1}")), "unknown property rejected");
    CHECK(ok(run("node.rename", "{\"id\":" + q(ball) + ",\"name\":\"Player\"}")), "rename");
    CHECK(!ok(run("node.rename", "{\"id\":" + q(ball) + ",\"name\":\"a/b\"}")), "invalid name rejected");
    {
        std::string r = run("node.rename", "{\"id\":" + q(floor) + ",\"name\":\"Player\"}");
        CHECK(ok(r) && parse(r).find("name")->asString() == "Player2", "conflicting rename gets a unique name");
        run("node.rename", "{\"id\":" + q(floor) + ",\"name\":\"Floor\"}");
    }
    CHECK(h.scene().getName(h.entityOf(ball)) == "Player", "scene name updated");

    // ---- groups / signals ---------------------------------------------------
    CHECK(ok(run("node.add_group", "{\"id\":" + q(ball) + ",\"group\":\"players\"}")), "add group");
    CHECK(!ok(run("node.add_group", "{\"id\":" + q(ball) + ",\"group\":\"players\"}")), "duplicate group rejected");
    CHECK(ok(run("node.connect", "{\"id\":" + q(ball) + ",\"signal\":\"body_entered\",\"target\":" + q(root) + ",\"method\":\"on_hit\"}")), "connect");
    CHECK(!ok(run("node.connect", "{\"id\":" + q(ball) + ",\"signal\":\"exploded\",\"target\":" + q(root) + ",\"method\":\"x\"}")), "unknown signal rejected");

    // ---- undo / redo / history ------------------------------------------------
    {
        JsonValue s = parse(h.snapshot());
        std::size_t undo = s.find("history")->find("undo")->asArray().size();
        CHECK(undo >= 9, "history recorded");
        CHECK(ok(run("edit.undo")), "undo connect");
        CHECK(h.nodeData(ball)->connections.empty(), "connection undone");
        CHECK(ok(run("edit.redo")), "redo connect");
        CHECK(h.nodeData(ball)->connections.size() == 1, "connection redone");
        CHECK(ok(run("node.delete", "{\"id\":" + q(root) + "}")), "delete root subtree");
        CHECK(h.scene().entityCount() == 0, "all nodes gone");
        CHECK(ok(run("edit.undo")), "undo delete");
        CHECK(h.scene().entityCount() == 3, "subtree restored");
        CHECK(h.entityOf(ball).isValid() && h.nodeData(ball)->groups.size() == 1, "uid + data survive delete/undo");
        CHECK(h.scene().getName(h.entityOf(ball)) == "Player", "name survives delete/undo");
        std::size_t total = s.find("history")->find("undo")->asArray().size();
        CHECK(ok(run("edit.history_goto", "{\"index\":2}")), "history goto");
        CHECK(h.scene().entityCount() == 2, "history goto rewinds to the 2nd action");
        CHECK(ok(run("edit.history_goto", "{\"index\":" + std::to_string(total) + "}")), "history goto forward");
        CHECK(h.scene().entityCount() == 3 && h.nodeData(ball)->connections.size() == 1, "history forward restores");
        CHECK(!ok(run("edit.history_goto", "{\"index\":999}")), "history index checked");
    }

    // ---- duplicate / reparent ---------------------------------------------------
    std::uint64_t dup = idOf(run("node.duplicate", "{\"id\":" + q(ball) + "}"));
    CHECK(dup && dup != ball, "duplicate");
    CHECK(h.scene().getName(h.entityOf(dup)) == "Player2", "duplicate unique name");
    CHECK(h.nodeData(dup)->connections.empty() && h.nodeData(dup)->groups.size() == 1, "duplicate keeps groups, drops connections");
    CHECK(!ok(run("node.duplicate", "{\"id\":" + q(root) + "}")), "root cannot be duplicated");
    CHECK(ok(run("node.reparent", "{\"id\":" + q(dup) + ",\"parent\":" + q(floor) + "}")), "reparent keeps global");
    {
        fm::Mat4 w = h.scene().worldMatrix(h.entityOf(dup));
        CHECK(std::fabs(w.m[3][1] - 3.0f) < 1e-4f, "global position kept after reparent");
    }
    CHECK(!ok(run("node.reparent", "{\"id\":" + q(floor) + ",\"parent\":" + q(dup) + "}")), "cycle refused");
    CHECK(!ok(run("node.reparent", "{\"id\":" + q(root) + "}")), "root cannot be reparented");
    CHECK(ok(run("node.delete", "{\"id\":" + q(dup) + "}")), "delete duplicate");

    // ---- scene save / load (.fm) ---------------------------------------------------
    {
        std::string r = run("scene.save", "{\"path\":\"res://levels/main.fm\"}");
        CHECK(ok(r), "save scene");
        CHECK(h.files().count("res://levels/main.fm") == 1, "scene file written");
        JsonValue s = parse(h.snapshot());
        CHECK(!s.find("dirty")->asBool() && s.find("sceneTitle")->asString() == "main.fm", "clean after save");
        CHECK(s.find("project")->find("settings")->find("application/run/main_scene")->asString() == "res://levels/main.fm", "first save sets main scene");
        bool dirListed = false;
        for (const auto& f : s.find("files")->asArray()) dirListed |= f.find("path")->asString() == "res://levels/";
        CHECK(dirListed, "folder listed in file system");
        std::string bin = h.sceneExport();
        CHECK(bin.compare(0, 7, "FMSCENE") == 0, "binary magic");
        std::string err;
        std::string corrupt = bin;
        corrupt[corrupt.size() - 5] ^= 0x20;
        CHECK(!h.sceneImport(corrupt, "", err) && err.find("CRC-32") != std::string::npos, "corruption detected");
        CHECK(!h.sceneImport(bin.substr(0, bin.size() - 3), "", err) && err.find("truncated") != std::string::npos, "truncation detected");
        CHECK(!h.sceneImport("garbage-not-fm-file!", "", err) && err.find("bad magic") != std::string::npos, "bad magic detected");
        std::string proj = h.projectExport();
        CHECK(!h.sceneImport(proj, "", err) && err.find("project") != std::string::npos, "project file refused as scene");
        run("scene.new");
        CHECK(h.scene().entityCount() == 0, "new scene empty");
        CHECK(h.sceneImport(bin, "res://copy.fm", err), "re-import scene");
        CHECK(h.scene().entityCount() == 3, "nodes restored");
        CHECK(h.entityOf(ball).isValid() && h.scene().getName(h.entityOf(ball)) == "Player", "names + uids restored");
        CHECK(h.nodeData(ball)->connections.size() == 1 && h.nodeData(ball)->color.x == 1.0f, "components restored");
        CHECK(h.scene().getTransform(h.entityOf(floor)).scale.x == 10.0f, "transform restored");
        CHECK(ok(run("scene.open", "{\"path\":\"res://levels/main.fm\"}")), "open from project files");
        CHECK(!ok(run("scene.open", "{\"path\":\"res://missing.fm\"}")), "missing file error");
    }

    // ---- project round trip -------------------------------------------------------
    {
        CHECK(ok(run("project.set", "{\"key\":\"physics/3d/default_gravity\",\"value\":20}")), "set gravity");
        CHECK(!ok(run("project.set", "{\"key\":\"physics/3d/default_gravity\",\"value\":\"x\"}")), "typed setting");
        CHECK(!ok(run("project.set", "{\"key\":\"no/such\",\"value\":1}")), "unknown setting");
        CHECK(ok(run("fs.write", "{\"path\":\"res://icon.bin\",\"base64\":\"AAEC/w==\"}")), "binary import");
        CHECK(h.files().at("res://icon.bin").data == std::string("\x00\x01\x02\xff", 4), "base64 decoded");
        CHECK(!ok(run("fs.write", "{\"path\":\"/etc/passwd\",\"text\":\"x\"}")), "path outside res:// refused");
        {
            auto r = run("fs.read", "{\"path\":\"res://icon.bin\"}");
            CHECK(!ok(r), "fs.read refuses binary files");
            CHECK(ok(run("fs.write", "{\"path\":\"res://notes.txt\",\"text\":\"hi\\nthere\"}")), "text write");
            std::string before = h.snapshot();
            fm::JsonValue rv;
            CHECK(fm::parseJson(run("fs.read", "{\"path\":\"res://notes.txt\"}"), rv) && rv.find("text") &&
                  rv.find("text")->asString() == "hi\nthere", "fs.read returns text");
            CHECK(h.snapshot() == before, "fs.read has no side effects");
            CHECK(!ok(run("fs.read", "{\"path\":\"res://missing.txt\"}")), "fs.read missing file");
        }
        CHECK(!ok(run("fs.write", "{\"path\":\"res://../x\",\"text\":\"x\"}")), "parent traversal refused");
        CHECK(ok(run("project.rename", "{\"name\":\"Ball Game\"}")), "rename project");
        std::string proj = h.projectExport();
        WebEditorHost h2;
        std::string err;
        CHECK(h2.projectImport(proj, err), "project import");
        CHECK(h2.files().size() == h.files().size(), "files restored");
        CHECK(h2.files().at("res://icon.bin").data == std::string("\x00\x01\x02\xff", 4), "binary file restored");
        JsonValue s2 = parse(h2.snapshot());
        CHECK(s2.find("project")->find("name")->asString() == "Ball Game", "project name restored");
        CHECK(s2.find("project")->find("settings")->find("physics/3d/default_gravity")->asNumber() == 20.0, "settings restored");
        CHECK(s2.find("nodes")->asArray().size() == 3, "open scene restored");
        CHECK(!h2.projectImport("FMPROJ\0\0garbage", err), "short project rejected");
        run("project.set", "{\"key\":\"physics/3d/default_gravity\",\"value\":9.8}");
    }

    // ---- viewport: picking + gizmo ------------------------------------------------------
    {
        h.resize(800, 600);
        run("mode.3d");
        run("node.select", "{\"id\":0}");
        auto& cam = h.session().viewport().camera();
        cam.setOrthographic(false);
        cam.setTarget(fm::Vec3(0, 3, 0));
        cam.setOrbit(0.0f, 0.0f, 8.0f);
        h.renderPrepare(800, 600);
        h.pointer(0, 400, 300, 0, 0);
        h.pointer(2, 400, 300, 0, 0);
        CHECK(h.selection() == ball, "click picks the ball");
        h.pointer(0, 20, 20, 0, 0);
        h.pointer(2, 20, 20, 0, 0);
        CHECK(h.selection() == 0, "click on empty space clears selection");
        run("node.select", "{\"id\":" + q(ball) + "}");
        run("tool.move");
        float len = h.session().viewport().gizmoHandleLength();
        float sx, sy;
        fm::RayPicker::worldToScreen(fm::Vec3(len * 0.8f, 3, 0), cam.viewProjection(), 800, 600, sx, sy);
        std::size_t undoBefore = h.scene().undoCount();
        h.pointer(0, sx, sy, 0, 0);
        h.pointer(1, sx + 100, sy, 0, 0);
        h.pointer(2, sx + 100, sy, 0, 0);
        float x = h.scene().getTransform(h.entityOf(ball)).position.x;
        CHECK(x > 0.5f, "gizmo drag moved along X");
        CHECK(std::fabs(h.scene().getTransform(h.entityOf(ball)).position.y - 3.0f) < 1e-3f, "drag constrained to the axis");
        CHECK(h.scene().undoCount() == undoBefore + 1, "drag recorded as one undo step");
        run("edit.undo");
        CHECK(std::fabs(h.scene().getTransform(h.entityOf(ball)).position.x) < 1e-5f, "undo gizmo drag");
        run("tool.snap");
        h.pointer(0, sx, sy, 0, 0);
        h.pointer(1, sx + 37, sy, 0, 0);
        h.pointer(2, sx + 37, sy, 0, 0);
        float snapped = h.scene().getTransform(h.entityOf(ball)).position.x;
        CHECK(std::fabs(snapped - std::round(snapped)) < 1e-4f, "snapped to 1 m");
        run("tool.snap");
        run("edit.undo");
        // orbit / zoom
        float yaw = cam.yaw();
        h.pointer(0, 100, 100, 1, 0);
        h.pointer(1, 150, 100, 1, 0);
        h.pointer(2, 150, 100, 1, 0);
        CHECK(cam.yaw() != yaw, "middle drag orbits");
        float dist = cam.distance();
        h.wheel(0, 0, 1);
        CHECK(cam.distance() > dist, "wheel zooms");
        CHECK(ok(run("view.align", "{\"axis\":\"+y\"}")), "align to top view");
        CHECK(!ok(run("view.align", "{\"axis\":\"w\"}")), "bad axis rejected");
        run("mode.2d");
        CHECK(cam.orthographic() && std::fabs(cam.pitch()) < 1e-5f, "2D mode: orthographic front view");
        run("mode.3d");
        CHECK(!cam.orthographic(), "back to 3D restores perspective");
    }

    // ---- render buffers ---------------------------------------------------------------
    {
        run("node.select", "{\"id\":" + q(ball) + "}");
        run("tool.rotate");
        int draws = h.renderPrepare(640, 480);
        CHECK(draws == 2, "two meshes drawn (floor + ball)");
        CHECK(h.lineVertexCount() > 100, "grid lines built");
        CHECK(h.overlayVertexCount() > 24, "selection box + rotate rings");
        const float* d = h.drawBuffer();
        bool anySelected = d[21] == 1.0f || d[WebEditorHost::kDrawStride + 21] == 1.0f;
        CHECK(anySelected, "selected flag set");
        CHECK(h.cameraBuffer()[52] == 640.0f, "camera buffer viewport size");
        CHECK(h.meshCount() >= 6 && h.mesh(0)->vertexCount() == 36, "mesh library from C++");
        run("tool.select");
    }

    // ---- physics backend selection (Project Settings > physics/3d/backend) ----------------
    {
        JsonValue s = parse(h.snapshot());
        const auto& list = s.find("physicsBackends")->asArray();
        std::vector<std::string> ids;
        for (const auto& b : list) ids.push_back(b.find("id")->asString());
        CHECK(std::find(ids.begin(), ids.end(), "fm") != ids.end(), "fm backend always listed");
#if defined(FM_ENABLE_JOLT) && FM_ENABLE_JOLT
        CHECK(std::find(ids.begin(), ids.end(), "jolt") != ids.end(), "jolt listed when FM_ENABLE_JOLT=1");
        CHECK(s.find("physicsBackendDefault")->asString() == "jolt", "new projects default to jolt");
#else
        CHECK(std::find(ids.begin(), ids.end(), "jolt") == ids.end(), "jolt not listed when FM_ENABLE_JOLT=0");
        CHECK(s.find("physicsBackendDefault")->asString() == "fm", "new projects default to fm without Jolt");
        {
            auto r = run("project.set", "{\"key\":\"physics/3d/backend\",\"value\":\"jolt\"}");
            CHECK(!ok(r) && errOf(r).find("not available in this build") != std::string::npos, "jolt rejected without FM_ENABLE_JOLT");
        }
#endif
        CHECK(s.find("project")->find("settings")->find("physics/3d/backend")->asString() == s.find("physicsBackendDefault")->asString(),
              "project uses the default backend");
        {
            auto r = run("project.set", "{\"key\":\"physics/3d/backend\",\"value\":\"rapier\"}");
            CHECK(!ok(r) && errOf(r).find("available: ") != std::string::npos, "unknown backend rejected with the list");
        }
        CHECK(!ok(run("project.set", "{\"key\":\"physics/3d/backend\",\"value\":3}")), "backend id must be a string");
        CHECK(ok(run("project.set", "{\"key\":\"physics/3d/backend\",\"value\":\"fm-ref\"}")), "legacy fm-ref id accepted");
        CHECK(parse(h.snapshot()).find("project")->find("settings")->find("physics/3d/backend")->asString() == "fm", "fm-ref maps to fm");

        // Every compiled-in backend really runs the scene: the ball falls and the
        // snapshot names the solver that is active.
        for (const auto& id : ids) {
            CHECK(ok(run("project.set", "{\"key\":\"physics/3d/backend\",\"value\":\"" + id + "\"}")), "select backend");
            float y0 = h.scene().getTransform(h.entityOf(ball)).position.y;
            CHECK(ok(run("game.play_current")), "play with selected backend");
            JsonValue ps = parse(h.snapshot());
            CHECK(ps.find("physicsBackendActive")->asString() == id, "snapshot names the active backend");
            for (int i = 0; i < 30; ++i) h.tick(1.0f / 60.0f);
            float y1 = h.scene().getTransform(h.entityOf(ball)).position.y;
            std::printf("  backend %s: ball y %.3f -> %.3f\n", id.c_str(), y0, y1);
            CHECK(y1 < y0 - 0.5f, "ball falls with the selected backend");
            CHECK(ok(run("game.stop")), "stop");
            CHECK(h.scene().getTransform(h.entityOf(ball)).position.y == y0, "stop restores the edited pose");
            CHECK(parse(h.snapshot()).find("physicsBackendActive")->asString().empty(), "no active backend after stop");
        }

        // The choice is saved with the project. A project that asks for a backend
        // this build lacks keeps that choice, and Run fails with the reason (no
        // silent switch to another solver).
        {
            std::string proj = h.projectExport();
            WebEditorHost h2;
            std::string err;
            CHECK(h2.projectImport(proj, err), "import");
            CHECK(parse(h2.snapshot()).find("project")->find("settings")->find("physics/3d/backend")->asString() == ids.back(), "backend restored");
            const std::string key = "\"physics/3d/backend\":\"" + ids.back() + "\"";
            std::size_t at = proj.find(key);
            CHECK(at != std::string::npos, "backend key in project file");
            if (at != std::string::npos) {
                // Edit the JSON payload and re-pack it (the container has a size and a CRC32).
                const std::string absent = "bullet";
                std::string payload, perr;
                CHECK(fm::web::unpackContainer(proj, fm::web::kProjectMagic, "test", payload, perr), "unpack project");
                std::size_t pat = payload.find(key);
                if (pat != std::string::npos) payload.replace(pat, key.size(), "\"physics/3d/backend\":\"" + absent + "\"");
                std::string missing = fm::web::packContainer(fm::web::kProjectMagic, payload);
                WebEditorHost h3;
                CHECK(h3.projectImport(missing, err), "project with missing backend still opens");
                CHECK(parse(h3.snapshot()).find("project")->find("settings")->find("physics/3d/backend")->asString() == absent, "choice kept");
                auto r = h3.executeCommand("game.play_current", "{}");
                CHECK(!ok(r) && errOf(r).find("'" + absent + "'") != std::string::npos, "run fails naming the missing backend");
                std::printf("  missing backend run error: %s\n", errOf(r).c_str());
            }
        }
        run("project.set", "{\"key\":\"physics/3d/backend\",\"value\":\"" + s.find("physicsBackendDefault")->asString() + "\"}");
    }

    // ---- play: physics, scripts, signals, stop -------------------------------------------
    {
        std::string rootScript =
            "set hits 0\n"
            "func on_hit()\n"
            "  print \"hit\"\n"
            "  return 0\n"
            "end\n";
        CHECK(ok(run("node.set_property", "{\"id\":" + q(root) + ",\"key\":\"script\",\"value\":" +
                                               fm::serializeJson(JsonValue::makeString(rootScript)) + "}")), "root script set");
        std::string floorScript =
            "create node \"marker\"\n"
            "set position 5 0 0\n"
            "func update(dt)\n"
            "  set r translate(0, 0, dt)\n"
            "  return 0\n"
            "end\n";
        run("node.set_property", "{\"id\":" + q(floor) + ",\"key\":\"script\",\"value\":" +
                                         fm::serializeJson(JsonValue::makeString(floorScript)) + "}");
        // A compile error is reported in the inspector, not as a failure.
        run("node.set_property", "{\"id\":" + q(ball) + ",\"key\":\"script\",\"value\":\"func broken(\\n\"}");
        JsonValue s = parse(h.snapshot());
        CHECK(!s.find("inspector")->find("scriptErrors")->asArray().empty(), "script errors shown in inspector");
        run("node.set_property", "{\"id\":" + q(ball) + ",\"key\":\"script\",\"value\":\"\"}");
        // floor is static, so translate() moves it; keep it as ground by
        // removing that script part after the check below.
        h.drainLog();
        std::size_t nodesBefore = h.scene().entityCount();
        CHECK(ok(run("game.play_current")), "play");
        CHECK(!ok(run("node.create", "{\"type\":\"Node3D\"}")), "editing blocked while running");
        CHECK(h.scene().entityCount() == nodesBefore + 1, "script created a node");
        float y0 = h.scene().getTransform(h.entityOf(ball)).position.y;
        for (int i = 0; i < 120; ++i) h.tick(1.0f / 60.0f);
        float y1 = h.scene().getTransform(h.entityOf(ball)).position.y;
        CHECK(y1 < y0 - 0.5f, "rigid body falls");
        CHECK(h.scene().getTransform(h.entityOf(floor)).position.z > 1.5f, "update(dt) + translate native ran");
        JsonValue log = parse(h.drainLog());
        bool hit = false;
        for (const auto& l : log.asArray()) hit |= l.find("text")->asString().find("World: hit") != std::string::npos;
        CHECK(hit, "body_entered signal called the connected script method");
        JsonValue ps = parse(h.snapshot());
        CHECK(ps.find("playState")->asString() == "playing", "snapshot shows playing");
        CHECK(ps.find("stats")->find("bodies")->asNumber() == 2, "two runtime bodies");
        run("node.select", "{\"id\":" + q(ball) + "}");
        CHECK(parse(h.snapshot()).find("inspector")->find("runtime") != nullptr, "runtime physics state in inspector");
        CHECK(ok(run("game.pause")), "pause");
        float yp = h.scene().getTransform(h.entityOf(ball)).position.y;
        h.tick(0.5f);
        CHECK(h.scene().getTransform(h.entityOf(ball)).position.y == yp, "paused: no simulation");
        CHECK(ok(run("game.step")), "single step while paused");
        CHECK(ok(run("game.stop")), "stop");
        CHECK(h.scene().entityCount() == nodesBefore, "script-created node removed on stop");
        CHECK(std::fabs(h.scene().getTransform(h.entityOf(ball)).position.y - 3.0f) < 1e-5f, "transforms restored on stop");
        CHECK(h.scene().getTransform(h.entityOf(floor)).position.z == 0.0f, "scripted transform restored");
        CHECK(!ok(run("game.stop")), "stop when not running fails");
        // Runtime error in update stops that script with a line number.
        run("node.set_property", "{\"id\":" + q(floor) + ",\"key\":\"script\",\"value\":\"func update(dt)\\n  set x 1 / 0\\n  return 0\\nend\\n\"}");
        h.drainLog();
        run("game.play_current");
        h.tick(1.0f / 60.0f);
        JsonValue l2 = parse(h.drainLog());
        bool rtErr = false;
        for (const auto& l : l2.asArray()) rtErr |= l.find("level")->asString() == "error" && l.find("text")->asString().find("Floor:2:") == 0;
        CHECK(rtErr, "runtime script error reported with node and line");
        run("game.stop");
    }

    // ---- palette, panels, log ---------------------------------------------------------------
    {
        JsonValue pal = parse(h.paletteJson());
        bool hasPlay = false, hasFrame = false;
        for (const auto& c : pal.asArray()) {
            hasPlay |= c.find("id")->asString() == "game.play";
            hasFrame |= c.find("id")->asString() == "viewport.frame";
        }
        CHECK(hasPlay && hasFrame, "palette lists editor + Studio commands");
        CHECK(ok(run("viewport.frame")), "Studio palette command runs");
        CHECK(ok(run("panel.toggle", "{\"name\":\"inspector\",\"visible\":false}")), "hide inspector panel");
        bool hidden = false;
        JsonValue snapL = parse(h.snapshot());
        for (const auto& p : snapL.find("layout")->asArray())
            if (p.find("name")->asString() == "inspector") hidden = !p.find("visible")->asBool();
        CHECK(hidden, "layout reflects panel toggle");
        CHECK(!ok(run("panel.toggle", "{\"name\":\"nope\"}")), "unknown panel");
        h.drainLog();
        run("bogus");
        JsonValue l = parse(h.drainLog());
        CHECK(l.asArray().size() == 1 && l.asArray()[0].find("level")->asString() == "error", "errors are logged");
        CHECK(parse(h.drainLog()).asArray().empty(), "drain is incremental");
    }

    // ---- Json escapes survive the bridge ---------------------------------------------------
    {
        std::string r = run("node.rename", "{\"id\":" + q(ball) + ",\"name\":\"B\\u00e1ll \\u0dc3\\u0dd2\"}");
        CHECK(ok(r), "unicode rename");
        CHECK(h.scene().getName(h.entityOf(ball)) == "B\xc3\xa1ll \xe0\xb7\x83\xe0\xb7\x92", "\\u escapes decoded to UTF-8");
        JsonValue snap;
        CHECK(fm::parseJson(h.snapshot(), snap), "snapshot stays valid JSON");
    }

    // ---- node type groups (Create dialog filter in main.js) ---------------------------------
    {
        CHECK(std::string(fm::web::nodeTypeGroup("RigidBody3D")) == "3D" && std::string(fm::web::nodeTypeGroup("Node3D")) == "3D", "3D group");
        CHECK(std::string(fm::web::nodeTypeGroup("Sprite2D")) == "2D" && std::string(fm::web::nodeTypeGroup("Label")) == "2D" &&
              std::string(fm::web::nodeTypeGroup("CanvasLayer")) == "2D", "2D group (Node2D / Control / canvas)");
        CHECK(std::string(fm::web::nodeTypeGroup("Timer")) == "Other" && std::string(fm::web::nodeTypeGroup("CanvasItem")) == "Other", "Other group");
        WebEditorHost g;
        JsonValue sn = parse(g.snapshot());
        std::size_t with3d = 0, missing = 0;
        for (const auto& t : sn.find("nodeTypes")->asArray()) {
            const JsonValue* gr = t.find("group");
            if (!gr) { ++missing; continue; }
            if (gr->asString() == "3D") ++with3d;
        }
        CHECK(missing == 0 && with3d > 50, "every node type carries a group in the snapshot");
    }

    // ---- Material maker: C++ LayeredMaterial commands, bake, strict ids ---------------------
    {
        WebEditorHost mh;
        JsonValue sn = parse(mh.snapshot());
        const std::string active = sn.find("activeMaterialId")->asString();
        CHECK(!active.empty() && sn.find("materialPatterns")->asArray().size() >= 12, "active material + pattern list");
        CHECK(!ok(mh.executeCommand("mat.select", "{\"id\":\"nope\"}")), "unknown material id is an error (no silent fallback)");
        CHECK(ok(mh.executeCommand("mat.update", "{\"uvScale\":3,\"aoStrength\":9}")), "mat.update on active material");
        auto activeMat = [&](WebEditorHost& hh) {
            JsonValue s2 = parse(hh.snapshot());
            const std::string aid = s2.find("activeMaterialId")->asString();
            for (const auto& m : s2.find("materials")->asArray()) if (m.find("id")->asString() == aid) return m;
            return JsonValue();
        };
        JsonValue m = activeMat(mh);
        CHECK(m.find("uvScale")->asNumber() == 3.0 && m.find("aoStrength")->asNumber() == 2.0, "surface params set + clamped");
        const double v1 = m.find("version")->asNumber();
        std::string addR = mh.executeCommand("mat.layer.add", "{\"layer\":{\"name\":\"Moss\",\"pattern\":\"worley\",\"color\":[0.1,0.5,0.1],\"scale\":8}}");
        JsonValue addV = parse(addR);
        CHECK(ok(addR) && addV.find("layerId"), "mat.layer.add nested layer returns layerId");
        const std::string lid = addV.find("layerId") ? addV.find("layerId")->asString() : std::string();
        m = activeMat(mh);
        bool found = false;
        for (const auto& l : m.find("layers")->asArray()) {
            if (l.find("id")->asString() != lid) continue;
            found = l.find("pattern")->asString() == "voronoi" && l.find("uvScale")->asNumber() == 8.0 &&
                    l.find("name")->asString() == "Moss";
        }
        CHECK(found && m.find("version")->asNumber() > v1, "layer aliases mapped + version bumped");
        CHECK(ok(mh.executeCommand("mat.layer.update", "{\"layerId\":\"" + lid + "\",\"patch\":{\"enabled\":false,\"blend\":\"overlay\"}}")), "layer update via patch");
        CHECK(!ok(mh.executeCommand("mat.layer.update", "{\"index\":42,\"patch\":{}}")), "bad index rejected");
        CHECK(ok(mh.executeCommand("mat.layer.move", "{\"layerId\":\"" + lid + "\",\"dir\":-1}")), "move layer up");
        const std::string bytes = mh.materialBakeRGBA("", 16);
        CHECK(bytes.size() == std::size_t(16 * 16 * 4 * 5), "bake returns 5 RGBA planes");
        CHECK(mh.materialBakeRGBA("nope", 16).empty(), "bake of unknown material is empty");
        JsonValue wg = parse(mh.executeCommand("mat.wgsl", "{}"));
        CHECK(wg.find("wgsl") && wg.find("wgsl")->asString().find("fn ") != std::string::npos, "WGSL from MaterialNodes graph");
        std::string n1 = mh.executeCommand("mat.new", "{\"name\":\"A\"}");
        std::string n2 = mh.executeCommand("mat.new", "{\"name\":\"B\"}");
        JsonValue n1v = parse(n1), n2v = parse(n2);
        CHECK(ok(n1) && ok(n2) && n1v.find("id")->asString() != n2v.find("id")->asString(), "mat.new ids are unique");
        CHECK(ok(mh.executeCommand("mat.delete", "{\"id\":\"" + n1v.find("id")->asString() + "\"}")), "mat.delete");
        std::string n3 = mh.executeCommand("mat.new", "{}");
        CHECK(ok(n3) && parse(n3).find("id")->asString() != n2v.find("id")->asString(), "id stays unique after delete");
        // round-trip through the project file keeps surface params + layers
        const std::string proj = mh.projectExport();
        WebEditorHost mh2;
        std::string perr;
        CHECK(mh2.projectImport(proj, perr), "project round-trip");
        JsonValue m2 = activeMat(mh2);
        CHECK(m2.find("materials") == nullptr && m2.find("uvScale") && m2.find("uvScale")->asNumber() > 0.0, "material restored");

        // ---- MaterialCraft node-graph source (ABI v4) ----
        const std::string sm = parse(mh.executeCommand("mat.new", "{\"name\":\"MC Brick\"}")).find("id")->asString();
        std::vector<std::uint8_t> plane(8 * 8 * 4, 0);
        for (int i = 0; i < 64; ++i) { plane[i * 4] = 210; plane[i * 4 + 1] = 90; plane[i * 4 + 2] = 30; plane[i * 4 + 3] = 255; }
        CHECK(!mh.materialSetSourcePlane(sm, "baseColor", 8, plane.data(), plane.size()).empty(), "plane needs mat.source.set first");
        CHECK(!ok(mh.executeCommand("mat.source.set", "{\"id\":\"" + sm + "\",\"kind\":\"x\",\"document\":\"res://a.mcraft\"}")), "bad source kind rejected");
        CHECK(!ok(mh.executeCommand("mat.source.set", "{\"id\":\"" + sm + "\",\"kind\":\"materialcraft\",\"document\":\"/tmp/a.mcraft\"}")), "non-res:// document rejected");
        CHECK(ok(mh.executeCommand("mat.source.set", "{\"id\":\"" + sm + "\",\"kind\":\"materialcraft\",\"document\":\"res://materials/materialcraft/MC_Brick.mcraft\",\"graph\":0,\"revision\":\"r1\",\"files\":{\"baseColor\":\"res://textures/materialcraft/MC_Brick_baseColor.png\"}}")),
              "mat.source.set");
        const std::uint64_t sv = mh.stateVersion();
        CHECK(mh.materialSetSourcePlane(sm, "baseColor", 8, plane.data(), plane.size()).empty(), "plane upload");
        CHECK(mh.stateVersion() > sv, "upload bumps the state version");
        CHECK(!mh.materialSetSourcePlane(sm, "baseColor", 8, plane.data(), 10).empty(), "short plane rejected");
        CHECK(!mh.materialSetSourcePlane(sm, "bogus", 8, plane.data(), plane.size()).empty(), "unknown channel rejected");
        CHECK(!mh.materialSetSourcePlane("nope", "baseColor", 8, plane.data(), plane.size()).empty(), "unknown material rejected");
        const std::string sb = mh.materialBakeRGBA(sm, 8);
        CHECK(sb.size() == std::size_t(8 * 8 * 4 * 5) && std::uint8_t(sb[0]) == 210 && std::uint8_t(sb[1]) == 90, "bake uses the uploaded source");
        JsonValue snapM = parse(mh.snapshot());
        bool seen = false;
        if (const JsonValue* ms = snapM.find("materials")) {
            for (const auto& mm : ms->asArray()) {
                const JsonValue* idv = mm.find("id");
                if (!idv || idv->asString() != sm) continue;
                const JsonValue* src = mm.find("source");
                const JsonValue* layers = mm.find("layers");
                seen = src && src->find("kind") && src->find("kind")->asString() == "materialcraft" && layers && layers->asArray().empty() &&
                       src->find("loaded") && src->find("loaded")->asArray().size() == 1;
            }
        }
        CHECK(seen, "snapshot shows the source, its loaded planes and the empty stack");
        CHECK(ok(mh.executeCommand("mat.layer.add", "{\"id\":\"" + sm + "\",\"pattern\":\"grunge\"}")), "layer over the source");
        {
            const std::string p2 = mh.projectExport();
            WebEditorHost mh3;
            std::string e3;
            CHECK(mh3.projectImport(p2, e3), "source project round-trip");
            CHECK(mh3.materialSetSourcePlane(sm, "baseColor", 8, plane.data(), plane.size()).empty(), "source survives reload (planes re-uploadable)");
        }
        // binary project files are readable as base64 (the node editor reloads .mcraft packages)
        CHECK(ok(mh.executeCommand("fs.write", "{\"path\":\"res://materials/materialcraft/x.mcraft\",\"base64\":\"UEsDBA==\"}")), "write binary");
        CHECK(!ok(mh.executeCommand("fs.read", "{\"path\":\"res://materials/materialcraft/x.mcraft\"}")), "binary read without base64 rejected");
        JsonValue rb = parse(mh.executeCommand("fs.read", "{\"path\":\"res://materials/materialcraft/x.mcraft\",\"base64\":true}"));
        CHECK(rb.find("base64") && rb.find("base64")->asString() == "UEsDBA==", "fs.read base64 round-trip");
        CHECK(ok(mh.executeCommand("mat.source.clear", "{\"id\":\"" + sm + "\"}")), "mat.source.clear");
        CHECK(!ok(mh.executeCommand("mat.source.clear", "{\"id\":\"" + sm + "\"}")), "clear twice rejected");
    }

    // ---- PanelLayout docking (Studio.h) -------------------------------------------------------
    {
        fm::PanelLayout L;
        const std::string plain = L.serialize();
        CHECK(plain.find("docks") == std::string::npos && plain.find("\"dock\"") == std::string::npos,
              "layout without docking serializes in the old format");
        CHECK(L.movePanelToDock("hierarchy", "left", -1) && L.movePanelToDock("assets", "left", -1), "dock two panels");
        CHECK(L.findPanel("assets")->active && !L.findPanel("hierarchy")->active, "last moved is the front tab");
        CHECK(L.movePanelToDock("assets", "left", 0) && L.panelsInDock("left")[0].id.name == "assets", "reorder inside a dock");
        CHECK(L.movePanelToDock("assets", "right", -1) && L.findPanel("hierarchy")->active, "source dock keeps a front tab");
        L.setDockSize("left", 222.5f);
        L.setDockCollapsed("right", true);
        L.setPanelVisible(fm::PANEL_FLOW(), false);
        fm::PanelLayout L2;
        CHECK(L2.deserialize(L.serialize()), "docked layout round trip");
        CHECK(L2.findPanel("assets")->dock == "right" && L2.findPanel("hierarchy")->dock == "left", "docks restored");
        CHECK(L2.docks().at("left").size == 222.5f && L2.docks().at("right").collapsed, "zone geometry restored");
        CHECK(!L2.findPanel("flow")->visible && L2.findPanel("flow")->dock.empty(), "per-panel keys do not leak across objects");
        fm::PanelLayout L3;
        CHECK(!L3.deserialize("{\"docks\":{\"left\":{\"size\":1}}}") && L3.docks().empty() && L3.panelCount() == 9,
              "failed deserialize restores panels and docks");
    }

    // ---- web dock commands --------------------------------------------------------------------
    {
        WebEditorHost w;
        auto r2 = [&](const std::string& id, const std::string& a = "{}") { return w.executeCommand(id, a); };
        auto dockOf = [&](const std::string& name, std::string* active = nullptr) {
            JsonValue sn = parse(w.snapshot());
            for (const auto& p : sn.find("layout")->asArray())
                if (p.find("name")->asString() == name) {
                    if (active) *active = p.find("active")->asBool() ? "1" : "0";
                    return p.find("dock")->asString();
                }
            return std::string("?");
        };
        CHECK(dockOf("hierarchy") == "left" && dockOf("output") == "bottom" && dockOf("history") == "right", "default web docks");
        std::string act;
        dockOf("profiler", &act);
        CHECK(act == "0", "profiler is not the front tab of the bottom dock");
        CHECK(ok(r2("panel.move", "{\"name\":\"profiler\",\"dock\":\"left\",\"before\":\"assets\"}")), "panel.move before");
        CHECK(w.session().layout().panelsInDock("left")[1].id.name == "profiler", "inserted before assets");
        CHECK(ok(r2("panel.activate", "{\"name\":\"hierarchy\"}")) && w.session().layout().findPanel("hierarchy")->active &&
              !w.session().layout().findPanel("profiler")->active, "panel.activate");
        CHECK(ok(r2("panel.dock", "{\"dock\":\"bottom\",\"size\":250,\"collapsed\":true}")), "panel.dock");
        CHECK(!ok(r2("panel.dock", "{\"dock\":\"bottom\"}")) && !ok(r2("panel.dock", "{\"dock\":\"top\",\"size\":3}")), "panel.dock validation");
        CHECK(!ok(r2("panel.move", "{\"name\":\"nope\",\"dock\":\"left\"}")), "panel.move unknown panel");
        const std::string saved = w.layoutJson();
        CHECK(ok(r2("panel.reset")) && dockOf("profiler") == "bottom", "panel.reset");
        CHECK(w.setLayoutJson(saved) && dockOf("profiler") == "left" && w.session().layout().docks().at("bottom").collapsed, "layout restore");
        CHECK(w.sessionJson().find("\"dock\":\"left\"") != std::string::npos, "SessionSerializer includes docking");
        WebEditorHost w2;
        std::string importErr;
        CHECK(w2.projectImport(w.projectExport(), importErr) && w2.session().layout().findPanel("profiler")->dock == "left",
              "layout travels with the project");
        // A layout from before docking existed gets default docks.
        fm::PanelLayout old;
        CHECK(w2.setLayoutJson(old.serialize()) && w2.session().layout().findPanel("output")->dock == "bottom", "old layouts upgraded");
    }

    // ---- RHI recording: WebGL2 command stream vs Null backend ------------------------------------
    {
        WebEditorHost w;
        auto r2 = [&](const std::string& id, const std::string& a = "{}") { return w.executeCommand(id, a); };
        r2("scene.create_root", "{\"type\":\"Node3D\"}");
        std::uint64_t box = idOf(r2("node.create", "{\"type\":\"MeshInstance3D\",\"name\":\"Box\"}"));
        r2("node.create", "{\"type\":\"RigidBody3D\",\"name\":\"Body\"}");
        r2("node.select", "{\"id\":" + std::to_string(box) + "}");
        r2("tool.move");
        const int draws = w.renderPrepare(800, 600);
        CHECK(draws >= 2 && w.lineVertexCount() > 0 && w.overlayVertexCount() > 0, "frame has meshes, grid and gizmo");

        fm::webgl2::CommandStream cs;
        fm::webgl2::StreamPipeline pm(fm::webgl2::PipelineKind::LitMesh), pl(fm::webgl2::PipelineKind::Lines), po(fm::webgl2::PipelineKind::Overlay);
        fm::webgl2::StreamBuffer lines(fm::webgl2::kLines, 0), overlay(fm::webgl2::kOverlay, 0);
        std::vector<std::unique_ptr<fm::webgl2::StreamBuffer>> vb, ib, views;
        for (int i = 0; i < w.meshCount(); ++i) {
            vb.push_back(std::make_unique<fm::webgl2::StreamBuffer>(fm::webgl2::kMeshVertexBase + i, 0));
            ib.push_back(std::make_unique<fm::webgl2::StreamBuffer>(fm::webgl2::kMeshIndexBase + i, 0));
        }
        for (int i = 0; i < draws; ++i)
            views.push_back(std::make_unique<fm::webgl2::StreamBuffer>(fm::webgl2::kDraws, 0, std::uint32_t(i * WebEditorHost::kDrawStride * 4)));
        fm::web::WebFrameBindings b;
        b.meshVertices = [&](int i) -> fm::RHIBuffer* { return vb[std::size_t(i)].get(); };
        b.meshIndices = [&](int i) -> fm::RHIBuffer* { return ib[std::size_t(i)].get(); };
        b.drawRecord = [&](int i) -> fm::RHIBuffer* { return views[std::size_t(i)].get(); };
        b.lines = &lines; b.overlay = &overlay;
        b.meshPipeline = &pm; b.linePipeline = &pl; b.overlayPipeline = &po;
        CHECK(fm::web::recordEditorFrame(w, cs, b), "stream recording ok");
        CHECK(cs.stats().indexedDraws == std::uint32_t(draws) && cs.stats().draws == 2 && cs.stats().unsupported == 0, "stream draw counts");
        const auto& wd = cs.words();
        CHECK(!wd.empty() && wd.front() == fm::webgl2::OP_BEGIN && wd.back() == fm::webgl2::OP_END, "stream framed by BEGIN/END");
        // Decode: every op has the documented size; count ops.
        std::size_t i = 0, idxOps = 0, mats = 0;
        bool sizesOk = true;
        while (i < wd.size()) {
            const std::uint32_t op = wd[i++];
            std::size_t n = op == 1 || op == 2 ? 0 : op == 3 || op == 4 || op == 7 ? 4 : op == 5 || op == 9 ? 1 : op == 6 ? 16 : op == 8 ? 3 : op == 10 ? 2 : op == 11 ? 4 : 999;
            if (n == 999 || i + n > wd.size()) { sizesOk = false; break; }
            if (op == 11) ++idxOps;
            if (op == 7) ++mats;
            i += n;
        }
        CHECK(sizesOk && idxOps == std::size_t(draws) && mats == std::size_t(draws), "stream decodes; one MATERIAL per mesh draw");

        auto dev = fm::createDefaultBackend(fm::BackendType::Null);
        auto cl = dev->createCommandList();
        auto m1 = dev->createPipeline(), m2 = dev->createPipeline(), m3 = dev->createPipeline();
        auto buf = dev->createBuffer(16);
        fm::web::WebFrameBindings nb;
        nb.meshVertices = nb.meshIndices = nb.drawRecord = [&](int) { return buf.get(); };
        nb.lines = nb.overlay = buf.get();
        nb.meshPipeline = m1.get(); nb.linePipeline = m2.get(); nb.overlayPipeline = m3.get();
        CHECK(fm::web::recordEditorFrame(w, *cl, nb), "null recording ok");
        auto* ncl = dynamic_cast<fm::nullrhi::NullCommandList*>(cl.get());
        std::size_t nIdx = 0, nPlain = 0;
        std::uint64_t nIndices = 0;
        for (const auto& d : ncl->draws) { if (d.indexed) { ++nIdx; nIndices += d.count; } else ++nPlain; }
        CHECK(ncl->began && ncl->ended && nIdx == std::size_t(draws) && nPlain == 2 && nIndices == cs.stats().indices,
              "Null RHI captured the same draws as the WebGL2 stream");
        // Pipeline state reached the Null pipeline objects (deferred-state contract).
        auto* np = dynamic_cast<fm::nullrhi::NullPipeline*>(m1.get());
        CHECK(np && np->material().baseColor.w == 1.0f, "material set on the mesh pipeline");
        // Picking: the box under the projected centre of its bounds.
        CHECK(w.pickAt(-10.0f, -10.0f) == 0, "pick outside viewport");
    }

    // ---- FluidVolume3D: C++ SPH simulation, particle buffer, RHI particle pass ----
    {
        WebEditorHost w;
        auto r3 = [&](const std::string& id, const std::string& args = "{}") { return w.executeCommand(id, args); };
        r3("scene.create_root", "{\"type\":\"Node3D\"}");
        std::uint64_t fl = idOf(r3("node.create", "{\"type\":\"FluidVolume3D\",\"name\":\"Tank\"}"));
        CHECK(fl != 0, "FluidVolume3D created");
        {
            JsonValue s0 = parse(w.snapshot());
            (void)s0;
            r3("node.select", "{\"id\":" + q(fl) + "}");
            JsonValue s1 = parse(w.snapshot());
            const JsonValue* p0 = s1.find("inspector")->find("position");
            CHECK(p0 && std::fabs(p0->asArray()[1].asNumber() - 1.25) < 1e-4, "new fluid container rests on the floor (y = size.y/2)");
            r3("node.set_transform", "{\"id\":" + q(fl) + ",\"position\":[0,0,0]}");
        }
        CHECK(ok(r3("node.set_property", "{\"id\":" + q(fl) + ",\"key\":\"fluid.particles\",\"value\":1200}")), "set fluid.particles");
        CHECK(ok(r3("node.set_property", "{\"id\":" + q(fl) + ",\"key\":\"fluid.size\",\"value\":[3,2,1.5]}")), "set fluid.size");
        CHECK(!ok(r3("node.set_property", "{\"id\":" + q(fl) + ",\"key\":\"fluid.bogus\",\"value\":1}")), "unknown fluid key rejected");
        CHECK(!ok(r3("node.set_property", "{\"id\":" + q(fl) + ",\"key\":\"fluid.foam\",\"value\":3}")), "fluid.foam type-checked");
        w.tick(1.0f / 60.0f);
        const fm::sph::Simulation* sim = w.fluidSimulation(fl);
        CHECK(sim && sim->particleCount() == 1200 && sim->frame() == 1, "simulation spawned and stepped in the editor");
        for (int f = 0; f < 60; ++f) w.tick(1.0f / 60.0f);
        CHECK(sim->frame() == 61, "editor ticks advance the fluid");
        w.renderPrepare(640, 480);
        CHECK(w.particleCount() >= 1200, "particle buffer holds every fluid particle (+ foam)");
        const float* pb = w.particleBuffer();
        bool finite = true, inBox = true;
        for (int i = 0; i < w.particleCount(); ++i) {
            const float* r = pb + i * WebEditorHost::kParticleStride;
            for (int k = 0; k < WebEditorHost::kParticleStride; ++k) finite = finite && std::isfinite(r[k]);
            inBox = inBox && std::fabs(r[0]) <= 1.51f && std::fabs(r[1]) <= 1.01f && std::fabs(r[2]) <= 0.76f && r[3] > 0.0f;
        }
        CHECK(finite && inBox, "particles are finite, sized and inside the 3x2x1.5 container");
        // Inspector exposes settings + live stats.
        r3("node.select", "{\"id\":" + q(fl) + "}");
        JsonValue s = parse(w.snapshot());
        const JsonValue* insp = s.find("inspector");
        CHECK(insp && insp->find("fluid") && insp->find("fluid")->find("particles")->asNumber() == 1200, "inspector fluid settings");
        CHECK(insp && insp->find("fluidStats") && insp->find("fluidStats")->find("particles")->asNumber() == 1200, "inspector fluid stats");
        // RHI: one instanced particle draw of 4 vertices x particleCount.
        fm::webgl2::CommandStream cs;
        fm::webgl2::StreamPipeline pm(fm::webgl2::PipelineKind::LitMesh), pl(fm::webgl2::PipelineKind::Lines),
            po(fm::webgl2::PipelineKind::Overlay), pp(fm::webgl2::PipelineKind::Particles);
        fm::webgl2::StreamBuffer lines(fm::webgl2::kLines, 0), overlay(fm::webgl2::kOverlay, 0), parts(fm::webgl2::kParticles, 0);
        fm::web::WebFrameBindings b;
        b.meshVertices = b.meshIndices = b.drawRecord = [&](int) -> fm::RHIBuffer* { return nullptr; };
        b.lines = &lines; b.overlay = &overlay; b.particles = &parts;
        b.meshPipeline = &pm; b.linePipeline = &pl; b.overlayPipeline = &po; b.particlePipeline = &pp;
        CHECK(fm::web::recordEditorFrame(w, cs, b), "fluid frame records");
        bool sawParticleDraw = false;
        const auto& wd = cs.words();
        for (std::size_t i = 0; i + 4 < wd.size(); ++i)
            if (wd[i] == fm::webgl2::OP_PIPELINE && wd[i + 1] == 3u) {
                // PIPELINE 3, VERTEX_BUF 0 kParticles 0, VIEW_PROJ (16), DRAW 4 n
                std::size_t j = i + 2;
                const bool vb = wd[j] == fm::webgl2::OP_VERTEX_BUF && wd[j + 1] == 0 && wd[j + 2] == fm::webgl2::kParticles;
                j += 4;
                if (wd[j] == fm::webgl2::OP_VIEW_PROJ) j += 17;
                sawParticleDraw = vb && wd[j] == fm::webgl2::OP_DRAW && wd[j + 1] == 4u && wd[j + 2] == std::uint32_t(w.particleCount());
            }
        CHECK(sawParticleDraw, "stream: PIPELINE(Particles) -> VERTEX_BUF(kParticles) -> DRAW(4, count)");
        CHECK(cs.stats().unsupported == 0, "no unsupported RHI calls");
        // Container outline in the editor (12 edges) on top of the grid.
        CHECK(w.lineVertexCount() >= 24, "container outline lines");
        // Settings change respawns; transform change does not.
        const std::uint64_t before = sim->frame();
        r3("node.set_transform", "{\"id\":" + q(fl) + ",\"position\":[0.5,0,0]}");
        w.tick(1.0f / 60.0f);
        sim = w.fluidSimulation(fl);
        CHECK(sim && sim->frame() == before + 1, "moving the container keeps the simulation");
        r3("node.set_property", "{\"id\":" + q(fl) + ",\"key\":\"fluid.particleScale\",\"value\":1.5}");
        w.tick(1.0f / 60.0f);
        sim = w.fluidSimulation(fl);
        CHECK(sim && sim->frame() == before + 2, "render-only particleScale does not respawn");
        r3("node.set_property", "{\"id\":" + q(fl) + ",\"key\":\"fluid.viscosity\",\"value\":0.01}");
        w.tick(1.0f / 60.0f);
        sim = w.fluidSimulation(fl);
        CHECK(sim && sim->frame() == 1, "physics setting change respawns the fluid");
        // simulate=false freezes it in the editor.
        r3("node.set_property", "{\"id\":" + q(fl) + ",\"key\":\"fluid.simulate\",\"value\":false}");
        w.tick(1.0f / 60.0f);
        w.tick(1.0f / 60.0f);
        sim = w.fluidSimulation(fl);
        CHECK(sim && sim->frame() == 1, "simulate=false pauses the editor simulation");
        {
            JsonValue fs = parse(r3("fluid.stats", "{\"id\":" + q(fl) + "}"));
            CHECK(fs.find("ok")->asBool() && fs.find("particles")->asNumber() == 1200, "fluid.stats poll");
            CHECK(!ok(r3("fluid.stats", "{\"id\":999999}")), "fluid.stats rejects unknown ids");
        }
        CHECK(ok(r3("fluid.reset", "{\"id\":" + q(fl) + "}")), "fluid.reset");
        sim = w.fluidSimulation(fl);
        CHECK(sim && sim->frame() == 0 && sim->particleCount() == 1200, "reset respawns immediately");
        CHECK(!ok(r3("fluid.reset", "{\"id\":999999}")), "fluid.reset rejects non-fluid ids");
        // Scene round-trip keeps the fluid settings.
        std::string scene = w.sceneJson();
        CHECK(scene.find("\"fluid\"") != std::string::npos && scene.find("\"particles\":1200") != std::string::npos, "scene export carries fluid settings");
        // Undo restores the previous setting; deleting the node drops the runtime.
        CHECK(ok(r3("edit.undo")), "undo");
        r3("node.delete", "{\"id\":" + q(fl) + "}");
        w.tick(1.0f / 60.0f);
        CHECK(w.fluidSimulation(fl) == nullptr, "deleted fluid node releases its simulation");
        w.renderPrepare(640, 480);
        CHECK(w.particleCount() == 0, "no particles without fluid nodes");
        CHECK(!ok(r3("node.set_property", "{\"id\":1,\"key\":\"fluid.particles\",\"value\":10}")), "fluid.* rejected on other node types");
    }

    // ---- Water3D: C++ FFT ocean -> generated mesh slot -> water draw ----------
    {
        WebEditorHost w;
        auto r4 = [&](const std::string& id, const std::string& args = "{}") { return w.executeCommand(id, args); };
        r4("scene.create_root", "{\"type\":\"Node3D\"}");
        const int staticMeshes = w.meshCount();
        const std::uint32_t rev0 = w.meshLibraryRevision();
        std::uint64_t wa = idOf(r4("node.create", "{\"type\":\"Water3D\",\"name\":\"Sea\"}"));
        CHECK(wa != 0, "Water3D created");
        CHECK(ok(r4("node.set_property", "{\"id\":" + q(wa) + ",\"key\":\"water.grid\",\"value\":32}")), "water.grid");
        CHECK(!ok(r4("node.set_property", "{\"id\":" + q(wa) + ",\"key\":\"water.fftResolution\",\"value\":48}")), "non power-of-two FFT rejected");
        CHECK(!ok(r4("node.set_property", "{\"id\":" + q(wa) + ",\"key\":\"water.nope\",\"value\":1}")), "unknown water key rejected");
        w.tick(1.0f / 60.0f);
        CHECK(w.meshCount() == staticMeshes + 1, "ocean took one generated mesh slot");
        const fm::PrimitiveMeshData* om = w.mesh(staticMeshes);
        CHECK(om && om->vertexCount() == 33u * 33u && om->indices.size() == 32u * 32u * 6u, "ocean grid 33x33 vertices");
        CHECK(w.meshLibraryRevision() != rev0 && w.meshRevision(staticMeshes) > 0, "mesh revisions bumped");
        bool fin = true, up = true;
        for (std::size_t i = 0; i < om->vertices.size(); i += 6) {
            for (int k = 0; k < 6; ++k) fin = fin && std::isfinite(om->vertices[i + std::size_t(k)]);
            up = up && om->vertices[i + 4] > 0.0f;
        }
        CHECK(fin && up, "ocean vertices finite, normals point up");
        const float y0 = om->vertices[6 * 100 + 1];
        const std::uint32_t r1 = w.meshRevision(staticMeshes);
        w.tick(1.0f / 30.0f);
        CHECK(w.meshRevision(staticMeshes) == r1 + 1 && std::fabs(w.mesh(staticMeshes)->vertices[6 * 100 + 1] - y0) > 1e-5f, "waves animate");
        const int draws = w.renderPrepare(640, 480);
        bool waterDraw = false;
        for (int i = 0; i < draws; ++i) {
            const float* rec = w.drawBuffer() + i * WebEditorHost::kDrawStride;
            if (int(rec[20]) == staticMeshes && rec[22] == 2.0f && std::fabs(rec[16] - 0.1f) < 1e-4f) waterDraw = true;
        }
        CHECK(waterDraw, "draw record: ocean slot, water shading (2), reference water colour");
        const float hgt = w.waterHeightAt(wa, 3.0f, -4.0f);
        CHECK(std::isfinite(hgt) && std::fabs(hgt) < 10.0f, "waterHeightAt query");
        r4("node.set_transform", "{\"id\":" + q(wa) + ",\"position\":[0,5,0]}");
        CHECK(std::fabs(w.waterHeightAt(wa, 3.0f, -4.0f) - (hgt + 5.0f)) < 1e-3f, "height follows the node transform");
        // Freeze in editor.
        r4("node.set_property", "{\"id\":" + q(wa) + ",\"key\":\"water.simulate\",\"value\":false}");
        const float t0 = w.oceanOf(wa)->time();
        w.tick(1.0f / 60.0f);
        CHECK(w.oceanOf(wa)->time() == t0, "simulate=false freezes the ocean");
        // Scene round trip; old scenes with mesh=plane don't double draw.
        const std::string sj = w.sceneJson();
        CHECK(sj.find("\"water\"") != std::string::npos && sj.find("\"grid\":32") != std::string::npos, "scene carries water settings");
        r4("node.select", "{\"id\":" + q(wa) + "}");
        JsonValue sn = parse(w.snapshot());
        CHECK(sn.find("inspector")->find("water") && sn.find("inspector")->find("waterStats")->find("vertices")->asNumber() == 33 * 33, "inspector water + stats");
        // Delete frees the slot; a new ocean reuses it.
        r4("node.delete", "{\"id\":" + q(wa) + "}");
        w.tick(1.0f / 60.0f);
        CHECK(w.oceanOf(wa) == nullptr && w.mesh(staticMeshes)->indices.empty(), "deleted ocean frees its mesh slot");
        std::uint64_t wb = idOf(r4("node.create", "{\"type\":\"Water3D\",\"name\":\"Sea2\"}"));
        w.tick(1.0f / 60.0f);
        CHECK(wb && w.meshCount() == staticMeshes + 1 && !w.mesh(staticMeshes)->indices.empty(), "slot reused");
        // Recording skips empty slots and draws the ocean through the mesh pipeline.
        w.renderPrepare(640, 480);
        auto dev = fm::createDefaultBackend(fm::BackendType::Null);
        auto cl = dev->createCommandList();
        auto p1 = dev->createPipeline(), p2 = dev->createPipeline(), p3 = dev->createPipeline();
        auto buf = dev->createBuffer(16);
        fm::web::WebFrameBindings nb;
        nb.meshVertices = nb.meshIndices = nb.drawRecord = [&](int) { return buf.get(); };
        nb.lines = nb.overlay = buf.get();
        nb.meshPipeline = p1.get(); nb.linePipeline = p2.get(); nb.overlayPipeline = p3.get();
        CHECK(fm::web::recordEditorFrame(w, *cl, nb), "ocean frame records");
        auto* ncl = dynamic_cast<fm::nullrhi::NullCommandList*>(cl.get());
        bool sawOcean = false;
        for (const auto& d : ncl->draws) sawOcean = sawOcean || (d.indexed && d.count == 128u * 128u * 6u);
        CHECK(sawOcean, "Null RHI drew the default 128x128 ocean grid");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail ? 1 : 0;
}
