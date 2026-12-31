// ============================================================================
// FM Engine — Web Editor host (the C++ side of the browser editor)
// ----------------------------------------------------------------------------
// Everything the browser editor shows comes from this class; the JS layer
// only renders snapshots and forwards input. It drives the real editor
// systems:
//
//   EditorSession (Studio.h)    command palette, panel layout, selection,
//                               viewport, script/asset/physics inspectors
//   HierarchyEditor             create / delete / rename / reparent /
//                               duplicate / transform / component edits,
//                               all undoable (Scene command stack)
//   Viewport + TransformGizmo   orbit camera, picking, move/rotate/scale
//   PhysicsWorld                Play mode simulation
//   ScriptInterpreter           per-node FM Script at runtime
//   AssetRegistry               the res:// file system dock
//
// Godot reference (layout and behaviour): editor/editor_node.cpp (scene
// tabs, run/stop), editor/scene_tree_dock.cpp (create root / add / delete /
// duplicate / reparent), editor/inspector_dock.cpp, editor/history_dock.cpp,
// editor/filesystem_dock.cpp, editor/plugins/node_3d_editor_plugin.cpp
// (navigation, gizmo, snapping, view axis buttons),
// editor/project_manager.cpp (projects, run, import/export).
//
// Documents: scenes and projects are saved as ".fm" files — an 20-byte
// binary header (magic, version, payload length, CRC-32) followed by a JSON
// payload. Unlike SceneSerializer / SceneFormat, the payload keeps node
// names, types and every component, so a save/load round-trip is exact.
// ============================================================================
#pragma once

#include "EnvironmentState.h"
#include "HierarchyEditor.h"
#include "ProjectManager.h"
#include "Studio.h"
#include "Viewport.h"
#include "FlowDocument.h"
#include "../material/LayeredMaterial.h"
#include "../physics/api/PhysicsWorld.h"
#include "../rendering/PrimitiveMeshes.h"
#include "../rendering/SPHFluid3D.h"
#include "../rendering/OceanFFT.h"
#include "../scripting/ScriptInterpreter.h"
#include "../../shared/Json.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fm {
namespace web {

constexpr const char* kEditorVersion = "FM Engine 4.8 (web editor, C++/Wasm)";
constexpr float kPi = 3.14159265358979f;
constexpr float kDeg = kPi / 180.0f;

// ---------------------------------------------------------------------------
// Small JSON writer (the snapshot is rebuilt often; no DOM needed).
// ---------------------------------------------------------------------------
class JsonWriter {
public:
    JsonWriter& beginObject() { sep(); s_ += '{'; stack_.push_back(true); return *this; }
    JsonWriter& endObject() { s_ += '}'; stack_.pop_back(); return *this; }
    JsonWriter& beginArray() { sep(); s_ += '['; stack_.push_back(true); return *this; }
    JsonWriter& endArray() { s_ += ']'; stack_.pop_back(); return *this; }
    JsonWriter& key(const std::string& k) { sep(); writeString(k); s_ += ':'; pending_ = true; return *this; }
    JsonWriter& value(const std::string& v) { sep(); writeString(v); return *this; }
    JsonWriter& value(const char* v) { return value(std::string(v ? v : "")); }
    JsonWriter& value(bool v) { sep(); s_ += v ? "true" : "false"; return *this; }
    JsonWriter& value(int v) { return integer(v); }
    JsonWriter& value(unsigned v) { return integer(static_cast<long long>(v)); }
    JsonWriter& value(long long v) { return integer(v); }
    JsonWriter& value(unsigned long long v) { return integer(static_cast<long long>(v)); }
    JsonWriter& value(unsigned long v) { return integer(static_cast<long long>(v)); }
    JsonWriter& value(long v) { return integer(static_cast<long long>(v)); }
    JsonWriter& value(double v) {
        sep();
        if (!std::isfinite(v)) { s_ += "null"; return *this; }
        char buf[40];
        std::snprintf(buf, sizeof(buf), "%.7g", v);
        s_ += buf;
        return *this;
    }
    JsonWriter& value(float v) { return value(static_cast<double>(v)); }
    JsonWriter& null() { sep(); s_ += "null"; return *this; }
    JsonWriter& raw(const std::string& json) { sep(); s_ += json.empty() ? "null" : json; return *this; }
    JsonWriter& vec3(const Vec3& v) { beginArray(); value(v.x); value(v.y); value(v.z); return endArray(); }
    template <class T> JsonWriter& kv(const std::string& k, const T& v) { key(k); return value(v); }
    const std::string& str() const { return s_; }

private:
    JsonWriter& integer(long long v) { sep(); s_ += std::to_string(v); return *this; }
    void sep() {
        if (pending_) { pending_ = false; return; }
        if (!stack_.empty()) {
            if (!stack_.back()) s_ += ',';
            stack_.back() = false;
        }
    }
    void writeString(const std::string& v) {
        s_ += '"';
        for (char c : v) {
            switch (c) {
                case '"': s_ += "\\\""; break;
                case '\\': s_ += "\\\\"; break;
                case '\n': s_ += "\\n"; break;
                case '\r': s_ += "\\r"; break;
                case '\t': s_ += "\\t"; break;
                default:
                    if (static_cast<unsigned char>(c) < 0x20) {
                        char b[8];
                        std::snprintf(b, sizeof(b), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
                        s_ += b;
                    } else {
                        s_ += c;
                    }
            }
        }
        s_ += '"';
    }
    std::string s_;
    std::vector<bool> stack_;
    bool pending_ = false;
};

// Typed access to a parsed argument object.
class Args {
public:
    Args() = default;
    explicit Args(const std::string& json) {
        if (json.empty()) { ok_ = true; return; }
        ok_ = parseJson(json, v_) && v_.type() == JsonValue::Type::Object;
    }
    bool ok() const { return ok_; }
    const JsonValue* get(const std::string& k) const { return ok_ && v_.type() == JsonValue::Type::Object ? v_.find(k) : nullptr; }
    bool has(const std::string& k) const { return get(k) != nullptr; }
    std::string str(const std::string& k, const std::string& def = "") const {
        const JsonValue* x = get(k);
        if (!x) return def;
        if (x->type() == JsonValue::Type::String) return x->asString();
        if (x->type() == JsonValue::Type::Number) {
            char b[40];
            std::snprintf(b, sizeof(b), "%.17g", x->asNumber());
            return b;
        }
        if (x->type() == JsonValue::Type::Bool) return x->asBool() ? "true" : "false";
        return def;
    }
    double num(const std::string& k, double def = 0.0) const {
        const JsonValue* x = get(k);
        if (!x) return def;
        if (x->type() == JsonValue::Type::Number) return x->asNumber();
        if (x->type() == JsonValue::Type::Bool) return x->asBool() ? 1.0 : 0.0;
        if (x->type() == JsonValue::Type::String) {
            char* end = nullptr;
            double d = std::strtod(x->asString().c_str(), &end);
            return (end && end != x->asString().c_str()) ? d : def;
        }
        return def;
    }
    bool boolean(const std::string& k, bool def = false) const {
        const JsonValue* x = get(k);
        if (!x) return def;
        if (x->type() == JsonValue::Type::Bool) return x->asBool();
        if (x->type() == JsonValue::Type::Number) return x->asNumber() != 0.0;
        if (x->type() == JsonValue::Type::String) return x->asString() == "true" || x->asString() == "1";
        return def;
    }
    std::uint64_t id(const std::string& k) const {
        double d = num(k, 0.0);
        return d > 0.0 ? static_cast<std::uint64_t>(d) : 0;
    }
    bool vec3(const std::string& k, Vec3& out) const {
        const JsonValue* x = get(k);
        if (!x || x->type() != JsonValue::Type::Array || x->asArray().size() < 3) return false;
        const auto& a = x->asArray();
        for (int i = 0; i < 3; ++i)
            if (a[i].type() != JsonValue::Type::Number || !std::isfinite(a[i].asNumber())) return false;
        out = Vec3(static_cast<float>(a[0].asNumber()), static_cast<float>(a[1].asNumber()),
                   static_cast<float>(a[2].asNumber()));
        return true;
    }
    const JsonValue& raw() const { return v_; }

private:
    JsonValue v_;
    bool ok_ = false;
};

// ---------------------------------------------------------------------------
// Binary helpers: CRC-32 (zlib polynomial), base64, .fm container.
// ---------------------------------------------------------------------------
inline std::uint32_t crc32(const std::uint8_t* data, std::size_t n) {
    static std::uint32_t table[256];
    static bool init = false;
    if (!init) {
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        init = true;
    }
    std::uint32_t c = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < n; ++i) c = table[(c ^ data[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

inline std::string base64Encode(const std::string& in) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    std::size_t i = 0;
    for (; i + 2 < in.size(); i += 3) {
        std::uint32_t v = (std::uint8_t(in[i]) << 16) | (std::uint8_t(in[i + 1]) << 8) | std::uint8_t(in[i + 2]);
        out += t[v >> 18]; out += t[(v >> 12) & 63]; out += t[(v >> 6) & 63]; out += t[v & 63];
    }
    if (i + 1 == in.size()) {
        std::uint32_t v = std::uint8_t(in[i]) << 16;
        out += t[v >> 18]; out += t[(v >> 12) & 63]; out += "==";
    } else if (i + 2 == in.size()) {
        std::uint32_t v = (std::uint8_t(in[i]) << 16) | (std::uint8_t(in[i + 1]) << 8);
        out += t[v >> 18]; out += t[(v >> 12) & 63]; out += t[(v >> 6) & 63]; out += '=';
    }
    return out;
}

inline bool base64Decode(const std::string& in, std::string& out) {
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+' || c == '-') return 62;
        if (c == '/' || c == '_') return 63;
        return -1;
    };
    out.clear();
    std::uint32_t acc = 0;
    int bits = 0;
    for (char c : in) {
        if (c == '=' || c == '\n' || c == '\r' || c == ' ') continue;
        int v = val(c);
        if (v < 0) return false;
        acc = (acc << 6) | static_cast<std::uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out += static_cast<char>((acc >> bits) & 0xFF);
        }
    }
    return true;
}

// .fm container: 8-byte magic, u32 version, u32 payload length, u32 CRC-32.
constexpr std::size_t kFmHeaderSize = 20;
constexpr const char kSceneMagic[9] = "FMSCENE\0";
constexpr const char kProjectMagic[9] = "FMPROJ\0\0";

inline std::string packContainer(const char magic[9], const std::string& payload) {
    std::string out(magic, 8);
    auto u32 = [&](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) out += static_cast<char>((v >> (8 * i)) & 0xFF);
    };
    u32(1);
    u32(static_cast<std::uint32_t>(payload.size()));
    u32(crc32(reinterpret_cast<const std::uint8_t*>(payload.data()), payload.size()));
    out += payload;
    return out;
}

// Returns false with a precise reason. Plain JSON ('{' first) is accepted
// too (hand-written / older text documents).
inline bool unpackContainer(const std::string& data, const char magic[9], const char* what,
                            std::string& payload, std::string& err) {
    if (!data.empty() && data[0] == '{') { payload = data; return true; }
    if (data.size() < kFmHeaderSize) {
        err = std::string(what) + ": file too small for a .fm header (" + std::to_string(data.size()) + " bytes)";
        return false;
    }
    if (std::memcmp(data.data(), magic, 8) != 0) {
        bool other = std::memcmp(data.data(), magic == kSceneMagic ? kProjectMagic : kSceneMagic, 8) == 0;
        err = std::string(what) + (other ? ": this .fm file is a " + std::string(magic == kSceneMagic ? "project" : "scene") +
                                               ", not a " + (magic == kSceneMagic ? "scene" : "project")
                                         : ": not an FM document (bad magic)");
        return false;
    }
    auto u32 = [&](std::size_t off) {
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= std::uint32_t(std::uint8_t(data[off + i])) << (8 * i);
        return v;
    };
    std::uint32_t version = u32(8), len = u32(12), crc = u32(16);
    if (version != 1) { err = std::string(what) + ": unsupported .fm version " + std::to_string(version); return false; }
    if (len != data.size() - kFmHeaderSize) {
        err = std::string(what) + ": truncated or padded (header says " + std::to_string(len) + " bytes, file has " +
              std::to_string(data.size() - kFmHeaderSize) + ")";
        return false;
    }
    payload = data.substr(kFmHeaderSize);
    std::uint32_t actual = crc32(reinterpret_cast<const std::uint8_t*>(payload.data()), payload.size());
    if (actual != crc) { err = std::string(what) + ": CRC-32 mismatch (file is corrupted)"; return false; }
    return true;
}

// ---------------------------------------------------------------------------
// Rotation helpers: Godot's default Euler order is YXZ (R = Ry * Rx * Rz).
// ---------------------------------------------------------------------------
inline Quat quatFromEulerYXZ(const Vec3& deg) {
    return (Quat::fromAxisAngle(Vec3(0, 1, 0), deg.y * kDeg) * Quat::fromAxisAngle(Vec3(1, 0, 0), deg.x * kDeg) *
            Quat::fromAxisAngle(Vec3(0, 0, 1), deg.z * kDeg))
        .normalized();
}

inline Vec3 eulerYXZFromQuat(const Quat& q) {
    Mat4 m = Mat4::rotation(q.normalized());
    auto r = [&](int row, int col) { return m.m[col][row]; };
    float sx = std::max(-1.0f, std::min(1.0f, -r(1, 2)));
    float x = std::asin(sx), y, z;
    if (std::fabs(sx) < 0.99999f) {
        y = std::atan2(r(0, 2), r(2, 2));
        z = std::atan2(r(1, 0), r(1, 1));
    } else {  // gimbal lock: fold Z into Y
        y = std::atan2(-r(2, 0), r(0, 0));
        z = 0.0f;
    }
    auto clean = [](float d) { return std::fabs(d) < 1e-4f ? 0.0f : d; };
    return Vec3(clean(x / kDeg), clean(y / kDeg), clean(z / kDeg));
}

// ---------------------------------------------------------------------------
// Node catalog (Godot "Create New Node" dialog subset that FM implements).
// ---------------------------------------------------------------------------
struct NodeTypeInfo {
    const char* type;
    const char* base;
    const char* category;  // "3D", "2D", "Node"
    const char* mesh;      // default mesh ("" = none)
    const char* body;      // default body
    const char* description;
};

inline const std::vector<NodeTypeInfo>& nodeTypes() {
    static const std::vector<NodeTypeInfo> types = {
        // ====================================================================
        // OTHER NODES — Core, Managers, AI, Gameplay, Net, Anim, Audio
        // ====================================================================
        {"Node", "", "Core", "", "none", "Base class for all scene tree nodes."},
        {"NodeGroup", "Node", "Other", "", "none", "Logical container grouping non-spatial nodes."},
        {"Timer", "Node", "Other", "", "none", "Countdown timer firing timeout() (core/Timer.h)."},
        {"SignalBus", "Node", "Other", "", "none", "Global decoupled pub/sub signal hub (core/SignalSystem.h)."},
        {"EventQueueNode", "Node", "Other", "", "none", "Deferred event queue dispatcher."},
        {"ResourcePreloader", "Node", "Other", "", "none", "Preloads scene, mesh, audio & shader resources."},
        {"LocalizationNode", "Node", "Other", "", "none", "Locale & translation table node (core/Localization.h)."},
        {"VideoPlayer", "Node", "Other", "", "none", "Video stream playback node (media/VideoPlayer.h)."},
        {"SubViewport", "Node", "Other", "", "none", "Nested offscreen render viewport (rendering/SubViewport.h)."},
        {"InputMapNode", "Node", "Other", "", "none", "Input action bindings & remapping (InputConfigurator.h)."},
        {"GamepadNode", "Node", "Other", "", "none", "Controller rumble, axis & button events."},
        {"TouchGestureNode", "Node", "Other", "", "none", "Swipe, pinch, double-tap & long-press recognizer."},
        {"DebugDrawNode", "Node", "Other", "", "none", "Runtime debug gizmo/line overlay node."},
        {"ProfilerMarkerNode", "Node", "Other", "", "none", "Custom CPU/GPU timing scope marker."},
        {"ShaderGlobalsNode", "Node", "Other", "", "none", "Global shader uniform parameter controller."},
        {"ReplayRecorderNode", "Node", "Other", "", "none", "Records & plays back deterministic input replays."},
        // ---- World & Environment Managers ----
        {"SceneManager", "Node", "World", "", "none", "Scene lifecycle & streaming manager (core/SceneManagerSystem.h)."},
        {"SaveGameNode", "Node", "World", "", "none", "Save/load checkpoint manager (core/SaveSystem.h, GameplaySave.h)."},
        {"CloudSaveNode", "Node", "World", "", "none", "Cloud save slot synchronization manager."},
        {"WorldEnvironment", "Node", "World", "", "none", "Sky, fog, IBL & lighting environment (rendering/Environment.h)."},
        {"ProceduralSkyNode", "Node", "World", "", "none", "Physically-based dynamic sky dome (rendering/ProceduralSky.h)."},
        {"TimeOfDayNode", "Node", "World", "", "none", "Sun arc, day/night cycle & sky tint controller."},
        {"WeatherEnvironment", "Node", "World", "", "none", "Rain, snow, wind & cloud controller (rendering/WeatherEnvironment.h)."},
        {"PostProcessNode", "Node", "World", "", "none", "Bloom/SSAO/SSR/DoF/LUT stack (rendering/PostProcessing.h)."},
        {"WorldPartition", "Node", "World", "", "none", "Open-world grid cell streaming (world/WorldPartition.h)."},
        {"ProceduralWorld", "Node", "World", "", "none", "Procedural biome/chunk world generator (gameplay/ProceduralWorld.h)."},
        {"SpawnerNode", "Node", "World", "", "none", "Configurable prefab/node spawner manager."},
        {"PoolManagerNode", "Node", "World", "", "none", "Zero-allocation object pool controller."},
        // ---- Networking & Multiplayer ----
        {"HTTPRequest", "Node", "Net", "", "none", "Async HTTP request client (core/HTTPClient.h)."},
        {"WebSocketClient", "Node", "Net", "", "none", "Realtime WebSocket client connection."},
        {"WebSocketServer", "Node", "Net", "", "none", "Realtime WebSocket server listener."},
        {"WebRTCPeerNode", "Node", "Net", "", "none", "Peer-to-peer WebRTC data/media channel."},
        {"MultiplayerSpawner", "Node", "Net", "", "none", "Replicates spawned scene nodes across peers (core/Networking.h)."},
        {"MultiplayerSynchronizer", "Node", "Net", "", "none", "Synchronizes node state & RPC updates (core/NetworkingRPC.h)."},
        {"DedicatedServerNode", "Node", "Net", "", "none", "Headless dedicated server host controller (core/DedicatedServer.h)."},
        {"LobbyNode", "Node", "Net", "", "none", "Multiplayer room & player roster controller."},
        {"MatchmakingNode", "Node", "Net", "", "none", "Queue & matchmaking session coordinator."},
        {"VoiceChatNode", "Node", "Net", "", "none", "Spatial/channel voice chat stream node."},
        {"LeaderboardNode", "Node", "Net", "", "none", "Score submission & leaderboard query node."},
        // ---- Animation (non-spatial) ----
        {"AnimationPlayer", "Node", "Anim", "", "none", "Plays keyframed & skeletal clips (SkeletalAnimationPlayer.h)."},
        {"AnimationTree", "Node", "Anim", "", "none", "State machine & blend tree graph (AnimStateMachine.h)."},
        {"Tween", "Node", "Anim", "", "none", "Procedural property/method interpolator (animation/Tween.h)."},
        {"CutscenePlayer", "Node", "Anim", "", "none", "Multi-track cinematic cutscene sequencer (animation/Cutscene.h)."},
        {"TimelinePlayer", "Node", "Anim", "", "none", "Event & camera timeline director."},
        {"SequencerNode", "Node", "Anim", "", "none", "Procedural action/cue sequencer."},
        {"AnimationEventNode", "Node", "Anim", "", "none", "Timeline event dispatcher (animation/AnimEvents.h)."},
        {"MotionMatcher", "Node", "Anim", "", "none", "Pose database motion matching controller (animation/MotionMatching.h)."},
        // ---- Audio (non-spatial) ----
        {"AudioStreamPlayer", "Node", "Audio", "", "none", "Non-positional audio stream player (audio/AudioStreamPlayer.h)."},
        {"MusicPlayer", "Node", "Audio", "", "none", "Adaptive music & crossfade controller (audio/MusicSystem.h)."},
        {"AudioBusNode", "Node", "Audio", "", "none", "Audio mixer bus & DSP effect chain (AudioMixer.h, AudioDSP.h)."},
        {"AudioEffectReverb", "Node", "Audio", "", "none", "Algorithmic reverb DSP effect."},
        {"AudioEffectEQ", "Node", "Audio", "", "none", "Multi-band parametric equalizer DSP effect."},
        {"AudioEffectCompressor", "Node", "Audio", "", "none", "Dynamic range compressor/limiter DSP."},
        {"AudioEffectDelay", "Node", "Audio", "", "none", "Stereo echo/delay feedback DSP effect."},
        {"AudioSpectrumAnalyzer", "Node", "Audio", "", "none", "Realtime FFT frequency spectrum analyzer."},
        // ---- Gameplay & AI ----
        {"GameStateNode", "Node", "Gameplay", "", "none", "Match/game state machine (gameplay/GameplayFramework.h)."},
        {"DialogueNode", "Node", "Gameplay", "", "none", "Branching dialogue session controller (gameplay/DialogueSystem.h)."},
        {"QuestNode", "Node", "Gameplay", "", "none", "Quest & objective tracker (gameplay/QuestSystem.h)."},
        {"ObjectiveNode", "Node", "Gameplay", "", "none", "Single trackable mission/stage objective."},
        {"CombatNode", "Node", "Gameplay", "", "none", "Health, damage, combo & death component (gameplay/CombatSystem.h)."},
        {"StatusEffectsNode", "Node", "Gameplay", "", "none", "Buffs, debuffs, DoT & regen tracker (gameplay/StatusEffects.h)."},
        {"StatsNode", "Node", "Gameplay", "", "none", "Strength, speed, armor & attribute modifiers."},
        {"InventoryNode", "Node", "Gameplay", "", "none", "Item slots, stacking & equipment (gameplay/InventorySystem.h)."},
        {"LootTableNode", "Node", "Gameplay", "", "none", "Weighted random item/reward drop generator."},
        {"CraftingNode", "Node", "Gameplay", "", "none", "Recipe verification & item crafting node."},
        {"EconomyNode", "Node", "Gameplay", "", "none", "Currency wallets, shops & transaction ledger."},
        {"SkillProgressionNode", "Node", "Gameplay", "", "none", "XP, levels & skill unlock tree (gameplay/SkillProgression.h)."},
        {"FactionNode", "Node", "Gameplay", "", "none", "Team allegiance & reputation matrix."},
        {"AchievementNode", "Node", "Gameplay", "", "none", "Milestone unlock & progress tracker."},
        {"WaveSpawnerNode", "Node", "Gameplay", "", "none", "Timed enemy wave progression controller."},
        {"ProjectileManagerNode", "Node", "Gameplay", "", "none", "High-volume pooled projectile simulation."},
        {"StateMachineNode", "Node", "AI", "", "none", "Finite state machine controller."},
        {"StateNode", "Node", "AI", "", "none", "Single state entry inside StateMachineNode."},
        {"BehaviorTreeNode", "Node", "AI", "", "none", "Hierarchical AI behavior tree runner."},
        {"BlackboardNode", "Node", "AI", "", "none", "Shared AI memory key-value blackboard."},
        {"AIPerceptionNode", "Node", "AI", "", "none", "Sight, hearing & damage sense evaluator."},
        {"PathfinderNode", "Node", "AI", "", "none", "A* / NavMesh query pathfinder helper."},

        // ====================================================================
        // 3D NODES — 3D Workspace (Spatial, Physics3D, VFX, Nav3D, Audio3D, XR)
        // ====================================================================
        {"Node3D", "Node", "3D", "", "none", "Most basic 3D node: a transform in 3D space."},
        {"Marker3D", "Node3D", "3D", "", "none", "Editor position/transform reference marker in 3D."},
        {"SpawnPoint3D", "Node3D", "3D", "", "none", "Player/entity 3D spawn locator."},
        {"Waypoint3D", "Node3D", "3D", "", "none", "Patrol or route waypoint marker in 3D."},
        {"Checkpoint3D", "Node3D", "3D", "", "none", "3D stage checkpoint trigger anchor."},
        {"RemoteTransform3D", "Node3D", "3D", "", "none", "Pushes its 3D transform to another target Node3D."},
        {"VisibleOnScreenNotifier3D", "Node3D", "3D", "", "none", "Emits signals when entering or leaving camera view."},
        {"MeshInstance3D", "Node3D", "3D", "box", "none", "Displays a built-in primitive or glTF mesh (PrimitiveMeshes.h)."},
        {"StaticMesh3D", "MeshInstance3D", "3D", "box", "none", "Static baked-lighting 3D mesh instance."},
        {"MultiMeshInstance3D", "Node3D", "3D", "box", "none", "GPU-instanced mesh batch renderer (rendering/InstancedRenderer.h)."},
        {"InstancedFoliage3D", "MultiMeshInstance3D", "3D", "plane", "none", "Scattered grass/tree foliage GPU batch."},
        {"GridMap", "Node3D", "3D", "", "none", "3D grid-based voxel/modular tile placement map."},
        {"LODGroup3D", "Node3D", "3D", "", "none", "Distance-based Level-of-Detail mesh switcher."},
        {"Sprite3D", "Node3D", "3D", "quad", "none", "2D sprite quad placed in 3D world space."},
        {"AnimatedSprite3D", "Node3D", "3D", "quad", "none", "Frame-animated sprite billboard in 3D space."},
        {"Billboard3D", "Node3D", "3D", "quad", "none", "Always-camera-facing 3D quad."},
        {"Label3D", "Node3D", "3D", "quad", "none", "Signed-distance-field 3D world text (rendering/SDFText.h)."},
        {"Portal3D", "Node3D", "3D", "quad", "none", "Seamless render/teleport portal plane."},
        {"SubViewport3D", "Node3D", "3D", "quad", "none", "3D screen surface rendering a nested viewport."},
        {"CSGBox3D", "Node3D", "3D", "box", "none", "Constructive solid geometry box primitive."},
        {"CSGSphere3D", "Node3D", "3D", "sphere", "none", "Constructive solid geometry sphere primitive."},
        {"CSGCylinder3D", "Node3D", "3D", "cylinder", "none", "Constructive solid geometry cylinder primitive."},
        {"CSGTorus3D", "Node3D", "3D", "torus", "none", "Constructive solid geometry torus primitive."},
        {"CSGPolygon3D", "Node3D", "3D", "box", "none", "Extruded constructive solid geometry polygon."},
        {"CSGMesh3D", "Node3D", "3D", "box", "none", "Boolean CSG operation on a custom mesh."},
        {"CSGCombiner3D", "Node3D", "3D", "", "none", "Combines child CSG shapes via union/intersect/subtract."},
        // ---- Physics 3D ----
        {"StaticBody3D", "Node3D", "Physics", "box", "static", "Immovable 3D physics body (floors, walls)."},
        {"RigidBody3D", "Node3D", "Physics", "sphere", "rigid", "Dynamic 3D rigid body simulated by Jolt/Rapier/FM physics."},
        {"CharacterBody3D", "Node3D", "Physics", "capsule", "none", "Kinematic 3D character controller (CharacterController.h)."},
        {"AnimatableBody3D", "Node3D", "Physics", "box", "static", "Moving kinematic platform physics body."},
        {"Area3D", "Node3D", "Physics", "", "none", "3D trigger volume emitting body/area enter & exit signals."},
        {"TriggerBox3D", "Area3D", "Physics", "", "none", "Box-shaped 3D event trigger zone."},
        {"BuoyancyVolume3D", "Area3D", "Physics", "", "none", "Fluid buoyancy lift volume for RigidBody3D."},
        {"ForceField3D", "Area3D", "Physics", "", "none", "Radial/directional impulse & wind force zone."},
        {"CollisionShape3D", "Node3D", "Physics", "", "none", "Collision shape attached as a child of a 3D physics body."},
        {"BoxCollider3D", "CollisionShape3D", "Physics", "", "none", "Axis-aligned 3D box collider shape."},
        {"SphereCollider3D", "CollisionShape3D", "Physics", "", "none", "3D sphere collider shape."},
        {"CapsuleCollider3D", "CollisionShape3D", "Physics", "", "none", "3D capsule collider shape."},
        {"CylinderCollider3D", "CollisionShape3D", "Physics", "", "none", "3D cylinder collider shape."},
        {"MeshCollider3D", "CollisionShape3D", "Physics", "", "none", "Convex/trimesh 3D mesh collider."},
        {"SoftBody3D", "Node3D", "Physics", "sphere", "none", "Deformable soft body mesh (physics/SoftBody.h)."},
        {"Cloth3D", "Node3D", "Physics", "plane", "none", "Simulated fabric cloth sheet (physics/ClothSimulation.h)."},
        {"ClothCollider3D", "Node3D", "Physics", "", "none", "Capsule/sphere blocker for Cloth3D simulation."},
        {"VehicleBody3D", "Node3D", "Physics", "box", "none", "Wheeled vehicle physics body (physics/Vehicle.h)."},
        {"VehicleWheel3D", "Node3D", "Physics", "cylinder", "none", "Suspension & friction wheel child of VehicleBody3D."},
        {"Ragdoll3D", "Node3D", "Physics", "", "none", "Articulated ragdoll skeleton body (RagdollDestruction.h)."},
        {"Destructible3D", "Node3D", "Physics", "box", "none", "Fracture/destruction chaos body (physics/ChaosPhysics.h)."},
        {"Joint3D", "Node3D", "Physics", "", "none", "Base 3D physics constraint joint (physics/Constraints3D.h)."},
        {"HingeJoint3D", "Joint3D", "Physics", "", "none", "Single-axis hinge 3D physics joint."},
        {"SliderJoint3D", "Joint3D", "Physics", "", "none", "Linear sliding 3D physics joint."},
        {"SpringJoint3D", "Joint3D", "Physics", "", "none", "Elastic spring-damper 3D joint."},
        {"ConeTwistJoint3D", "Joint3D", "Physics", "", "none", "Ball-socket cone/twist limit 3D joint."},
        {"SixDOFJoint3D", "Joint3D", "Physics", "", "none", "Configurable 6-axis degree-of-freedom joint."},
        {"FixedJoint3D", "Joint3D", "Physics", "", "none", "Rigidly locks two 3D bodies together."},
        {"PinJoint3D", "Joint3D", "Physics", "", "none", "Anchor point pin joint between 3D bodies."},
        {"RayCast3D", "Node3D", "Physics", "", "none", "3D scene raycast query sensor (physics/SceneQuery.h)."},
        {"ShapeCast3D", "Node3D", "Physics", "", "none", "3D swept-volume shape cast query (physics/SceneQuery.h)."},
        // ---- Camera, Lighting, VFX & Environment 3D ----
        {"Camera3D", "Node3D", "3D", "", "none", "Perspective/ortho camera for Game view (ecs/Camera.h)."},
        {"SpringArm3D", "Node3D", "3D", "", "none", "Collision-avoiding 3rd-person camera boom arm."},
        {"CameraShake3D", "Node3D", "3D", "", "none", "Procedural trauma/noise camera shake (CameraShake.h)."},
        {"DirectionalLight3D", "Node3D", "3D", "", "none", "Sun-like parallel directional light (rhi/Lighting.h)."},
        {"PointLight3D", "Node3D", "3D", "", "none", "Omnidirectional 3D point light (rhi/Lighting.h)."},
        {"SpotLight3D", "Node3D", "3D", "", "none", "Cone-shaped 3D spotlight (rhi/Lighting.h)."},
        {"ReflectionProbe", "Node3D", "3D", "", "none", "Local cubemap reflection/IBL probe (GlobalIllumination.h)."},
        {"PlanarReflection3D", "Node3D", "3D", "plane", "none", "Mirror-sharp planar reflection surface."},
        {"LightmapGI", "Node3D", "3D", "", "none", "Baked global illumination lightmap node (GlobalIllumination.h)."},
        {"LightmapProbe", "Node3D", "3D", "", "none", "Single dynamic-object indirect lighting probe."},
        {"VoxelGI", "Node3D", "3D", "", "none", "Realtime voxel-cone global illumination volume."},
        {"SDFGINode", "Node3D", "3D", "", "none", "Signed-distance-field realtime global illumination."},
        {"FogVolume", "Node3D", "3D", "", "none", "Localized volumetric fog region (Fog.h, Volumetric.h)."},
        {"VolumetricFogNode", "Node3D", "3D", "", "none", "Scene-wide participating media volumetric fog."},
        {"CloudVolume3D", "Node3D", "3D", "", "none", "Raymarched volumetric 3D cloud layer."},
        {"LensFlare3D", "Node3D", "3D", "", "none", "Optical sun/light screen-space flare node."},
        {"GPUParticles3D", "Node3D", "3D", "", "none", "GPU-driven 3D particle emitter (GPUParticles.h)."},
        {"GPUParticlesAttractor3D", "Node3D", "3D", "", "none", "Force/attractor field for particles (AdvancedParticleSystem.h)."},
        {"GPUParticlesAttractorBox3D", "GPUParticlesAttractor3D", "3D", "", "none", "Box-shaped GPU particle force field."},
        {"GPUParticlesAttractorSphere3D", "GPUParticlesAttractor3D", "3D", "", "none", "Spherical GPU particle attractor field."},
        {"GPUParticlesCollisionBox3D", "Node3D", "3D", "", "none", "Box bounce collider for GPU particles."},
        {"GPUParticlesCollisionSphere3D", "Node3D", "3D", "", "none", "Sphere bounce collider for GPU particles."},
        {"RibbonTrail3D", "Node3D", "3D", "", "none", "Motion-history ribbon trail for projectiles & swords."},
        {"BeamEffect3D", "Node3D", "3D", "", "none", "Procedural laser/lightning beam VFX."},
        {"FluidVolume3D", "Node3D", "3D", "", "none", "SPH liquid in a box container: double-density pressure, viscosity, foam/spray/bubbles (SPHFluid3D.h)."},
        {"Terrain3D", "Node3D", "3D", "plane", "none", "Heightmap chunked 3D terrain (rendering/Terrain.h)."},
        {"Water3D", "Node3D", "3D", "", "none", "FFT ocean: TMA spectrum, choppy waves, Jacobian foam, fresnel/SSS shading (OceanFFT.h)."},
        {"Decal", "Node3D", "3D", "quad", "none", "Projected 3D surface decal (rendering/Decal.h)."},
        {"Hair3D", "Node3D", "3D", "", "none", "Strand-based 3D hair/fur renderer (rendering/Hair.h)."},
        {"OccluderInstance3D", "Node3D", "3D", "", "none", "Hi-Z / software occlusion blocker (rendering/Occlusion.h)."},
        // ---- Paths, Navigation, Rigging, Audio 3D & XR ----
        {"Path3D", "Node3D", "3D", "", "none", "3D Bezier/Catmull-Rom spline curve (math/BezierCurve.h)."},
        {"PathFollow3D", "Node3D", "3D", "", "none", "Moves along a parent Path3D spline."},
        {"NavigationRegion3D", "Node3D", "World", "", "none", "Baked walkable 3D NavMesh region (navigation/NavMesh3D.h)."},
        {"NavigationAgent3D", "Node3D", "World", "", "none", "3D NavMesh pathfinding & steering agent (NavMeshAgent.h)."},
        {"NavigationObstacle3D", "Node3D", "World", "", "none", "Dynamic 3D avoidance obstacle (navigation/Navigation.h)."},
        {"NavigationLink3D", "Node3D", "World", "", "none", "Jump/drop off-mesh connector between 3D nav regions."},
        {"Skeleton3D", "Node3D", "Anim", "", "none", "3D bone hierarchy for skinning (animation/Skeleton.h)."},
        {"BoneAttachment3D", "Node3D", "Anim", "", "none", "Attaches child node to a Skeleton3D bone."},
        {"IKSolver3D", "Node3D", "Anim", "", "none", "Inverse kinematics limb solver (InverseKinematics.h)."},
        {"IKTarget3D", "Node3D", "Anim", "", "none", "Target/pole locator for IKSolver3D."},
        {"BlendShape3D", "Node3D", "Anim", "", "none", "Morph target facial/mesh blend controller."},
        {"CharacterRig3D", "Node3D", "Anim", "", "none", "High-level humanoid rig retargeting node."},
        {"AudioStreamPlayer3D", "Node3D", "Audio", "", "none", "Spatial 3D audio source with attenuation (audio/Audio3D.h)."},
        {"AudioListener3D", "Node3D", "Audio", "", "none", "Spatial 3D audio listener (audio/Audio3D.h)."},
        {"AudioOcclusion3D", "Node3D", "Audio", "", "none", "Audio wall occlusion probe (AudioOcclusionSystem.h)."},
        {"AudioReverbZone3D", "Node3D", "Audio", "", "none", "Box/sphere 3D acoustic reverb zone."},
        {"XROrigin3D", "Node3D", "XR", "", "none", "VR/AR tracking space origin anchor."},
        {"XRCamera3D", "Node3D", "XR", "", "none", "Stereo head-mounted display XR camera."},
        {"XRController3D", "Node3D", "XR", "", "none", "Tracked VR/XR hand controller pose & inputs."},
        {"XRAnchor3D", "Node3D", "XR", "", "none", "World-locked AR/MR spatial anchor."},

        // ====================================================================
        // 2D NODES — 2D Workspace (2D Canvas, Physics2D, Nav2D, Anim2D, Audio2D)
        // ====================================================================
        {"Node2D", "Node", "2D", "", "none", "Most basic 2D node: a transform in the XY plane."},
        {"Marker2D", "Node2D", "2D", "", "none", "Editor position/transform reference marker in 2D."},
        {"SpawnPoint2D", "Node2D", "2D", "", "none", "2D entity/player spawn locator."},
        {"Checkpoint2D", "Node2D", "2D", "", "none", "2D stage checkpoint anchor."},
        {"YSort2D", "Node2D", "2D", "", "none", "Depth-sorts child 2D nodes by Y position."},
        {"CanvasGroup", "Node2D", "2D", "", "none", "Batches child 2D draws into a single blended surface."},
        {"BackBufferCopy", "Node2D", "2D", "", "none", "Copies backbuffer region for 2D refraction/screen shaders."},
        {"RemoteTransform2D", "Node2D", "2D", "", "none", "Pushes its 2D transform to another target Node2D."},
        {"VisibleOnScreenNotifier2D", "Node2D", "2D", "", "none", "Emits signals when entering or leaving 2D camera view."},
        {"VisibleOnScreenEnabler2D", "VisibleOnScreenNotifier2D", "2D", "", "none", "Automatically pauses off-screen 2D subtrees."},
        {"Sprite2D", "Node2D", "2D", "quad", "none", "Coloured 2D shape/sprite in the XY plane (SpriteRenderer2D.h)."},
        {"AnimatedSprite2D", "Node2D", "2D", "quad", "none", "Frame-based animated 2D sprite (SpriteAnimation.h)."},
        {"SpriteMask2D", "Node2D", "2D", "quad", "none", "Stencil clipping mask for sibling 2D sprites."},
        {"NinePatchRect2D", "Node2D", "2D", "quad", "none", "9-slice stretchable 2D world sprite."},
        {"Polygon2D", "Node2D", "2D", "", "none", "Arbitrary filled 2D polygon shape."},
        {"Line2D", "Node2D", "2D", "", "none", "Polyline stroke ribbon through 2D points."},
        {"Trail2D", "Line2D", "2D", "", "none", "Dynamic motion-trail ribbon behind moving 2D nodes."},
        {"Text2D", "Node2D", "2D", "", "none", "Crisp world-space 2D text label."},
        {"MeshInstance2D", "Node2D", "2D", "quad", "none", "Draws a 2D mesh/polygon geometry."},
        {"MultiMeshInstance2D", "Node2D", "2D", "quad", "none", "GPU-instanced 2D sprite/mesh batch."},
        {"TileMap2D", "Node2D", "2D", "", "none", "Grid-based 2D tilemap layer (rendering/Tilemap.h)."},
        {"TileMapLayer", "TileMap2D", "2D", "", "none", "Single sortable tile layer inside a 2D world."},
        {"ParallaxBackground", "Node2D", "2D", "", "none", "Scrolling parallax layer root in 2D."},
        {"ParallaxLayer", "Node2D", "2D", "", "none", "Single depth layer under ParallaxBackground."},
        {"Parallax2D", "Node2D", "2D", "", "none", "Modern standalone scrolling parallax node."},
        {"FogLayer2D", "Node2D", "2D", "", "none", "Atmospheric 2D mist/fog overlay band."},
        {"LightBeam2D", "Node2D", "2D", "", "none", "Volumetric additive 2D god-ray shaft."},
        // ---- Physics 2D ----
        {"StaticBody2D", "Node2D", "Physics", "", "none", "Immovable 2D physics body (Physics2D.h)."},
        {"OneWayPlatform2D", "StaticBody2D", "Physics", "", "none", "Jump-through one-way 2D platform."},
        {"RigidBody2D", "Node2D", "Physics", "", "none", "Dynamic 2D rigid body (Physics2D.h)."},
        {"CharacterBody2D", "Node2D", "Physics", "", "none", "Kinematic 2D character body (Physics2D.h)."},
        {"AnimatableBody2D", "Node2D", "Physics", "", "none", "Moving kinematic 2D platform body."},
        {"SpringPlatform2D", "Node2D", "Physics", "", "none", "Bounce pad triggering impulse on contact."},
        {"Area2D", "Node2D", "Physics", "", "none", "2D trigger region emitting body/area signals (physics/Area2D.h)."},
        {"TriggerArea2D", "Area2D", "Physics", "", "none", "Reusable 2D event trigger zone."},
        {"CollisionShape2D", "Node2D", "Physics", "", "none", "2D collision shape attached as a child of a 2D body."},
        {"Joint2D", "Node2D", "Physics", "", "none", "2D physics constraint joint (Physics2D.h)."},
        {"PinJoint2D", "Joint2D", "Physics", "", "none", "Pivot pin hinge joint for 2D bodies."},
        {"DampedSpringJoint2D", "Joint2D", "Physics", "", "none", "Spring-damper distance joint in 2D."},
        {"GrooveJoint2D", "Joint2D", "Physics", "", "none", "Sliding groove track joint in 2D."},
        {"RayCast2D", "Node2D", "Physics", "", "none", "2D line raycast query sensor."},
        {"ShapeCast2D", "Node2D", "Physics", "", "none", "2D swept shape cast query sensor."},
        // ---- Camera, Light, Audio, Particles, Paths, Nav & Rig 2D ----
        {"Camera2D", "Node2D", "2D", "", "none", "2D viewport camera in the XY plane (rendering/Camera2D.h)."},
        {"ScreenShake2D", "Node2D", "2D", "", "none", "2D trauma-based screen shake controller."},
        {"PointLight2D", "Node2D", "2D", "", "none", "2D radial light source (rendering/Light2D.h)."},
        {"DirectionalLight2D", "Node2D", "2D", "", "none", "2D parallel directional light (rendering/Light2D.h)."},
        {"LightOccluder2D", "Node2D", "2D", "", "none", "2D shadow occluder polygon (rendering/Light2D.h)."},
        {"Skeleton2D", "Node2D", "Anim", "", "none", "2D bone hierarchy for cutout rigs (animation/Skeleton2D.h)."},
        {"Bone2D", "Node2D", "Anim", "", "none", "Single bone node inside Skeleton2D."},
        {"CPUParticles2D", "Node2D", "2D", "", "none", "2D particle emitter (rendering/ParticleSystem.h)."},
        {"AudioStreamPlayer2D", "Node2D", "Audio", "", "none", "Positional 2D audio source with distance pan/falloff."},
        {"AudioListener2D", "Node2D", "Audio", "", "none", "Positional 2D audio listener."},
        {"Path2D", "Node2D", "2D", "", "none", "2D Bezier/Catmull-Rom spline path."},
        {"PathFollow2D", "Node2D", "2D", "", "none", "Moves along a parent Path2D spline."},
        {"NavigationRegion2D", "Node2D", "World", "", "none", "Walkable 2D navigation polygon region."},
        {"NavigationAgent2D", "Node2D", "World", "", "none", "2D pathfinding & steering agent (NavMeshAgent.h)."},
        {"NavigationObstacle2D", "Node2D", "World", "", "none", "Dynamic 2D avoidance obstacle."},
        {"NavigationLink2D", "Node2D", "World", "", "none", "Connects disjoint 2D navigation polygons."},
        {"TouchScreenButton", "Node2D", "2D", "", "none", "Mobile touch-screen virtual button."},
        {"TouchJoystick2D", "Node2D", "2D", "", "none", "Mobile virtual analog thumbstick."},

        // ====================================================================
        // UI / CONTROL NODES — Used inside the 2D Workspace (UICanvas/UIControls)
        // ====================================================================
        {"Control", "Node", "UI", "", "none", "Base class for interactive UI widgets (ui/UIControls.h)."},
        {"CanvasLayer", "Node", "UI", "", "none", "Screen-space HUD/UI canvas layer (ui/UICanvas.h)."},
        {"CanvasModulate", "Node", "UI", "", "none", "Global 2D canvas tint modulator (rendering/Light2D.h)."},
        {"Panel", "Control", "UI", "", "none", "Styled background panel widget (UIPanel)."},
        {"PanelContainer", "Control", "UI", "", "none", "Container that wraps children in a styled Panel."},
        {"MarginContainer", "Control", "UI", "", "none", "Container adding outer margin padding."},
        {"CenterContainer", "Control", "UI", "", "none", "Container centering its child widget."},
        {"AspectRatioContainer", "Control", "UI", "", "none", "Preserves child width-to-height aspect ratio."},
        {"HBoxContainer", "Control", "UI", "", "none", "Arranges child widgets horizontally."},
        {"VBoxContainer", "Control", "UI", "", "none", "Arranges child widgets vertically."},
        {"GridContainer", "Control", "UI", "", "none", "Arranges child widgets in a grid."},
        {"HFlowContainer", "Control", "UI", "", "none", "Wraps child widgets horizontally across rows."},
        {"VFlowContainer", "Control", "UI", "", "none", "Wraps child widgets vertically across columns."},
        {"ScrollContainer", "Control", "UI", "", "none", "Scrollable viewport for child UI widgets."},
        {"TabContainer", "Control", "UI", "", "none", "Multi-tabbed UI container widget."},
        {"SplitContainer", "Control", "UI", "", "none", "Resizable split pane UI container."},
        {"HSplitContainer", "SplitContainer", "UI", "", "none", "Horizontal resizable split pane."},
        {"VSplitContainer", "SplitContainer", "UI", "", "none", "Vertical resizable split pane."},
        {"FoldableContainer", "Control", "UI", "", "none", "Collapsible accordion UI container."},
        {"SubViewportContainer", "Control", "UI", "", "none", "Displays a nested SubViewport inside UI."},
        {"ColorRect", "Control", "UI", "", "none", "Solid colored rectangular UI element."},
        {"ReferenceRect", "Control", "UI", "", "none", "Editor layout border reference rectangle."},
        {"NinePatchRect", "Control", "UI", "", "none", "9-slice stretchable UI frame texture."},
        {"TextureRect", "Control", "UI", "", "none", "Displays a 2D texture/image inside UI."},
        {"Label", "Control", "UI", "", "none", "Single/multi-line text display widget (UILabel)."},
        {"RichTextLabel", "Control", "UI", "", "none", "Formatted rich-text display widget."},
        {"FloatingTextUI", "Label", "UI", "", "none", "Animated damage/score popup text."},
        {"Button", "Control", "UI", "", "none", "Clickable push button emitting pressed() (UIButton)."},
        {"TextureButton", "Button", "UI", "", "none", "Image-backed push button widget."},
        {"LinkButton", "Button", "UI", "", "none", "Hyperlink-styled button widget."},
        {"MenuButton", "Button", "UI", "", "none", "Button that opens a popup menu."},
        {"ColorPickerButton", "Button", "UI", "", "none", "Opens a color picker popup on click."},
        {"CheckBox", "Control", "UI", "", "none", "Toggle checkbox emitting toggled() (UICheckbox)."},
        {"RadioButton", "CheckBox", "UI", "", "none", "Mutually exclusive option selector button."},
        {"ToggleSwitch", "CheckBox", "UI", "", "none", "Mobile-friendly sliding on/off toggle."},
        {"OptionButton", "Control", "UI", "", "none", "Dropdown selector emitting item_selected() (UIDropdown)."},
        {"HSlider", "Control", "UI", "", "none", "Horizontal value slider emitting value_changed() (UISlider)."},
        {"VSlider", "Control", "UI", "", "none", "Vertical value slider widget."},
        {"SpinBox", "Control", "UI", "", "none", "Numeric stepper input box widget."},
        {"LineEdit", "Control", "UI", "", "none", "Single-line text input (UITextInput)."},
        {"TextEdit", "Control", "UI", "", "none", "Multi-line editable text box widget."},
        {"CodeEdit", "TextEdit", "UI", "", "none", "Code editor widget with line numbers & breakpoints."},
        {"HScrollBar", "Control", "UI", "", "none", "Horizontal scrollbar emitting value_changed() (UIScrollbar)."},
        {"VScrollBar", "Control", "UI", "", "none", "Vertical scrollbar widget."},
        {"ProgressBar", "Control", "UI", "", "none", "Horizontal progress/health bar widget."},
        {"HealthBarUI", "ProgressBar", "UI", "", "none", "HUD health/stamina bar with smooth lag fill."},
        {"ItemList", "Control", "UI", "", "none", "Selectable vertical list of items."},
        {"Tree", "Control", "UI", "", "none", "Hierarchical expandable tree view widget."},
        {"GraphEdit", "Control", "UI", "", "none", "Node-graph canvas for visual scripting & shaders."},
        {"GraphNode", "Control", "UI", "", "none", "Connectable node card inside GraphEdit."},
        {"MinimapControl", "Control", "UI", "", "none", "Top-down HUD radar/minimap widget."},
        {"CrosshairUI", "Control", "UI", "", "none", "Dynamic expanding shooter reticle widget."},
        {"VirtualJoystickUI", "Control", "UI", "", "none", "Screen-space mobile virtual thumbstick."},
        {"HSeparator", "Control", "UI", "", "none", "Horizontal visual divider rule."},
        {"VSeparator", "Control", "UI", "", "none", "Vertical visual divider rule."},
        {"TooltipPanel", "Panel", "UI", "", "none", "Floating hover tooltip popup panel."},
        {"Popup", "Control", "UI", "", "none", "Base floating modal/non-modal popup."},
        {"PopupPanel", "Popup", "UI", "", "none", "Styled popup container panel."},
        {"PopupMenu", "Popup", "UI", "", "none", "Selectable context/dropdown popup menu."},
        {"Window", "Control", "UI", "", "none", "Floating in-game UI dialog/window."},
        {"AcceptDialog", "Window", "UI", "", "none", "OK alert dialog window."},
        {"ConfirmationDialog", "AcceptDialog", "UI", "", "none", "OK / Cancel confirmation dialog window."},
        {"FileDialog", "ConfirmationDialog", "UI", "", "none", "Open/Save file browser dialog window."},
        // ====================================================================
        // EXTENDED GODOT 4.x + FM ENGINE COMPLETE NODE CATALOG
        // ====================================================================
        // ---- Core, Resource, Viewport, Net, Multiplayer & Audio Effects ----
        {"CanvasItem", "Node", "Other", "", "none", "Abstract base class for 2D & UI drawable canvas items (Godot)."},
        {"Viewport", "Node", "Other", "", "none", "Base render viewport managing world, camera & input routing."},
        {"SceneTreeTimer", "Node", "Other", "", "none", "One-shot scene tree delay timer emitting timeout()."},
        {"HTTPClient", "Node", "Net", "", "none", "Low-level HTTP/HTTPS client connection node."},
        {"TCPServer", "Node", "Net", "", "none", "TCP socket listener accepting client connections."},
        {"UDPServer", "Node", "Net", "", "none", "UDP datagram listener and peer router."},
        {"PacketPeer", "Node", "Net", "", "none", "Abstract reliable/unreliable packet transport peer."},
        {"ENetMultiplayerPeer", "PacketPeer", "Net", "", "none", "ENet UDP multiplayer transport peer."},
        {"WebRTCMultiplayerPeer", "PacketPeer", "Net", "", "none", "WebRTC peer-to-peer multiplayer transport."},
        {"WebSocketMultiplayerPeer", "PacketPeer", "Net", "", "none", "WebSocket multiplayer transport peer."},
        {"MultiplayerAPI", "Node", "Net", "", "none", "High-level RPC & multiplayer session coordinator."},
        {"AudioEffectNode", "Node", "Audio", "", "none", "Base audio bus DSP effect node."},
        {"AudioEffectAmplify", "AudioEffectNode", "Audio", "", "none", "Linear volume gain/attenuation audio effect."},
        {"AudioEffectBandLimitFilter", "AudioEffectNode", "Audio", "", "none", "Band-limit resonance filter DSP effect."},
        {"AudioEffectBandPassFilter", "AudioEffectNode", "Audio", "", "none", "Band-pass frequency filter DSP effect."},
        {"AudioEffectCapture", "AudioEffectNode", "Audio", "", "none", "Captures live audio buffer samples for analysis."},
        {"AudioEffectChorus", "AudioEffectNode", "Audio", "", "none", "Stereo chorus modulation DSP effect."},
        {"AudioEffectDistortion", "AudioEffectNode", "Audio", "", "none", "Overdrive, clip & waveshaper distortion effect."},
        {"AudioEffectFilter", "AudioEffectNode", "Audio", "", "none", "Generic biquad frequency filter DSP effect."},
        {"AudioEffectHardLimiter", "AudioEffectNode", "Audio", "", "none", "Brickwall peak hard limiter DSP effect."},
        {"AudioEffectHighPassFilter", "AudioEffectNode", "Audio", "", "none", "High-pass cutoff frequency filter DSP effect."},
        {"AudioEffectHighShelfFilter", "AudioEffectNode", "Audio", "", "none", "High-shelf treble EQ filter DSP effect."},
        {"AudioEffectLimiter", "AudioEffectNode", "Audio", "", "none", "Soft-knee dynamic audio limiter DSP effect."},
        {"AudioEffectLowPassFilter", "AudioEffectNode", "Audio", "", "none", "Low-pass cutoff frequency filter DSP effect."},
        {"AudioEffectLowShelfFilter", "AudioEffectNode", "Audio", "", "none", "Low-shelf bass EQ filter DSP effect."},
        {"AudioEffectNotchFilter", "AudioEffectNode", "Audio", "", "none", "Narrow band-reject notch filter DSP effect."},
        {"AudioEffectPanner", "AudioEffectNode", "Audio", "", "none", "Stereo left/right panner DSP effect."},
        {"AudioEffectPhaser", "AudioEffectNode", "Audio", "", "none", "Multi-stage phase shifter DSP effect."},
        {"AudioEffectPitchShift", "AudioEffectNode", "Audio", "", "none", "Realtime pitch-shifting DSP effect."},
        {"AudioEffectRecord", "AudioEffectNode", "Audio", "", "none", "Records audio bus output into a playable clip."},
        {"AudioEffectStereoEnhance", "AudioEffectNode", "Audio", "", "none", "Stereo width & mid/side enhancer DSP effect."},
        {"AudioListener", "Node", "Audio", "", "none", "Generic non-spatial audio listener sink."},
        {"ShaderMaterialNode", "Node", "Other", "", "none", "Custom shader material parameter controller."},
        {"VisualShaderNode", "ShaderMaterialNode", "Other", "", "none", "Node-graph visual shader controller."},
        {"ResourceNode", "Node", "Other", "", "none", "Generic scene-attached Resource container node."},
        {"PackedSceneNode", "ResourceNode", "Other", "", "none", "Reusable packed scene prefab reference node."},
        {"MeshLibraryNode", "ResourceNode", "Other", "", "none", "Indexed 3D mesh collection for GridMap."},
        {"TileSetNode", "ResourceNode", "Other", "", "none", "Tile definitions, collisions & terrains for TileMap."},
        {"MaterialLibraryNode", "ResourceNode", "Other", "", "none", "Shared PBR material palette library."},
        {"CameraAttributesNode", "ResourceNode", "World", "", "none", "Exposure, DoF & auto-exposure camera attributes."},
        {"EnvironmentNode", "ResourceNode", "World", "", "none", "Sky, tonemap, SSR, SSAO & glow settings resource."},
        {"FogMaterialNode", "ResourceNode", "World", "", "none", "Density, albedo & emission material for FogVolume."},
        {"VoxelGIData", "ResourceNode", "World", "", "none", "Baked voxel GI octree lighting data resource."},
        {"LightmapGIData", "ResourceNode", "World", "", "none", "Baked lightmap atlas texture & probe data."},
        {"Occluder3D", "ResourceNode", "World", "", "none", "Geometry data resource for OccluderInstance3D."},
        {"PerformanceMonitor", "Node", "Other", "", "none", "FPS, draw calls, memory & frame-time telemetry node."},
        {"ConsoleNode", "Node", "Other", "", "none", "In-game developer command console node."},
        {"EditorPluginNode", "Node", "Other", "", "none", "Custom editor extension plugin entry node."},
        {"FileAccessNode", "Node", "Other", "", "none", "Async local/virtual filesystem read-write helper."},
        {"ConfigFileNode", "Node", "Other", "", "none", "INI/CFG key-value configuration persistence node."},
        {"JSONStoreNode", "Node", "Other", "", "none", "Typed JSON document load/save helper node."},
        {"WorkerThreadPoolNode", "Node", "Other", "", "none", "Background worker task dispatcher node."},
        {"MutexNode", "Node", "Other", "", "none", "Thread synchronization guard helper node."},
        {"CryptoNode", "Node", "Other", "", "none", "Hashing, UUID & symmetric token utility node."},
        {"ExpressionNode", "Node", "Other", "", "none", "Evaluates dynamic math/logic expressions at runtime."},
        {"UndoRedoNode", "Node", "Other", "", "none", "Command history undo/redo stack manager node."},
        {"AnalyticsNode", "Node", "Other", "", "none", "Custom gameplay telemetry & funnel event logger."},
        {"CrashReporterNode", "Node", "Other", "", "none", "Structured error & stack-trace reporting hook."},
        {"ModLoaderNode", "Node", "Other", "", "none", "Plugin/mod package discovery & loader node."},
        {"DialogueChoiceNode", "DialogueNode", "Gameplay", "", "none", "Interactive branching dialogue choice item."},
        {"LootDropNode", "Node", "Gameplay", "", "none", "Runtime world loot pickup spawner controller."},
        {"DamageDealerNode", "Node", "Gameplay", "", "none", "Hitbox damage payload & elemental tag config."},
        {"HurtboxNode", "Node", "Gameplay", "", "none", "Damage receiver & invulnerability-frame handler."},
        {"CooldownNode", "Timer", "Gameplay", "", "none", "Ability/skill cooldown tracker emitting ready()."},
        {"ComboTrackerNode", "Node", "Gameplay", "", "none", "Input combo window & multiplier tracker."},
        {"ScoreManagerNode", "Node", "Gameplay", "", "none", "Score, combo bonus, high-score & multiplier node."},
        {"RoundManagerNode", "GameStateNode", "Gameplay", "", "none", "Turn/round timer & phase transition manager."},
        {"SpawnDirectorNode", "SpawnerNode", "Gameplay", "", "none", "Adaptive intensity-based AI/enemy director."},
        {"UtilityAINode", "Node", "AI", "", "none", "Score-based utility AI decision selector."},
        {"GOAPAgentNode", "Node", "AI", "", "none", "Goal-Oriented Action Planning AI controller."},
        {"SteeringControllerNode", "Node", "AI", "", "none", "Seek, flee, wander, flock & avoid steering hub."},
        {"CrowdManagerNode", "Node", "AI", "", "none", "High-count boid/crowd simulation manager."},

        // ---- 3D Extended Godot 4.x Nodes (Spatial, Visual, Light, CSG, Physics, Skeleton, Particles, XR) ----
        {"VisualInstance3D", "Node3D", "3D", "", "none", "Base class for visible 3D renderable instances."},
        {"GeometryInstance3D", "VisualInstance3D", "3D", "", "none", "Base class for 3D geometry with materials & shadows."},
        {"CSGShape3D", "GeometryInstance3D", "3D", "", "none", "Base class for constructive solid geometry nodes."},
        {"CSGPrimitive3D", "CSGShape3D", "3D", "box", "none", "Base primitive shape node for CSG boolean modeling."},
        {"Light3D", "VisualInstance3D", "3D", "", "none", "Base class for all 3D light emitters."},
        {"OmniLight3D", "Light3D", "3D", "", "none", "Godot omnidirectional point light emitter."},
        {"ReflectionProbe3D", "VisualInstance3D", "3D", "", "none", "3D cubemap reflection & specular probe."},
        {"DecalProjector3D", "VisualInstance3D", "3D", "quad", "none", "Box-projected PBR texture decal in 3D."},
        {"CPUParticles3D", "GeometryInstance3D", "3D", "", "none", "CPU-simulated 3D particle emitter."},
        {"SoftBodyMesh3D", "MeshInstance3D", "3D", "sphere", "none", "Mesh-backed deformable soft-body simulation node."},
        {"ImporterMeshInstance3D", "Node3D", "3D", "box", "none", "Staging mesh instance produced by asset importers."},
        {"RootMotionView", "Node3D", "3D", "", "none", "Editor helper visualizing animation root motion."},
        {"LightmapperNode", "Node3D", "3D", "", "none", "Scene lightmap baking coordinator node."},
        {"AudioStreamPolyphonic3D", "AudioStreamPlayer3D", "Audio", "", "none", "Multi-voice polyphonic spatial 3D audio player."},
        {"AudioStreamInteractive3D", "AudioStreamPlayer3D", "Audio", "", "none", "Adaptive transition-based 3D audio player."},
        {"CollisionObject3D", "Node3D", "Physics", "", "none", "Abstract base for 3D collidable physics objects."},
        {"PhysicsBody3D", "CollisionObject3D", "Physics", "", "none", "Abstract base for 3D physics bodies."},
        {"CollisionPolygon3D", "Node3D", "Physics", "", "none", "Extruded 2D polygon collider shape in 3D."},
        {"WorldBoundaryShape3D", "CollisionShape3D", "Physics", "", "none", "Infinite half-space ground plane collider in 3D."},
        {"SeparationRayShape3D", "CollisionShape3D", "Physics", "", "none", "Spring-like ray separation collider for characters."},
        {"ConvexPolygonShape3D", "CollisionShape3D", "Physics", "", "none", "Convex hull 3D collision shape."},
        {"ConcavePolygonShape3D", "CollisionShape3D", "Physics", "", "none", "Static triangle-mesh 3D collision shape."},
        {"HeightMapShape3D", "CollisionShape3D", "Physics", "", "none", "Terrain heightfield 3D collision shape."},
        {"VehicleWheelMesh3D", "VehicleWheel3D", "Physics", "cylinder", "none", "Visual wheel mesh paired with VehicleWheel3D."},
        {"PhysicalBone3D", "PhysicsBody3D", "Physics", "", "none", "Single simulated bone collider inside a ragdoll."},
        {"PhysicalBoneSimulator3D", "Node3D", "Physics", "", "none", "Drives physical ragdoll bone simulation for Skeleton3D."},
        {"Generic6DOFJoint3D", "Joint3D", "Physics", "", "none", "Godot generic 6-DOF angular/linear constraint joint."},
        {"SkeletonModifier3D", "Node3D", "Anim", "", "none", "Base node modifying Skeleton3D bone poses per frame."},
        {"SkeletonIK3D", "SkeletonModifier3D", "Anim", "", "none", "Godot legacy FABRIK 3D skeleton IK solver."},
        {"LookAtModifier3D", "SkeletonModifier3D", "Anim", "", "none", "Orients a skeleton bone toward a 3D target node."},
        {"RetargetModifier3D", "SkeletonModifier3D", "Anim", "", "none", "Transfers animation poses between skeleton profiles."},
        {"SpringBoneSimulator3D", "SkeletonModifier3D", "Anim", "", "none", "Secondary physics motion for hair, capes & tails."},
        {"AimModifier3D", "SkeletonModifier3D", "Anim", "", "none", "Constraints bone aiming along a target axis."},
        {"ConvertTransformModifier3D", "SkeletonModifier3D", "Anim", "", "none", "Maps position/rotation/scale between bones."},
        {"CopyTransformModifier3D", "SkeletonModifier3D", "Anim", "", "none", "Copies transform components from a source bone."},
        {"GPUParticlesCollision3D", "VisualInstance3D", "3D", "", "none", "Base class for GPU particle collision volumes."},
        {"GPUParticlesCollisionHeightField3D", "GPUParticlesCollision3D", "3D", "", "none", "Realtime heightfield collider for GPU particles."},
        {"GPUParticlesCollisionSDF3D", "GPUParticlesCollision3D", "3D", "", "none", "Signed-distance-field mesh collider for GPU particles."},
        {"GPUParticlesAttractorVectorField3D", "GPUParticlesAttractor3D", "3D", "", "none", "3D vector-field force volume for GPU particles."},
        {"OpenXRHand", "Node3D", "XR", "", "none", "OpenXR tracked hand skeleton pose node."},
        {"OpenXRFaceTracker", "Node3D", "XR", "", "none", "OpenXR facial blendshape tracking node."},
        {"OpenXRVisibilityMask", "Node3D", "XR", "", "none", "OpenXR headset lens occlusion stencil mask."},
        {"XRHandModifier3D", "SkeletonModifier3D", "XR", "", "none", "Drives Skeleton3D fingers from XR hand tracking."},
        {"XRFaceModifier3D", "Node3D", "XR", "", "none", "Drives mesh blendshapes from XR facial tracking."},
        {"XRBodyModifier3D", "SkeletonModifier3D", "XR", "", "none", "Drives full-body Skeleton3D from XR trackers."},
        {"XRNode3D", "Node3D", "XR", "", "none", "Base tracked XR pose node."},
        {"CubeMesh3D", "MeshInstance3D", "3D", "box", "none", "Primitive 3D cube mesh node."},
        {"SphereMesh3D", "MeshInstance3D", "3D", "sphere", "none", "Primitive 3D sphere mesh node."},
        {"QuadSphereMesh3D", "MeshInstance3D", "3D", "quadsphere", "none", "Evenly tessellated 3D quad sphere mesh node."},
        {"CylinderMesh3D", "MeshInstance3D", "3D", "cylinder", "none", "Primitive 3D cylinder mesh node."},
        {"ConeMesh3D", "MeshInstance3D", "3D", "cone", "none", "Primitive 3D cone mesh node."},
        {"PyramidMesh3D", "MeshInstance3D", "3D", "pyramid", "none", "Primitive 3D pyramid mesh node."},
        {"CapsuleMesh3D", "MeshInstance3D", "3D", "capsule", "none", "Primitive 3D capsule mesh node."},
        {"PlaneMesh3D", "MeshInstance3D", "3D", "plane", "none", "Primitive 3D plane mesh node."},
        {"TorusMesh3D", "MeshInstance3D", "3D", "torus", "none", "Primitive 3D torus ring mesh node."},
        {"PrismMesh3D", "MeshInstance3D", "3D", "pyramid", "none", "Triangular 3D prism mesh node."},
        {"TubeTrailMesh3D", "MeshInstance3D", "3D", "cylinder", "none", "Cylindrical ribbon mesh for 3D particle trails."},
        {"TextMesh3D", "MeshInstance3D", "3D", "quad", "none", "Extruded 3D geometric text mesh."},

        // ---- 2D Extended Godot 4.x Nodes (Physics2D, Shapes2D, Particles, Light2D, Skeleton2D, Tiles) ----
        {"CollisionObject2D", "Node2D", "Physics", "", "none", "Abstract base for 2D collidable physics objects."},
        {"PhysicsBody2D", "CollisionObject2D", "Physics", "", "none", "Abstract base for 2D physics bodies."},
        {"CollisionPolygon2D", "Node2D", "Physics", "", "none", "Custom polygon 2D collision shape."},
        {"WorldBoundaryShape2D", "CollisionShape2D", "Physics", "", "none", "Infinite 2D ground line collider shape."},
        {"SegmentShape2D", "CollisionShape2D", "Physics", "", "none", "Single line segment 2D collider shape."},
        {"RectangleShape2D", "CollisionShape2D", "Physics", "", "none", "Axis-aligned rectangle 2D collider shape."},
        {"CircleShape2D", "CollisionShape2D", "Physics", "", "none", "Circular radius 2D collider shape."},
        {"CapsuleShape2D", "CollisionShape2D", "Physics", "", "none", "Rounded capsule 2D collider shape."},
        {"PolygonCollider2D", "CollisionShape2D", "Physics", "", "none", "Convex polygon 2D collider shape."},
        {"Light2D", "Node2D", "2D", "", "none", "Abstract base class for 2D light emitters."},
        {"GPUParticles2D", "Node2D", "2D", "", "none", "GPU-accelerated 2D particle emitter."},
        {"AudioStreamPolyphonic2D", "AudioStreamPlayer2D", "Audio", "", "none", "Multi-voice polyphonic positional 2D audio."},
        {"RemoteTransformGroup2D", "RemoteTransform2D", "2D", "", "none", "Syncs transform to multiple target Node2D nodes."},
        {"AnimatedTexture2D", "Sprite2D", "2D", "quad", "none", "2D sprite driven by an animated frame texture."},
        {"PolygonPathFinder2D", "Node2D", "World", "", "none", "2D polygon-based A* waypoint pathfinder."},
        {"VisibilityEnabler2D", "VisibleOnScreenEnabler2D", "2D", "", "none", "Alias for screen-based 2D script/physics culling."},
        {"ScreenNotifier2D", "VisibleOnScreenNotifier2D", "2D", "", "none", "Lightweight 2D camera-bounds notifier."},
        {"PhysicalBone2D", "PhysicsBody2D", "Physics", "", "none", "Physics-driven 2D ragdoll bone."},
        {"SkeletonModification2D", "Node2D", "Anim", "", "none", "Base modifier operating on Skeleton2D bones."},
        {"LookAt2D", "Node2D", "2D", "", "none", "Continuously rotates a 2D node to face a target."},
        {"NinePatchSprite2D", "NinePatchRect2D", "2D", "quad", "none", "9-slice stretchable 2D sprite for panels/bars."},
        {"ColorRect2D", "Node2D", "2D", "quad", "none", "World-space solid colored 2D rectangle."},
        {"GradientRect2D", "Node2D", "2D", "quad", "none", "World-space linear/radial gradient 2D quad."},
        {"CanvasTextureNode", "Node2D", "2D", "quad", "none", "Normal- and specular-mapped 2D sprite texture."},
        {"TileMapPattern2D", "TileMap2D", "2D", "", "none", "Reusable stamped 2D tile pattern chunk."},
        {"ShadowCaster2D", "LightOccluder2D", "2D", "", "none", "Casts real-time soft 2D shadows from lights."},
        {"Water2D", "Node2D", "2D", "quad", "none", "Animated reflective 2D water surface band."},
        {"Foliage2D", "Sprite2D", "2D", "quad", "none", "Wind-swaying 2D grass/bush/tree sprite."},
        {"PlatformMover2D", "AnimatableBody2D", "Physics", "", "none", "Spline/waypoint moving 2D game platform."},
        {"Rope2D", "Line2D", "2D", "", "none", "Simulated Verlet chain rope in 2D."},
        {"Rectangle2D", "Sprite2D", "2D", "quad", "none", "Built-in 2D rectangle shape node."},
        {"Triangle2D", "Sprite2D", "2D", "triangle", "none", "Built-in 2D triangle shape node."},
        {"Circle2D", "Sprite2D", "2D", "circle", "none", "Built-in 2D circle shape node."},
        {"PolygonShape2D", "Sprite2D", "2D", "polygon", "none", "Built-in 2D hexagon/polygon shape node."},
        {"Star2D", "Sprite2D", "2D", "star", "none", "Built-in 2D star shape node."},
        {"Diamond2D", "Sprite2D", "2D", "diamond", "none", "Built-in 2D diamond shape node."},

        // ---- UI / Control Extended Godot 4.x + Game UI Widgets (2D Workspace) ----
        {"BaseButton", "Control", "UI", "", "none", "Abstract base class for clickable UI button widgets."},
        {"Range", "Control", "UI", "", "none", "Abstract base class for numeric sliders, bars & spinboxes."},
        {"Container", "Control", "UI", "", "none", "Abstract layout container arranging child Control nodes."},
        {"BoxContainer", "Container", "UI", "", "none", "Base horizontal/vertical linear box layout container."},
        {"FlowContainer", "Container", "UI", "", "none", "Base wrapping row/column flow layout container."},
        {"TextureProgressBar", "Range", "UI", "", "none", "Image-backed linear or radial progress gauge."},
        {"ColorPicker", "BoxContainer", "UI", "", "none", "Full HSV/RGB/Hex interactive color picker widget."},
        {"ColorRectUI", "ColorRect", "UI", "", "none", "Solid tinted UI backdrop rectangle."},
        {"VideoStreamPlayer", "Control", "UI", "", "none", "In-UI video clip playback control widget."},
        {"MenuBar", "BoxContainer", "UI", "", "none", "Desktop-style top dropdown menu bar widget."},
        {"CharFXLabel", "RichTextLabel", "UI", "", "none", "Animated wave/shake/typewriter effect text label."},
        {"StatusBar", "BoxContainer", "UI", "", "none", "Bottom status indicator bar widget."},
        {"Toolbar", "BoxContainer", "UI", "", "none", "Action button toolbar strip widget."},
        {"DockContainer", "Container", "UI", "", "none", "Resizable multi-pane dockable layout host."},
        {"BreadcrumbBar", "BoxContainer", "UI", "", "none", "Clickable path navigation breadcrumb bar."},
        {"AvatarWidget", "TextureRect", "UI", "", "none", "Circular user/character portrait avatar badge."},
        {"BadgeWidget", "Label", "UI", "", "none", "Compact notification counter or status badge."},
        {"CardWidget", "PanelContainer", "UI", "", "none", "Elevated content card with header & actions."},
        {"CarouselContainer", "Container", "UI", "", "none", "Horizontal swipeable slide carousel container."},
        {"ModalBackdrop", "ColorRect", "UI", "", "none", "Dimmed click-outside overlay behind modals."},
        {"ToastNotification", "PanelContainer", "UI", "", "none", "Auto-dismissing corner toast alert widget."},
        {"Snackbar", "PanelContainer", "UI", "", "none", "Bottom action confirmation snackbar widget."},
        {"Accordion", "FoldableContainer", "UI", "", "none", "Multi-section collapsible accordion widget."},
        {"DrawerPanel", "PanelContainer", "UI", "", "none", "Slide-out side navigation or inspector drawer."},
        {"SearchBar", "LineEdit", "UI", "", "none", "Filtered search input with clear action."},
        {"TagInput", "BoxContainer", "UI", "", "none", "Editable chip/tag token entry control."},
        {"KeybindButton", "Button", "UI", "", "none", "Click-to-rebind keyboard/gamepad input button."},
        {"SettingsPanel", "PanelContainer", "UI", "", "none", "Structured graphics/audio/controls settings UI."},
        {"Slider2D", "Control", "UI", "", "none", "Two-axis XY pad range slider control."},
        {"CurveEditor", "Control", "UI", "", "none", "Interactive Bezier easing/response curve editor."},
        {"GradientEditor", "Control", "UI", "", "none", "Multi-stop color gradient ramp editor widget."},
        {"TimelineControl", "Control", "UI", "", "none", "Scrubbable keyframe/event timeline UI control."},
        {"AssetBrowserUI", "Control", "UI", "", "none", "Filterable thumbnail project asset browser widget."},
        {"InspectorControl", "Control", "UI", "", "none", "Dynamic property grid editor control."},
        {"SceneTreeControl", "Tree", "UI", "", "none", "Hierarchical scene node tree editor control."},
        {"DialogBoxUI", "PanelContainer", "UI", "", "none", "RPG/story dialogue box with speaker & choices."},
        {"InventoryGridUI", "GridContainer", "UI", "", "none", "Slot-based drag/drop game inventory grid UI."},
        {"QuestTrackerUI", "VBoxContainer", "UI", "", "none", "HUD list displaying active quest objectives."},
        {"ChatBoxUI", "PanelContainer", "UI", "", "none", "Multiplayer chat log & message input panel."},
        {"ScoreboardUI", "PanelContainer", "UI", "", "none", "Match leaderboard & player score table UI."},
        {"LoadingScreenUI", "Control", "UI", "", "none", "Full-screen scene transition progress screen."},
    };
    return types;
}

inline const NodeTypeInfo* findNodeType(const std::string& t) {
    for (const auto& i : nodeTypes())
        if (t == i.type) return &i;
    return nullptr;
}

inline bool nodeTypeIs(const std::string& type, const std::string& base) {
    for (const NodeTypeInfo* i = findNodeType(type); i; i = (*i->base ? findNodeType(i->base) : nullptr))
        if (base == i->type) return true;
    return false;
}

// Editor grouping used by the Create dialog filter (main.js: "3D" / "2D" / "Other"):
// anything under Node3D is 3D; Node2D, Control and the canvas layers are 2D.
inline const char* nodeTypeGroup(const std::string& type) {
    if (nodeTypeIs(type, "Node3D")) return "3D";
    if (nodeTypeIs(type, "Node2D") || nodeTypeIs(type, "Control") ||
        nodeTypeIs(type, "CanvasLayer") || nodeTypeIs(type, "CanvasModulate")) return "2D";
    return "Other";
}

// Built-in signals per class (Godot 4.x + real FM engine/ callback names), inherited down the chain.
inline std::vector<std::string> nodeSignals(const std::string& type) {
    std::vector<std::string> out;
    std::vector<const NodeTypeInfo*> chain;
    for (const NodeTypeInfo* i = findNodeType(type); i; i = (*i->base ? findNodeType(i->base) : nullptr)) chain.push_back(i);
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        std::string t = (*it)->type;
        if (t == "Node") out.insert(out.end(), {"ready", "renamed", "child_entered_tree", "child_exiting_tree", "child_order_changed", "tree_entered", "tree_exiting", "process_frame"});
        else if (t == "Timer") out.push_back("timeout");
        else if (t == "SignalBus") out.push_back("signal_dispatched");
        else if (t == "EventQueueNode") out.insert(out.end(), {"event_queued", "event_processed"});
        else if (t == "ResourcePreloader") out.insert(out.end(), {"resource_loaded", "preload_completed"});
        else if (t == "InputMapNode") out.insert(out.end(), {"action_pressed", "action_released", "mapping_changed"});
        else if (t == "GamepadNode") out.insert(out.end(), {"joy_connected", "joy_disconnected", "button_pressed", "axis_changed"});
        else if (t == "TouchGestureNode") out.insert(out.end(), {"swipe", "pinch", "double_tap", "long_press"});
        else if (t == "ReplayRecorderNode") out.insert(out.end(), {"recording_started", "recording_stopped", "playback_finished"});
        else if (t == "SceneManager") out.insert(out.end(), {"scene_state_changed", "scene_loaded", "scene_unloaded", "stream_completed"});
        else if (t == "SaveGameNode" || t == "CloudSaveNode") out.insert(out.end(), {"save_completed", "load_completed", "save_failed"});
        else if (t == "LocalizationNode") out.push_back("locale_changed");
        else if (t == "HTTPRequest") out.insert(out.end(), {"request_completed", "request_failed", "progress_changed"});
        else if (t == "HTTPClient") out.insert(out.end(), {"connected", "response_received", "request_failed"});
        else if (t == "TCPServer" || t == "UDPServer") out.insert(out.end(), {"client_connected", "packet_received"});
        else if (t == "PacketPeer") out.insert(out.end(), {"packet_received", "connection_changed"});
        else if (t == "MultiplayerAPI") out.insert(out.end(), {"connected_to_server", "connection_failed", "peer_connected", "peer_disconnected", "server_disconnected"});
        else if (t == "WebSocketClient") out.insert(out.end(), {"connected", "disconnected", "message_received", "error_occurred"});
        else if (t == "WebSocketServer") out.insert(out.end(), {"client_connected", "client_disconnected", "message_received"});
        else if (t == "WebRTCPeerNode") out.insert(out.end(), {"peer_ready", "data_received", "connection_failed"});
        else if (t == "MultiplayerSpawner") out.insert(out.end(), {"spawned", "despawned"});
        else if (t == "MultiplayerSynchronizer") out.insert(out.end(), {"synchronized", "delta_synchronized", "state_updated"});
        else if (t == "DedicatedServerNode") out.insert(out.end(), {"peer_connected", "peer_disconnected", "server_started", "server_stopped"});
        else if (t == "LobbyNode") out.insert(out.end(), {"lobby_created", "player_joined", "player_left", "lobby_ready"});
        else if (t == "MatchmakingNode") out.insert(out.end(), {"match_found", "queue_cancelled", "match_failed"});
        else if (t == "VoiceChatNode") out.insert(out.end(), {"speaking_started", "speaking_stopped", "muted_changed"});
        else if (t == "LeaderboardNode") out.insert(out.end(), {"scores_loaded", "score_submitted"});
        else if (t == "AnimationPlayer") out.insert(out.end(), {"animation_started", "animation_finished", "animation_changed", "finished"});
        else if (t == "AnimationTree") out.insert(out.end(), {"state_changed", "transition_started", "transition_finished", "animation_finished"});
        else if (t == "Tween") out.insert(out.end(), {"started", "step_finished", "loop_finished", "finished"});
        else if (t == "CutscenePlayer" || t == "TimelinePlayer" || t == "SequencerNode") out.insert(out.end(), {"started", "stopped", "paused", "resumed", "finished", "track_fired", "time_changed"});
        else if (t == "AnimationEventNode") out.push_back("event_fired");
        else if (t == "MotionMatcher") out.push_back("pose_matched");
        else if (t == "AudioStreamPlayer" || t == "AudioStreamPlayer3D" || t == "AudioStreamPlayer2D") out.insert(out.end(), {"started", "stopped", "paused", "resumed", "finished", "loop_finished", "clip_changed"});
        else if (t == "MusicPlayer") out.insert(out.end(), {"state_changed", "track_started", "track_stopped", "transition_complete"});
        else if (t == "AudioBusNode") out.insert(out.end(), {"volume_changed", "muted_changed"});
        else if (t == "AudioEffectNode") out.insert(out.end(), {"parameter_changed", "bypass_changed"});
        else if (t == "AudioEffectRecord") out.insert(out.end(), {"recording_started", "recording_stopped"});
        else if (t == "AudioEffectCapture") out.push_back("buffer_ready");
        else if (t == "AudioSpectrumAnalyzer") out.push_back("beat_detected");
        else if (t == "VideoPlayer" || t == "VideoStreamPlayer") out.insert(out.end(), {"playback_started", "playback_stopped", "finished"});
        else if (t == "Viewport" || t == "SubViewport" || t == "SubViewport3D") out.insert(out.end(), {"size_changed", "gui_focus_changed"});
        else if (t == "CanvasItem") out.insert(out.end(), {"draw", "visibility_changed", "item_rect_changed", "hidden"});
        else if (t == "SceneTreeTimer") out.push_back("timeout");
        else if (t == "ResourceNode") out.insert(out.end(), {"changed", "setup_local_to_scene_requested"});
        else if (t == "PerformanceMonitor") out.push_back("sample_updated");
        else if (t == "ConsoleNode") out.insert(out.end(), {"command_executed", "output_logged"});
        else if (t == "EditorPluginNode") out.insert(out.end(), {"scene_changed", "selection_changed"});
        else if (t == "FileAccessNode" || t == "ConfigFileNode" || t == "JSONStoreNode") out.insert(out.end(), {"file_loaded", "file_saved", "io_error"});
        else if (t == "WorkerThreadPoolNode") out.insert(out.end(), {"task_completed", "task_failed"});
        else if (t == "ExpressionNode") out.insert(out.end(), {"evaluated", "parse_error"});
        else if (t == "UndoRedoNode") out.insert(out.end(), {"history_changed", "undone", "redone"});
        else if (t == "AnalyticsNode") out.push_back("event_sent");
        else if (t == "CrashReporterNode") out.push_back("report_captured");
        else if (t == "ModLoaderNode") out.insert(out.end(), {"mod_loaded", "mod_unloaded"});
        else if (t == "WorldEnvironment" || t == "WeatherEnvironment" || t == "ProceduralSkyNode" || t == "PostProcessNode" || t == "ShaderGlobalsNode") out.push_back("environment_changed");
        else if (t == "TimeOfDayNode") out.insert(out.end(), {"environment_changed", "dawn_started", "dusk_started", "day_changed"});
        else if (t == "WorldPartition" || t == "ProceduralWorld") out.insert(out.end(), {"cell_loaded", "cell_unloaded", "world_generated"});
        else if (t == "SpawnerNode" || t == "WaveSpawnerNode") out.insert(out.end(), {"entity_spawned", "wave_started", "wave_cleared"});
        else if (t == "PoolManagerNode") out.insert(out.end(), {"pool_expanded", "item_acquired", "item_released"});
        else if (t == "GameStateNode") out.insert(out.end(), {"game_state_changed", "match_started", "match_ended"});
        else if (t == "DialogueNode") out.insert(out.end(), {"dialogue_started", "dialogue_ended", "text_changed", "branch_selected"});
        else if (t == "QuestNode" || t == "ObjectiveNode") out.insert(out.end(), {"quest_started", "quest_completed", "quest_failed", "objective_updated"});
        else if (t == "CombatNode") out.insert(out.end(), {"damage_taken", "health_changed", "combo_changed", "hit_landed", "died"});
        else if (t == "StatusEffectsNode") out.insert(out.end(), {"effect_applied", "effect_removed", "dot_damage", "regen_heal"});
        else if (t == "StatsNode") out.insert(out.end(), {"stat_changed", "modifier_added", "modifier_removed"});
        else if (t == "InventoryNode") out.insert(out.end(), {"item_added", "item_removed", "item_equipped", "inventory_changed"});
        else if (t == "LootTableNode") out.push_back("loot_rolled");
        else if (t == "LootDropNode") out.insert(out.end(), {"picked_up", "expired"});
        else if (t == "DamageDealerNode") out.push_back("damage_dealt");
        else if (t == "HurtboxNode") out.insert(out.end(), {"hit_received", "invulnerability_ended"});
        else if (t == "ComboTrackerNode") out.insert(out.end(), {"combo_step", "combo_broken"});
        else if (t == "ScoreManagerNode") out.insert(out.end(), {"score_changed", "high_score_beaten"});
        else if (t == "CraftingNode") out.insert(out.end(), {"item_crafted", "recipe_unlocked"});
        else if (t == "EconomyNode") out.insert(out.end(), {"balance_changed", "purchase_completed", "purchase_failed"});
        else if (t == "SkillProgressionNode") out.insert(out.end(), {"xp_gained", "level_up", "skill_unlocked"});
        else if (t == "FactionNode") out.push_back("reputation_changed");
        else if (t == "AchievementNode") out.insert(out.end(), {"achievement_unlocked", "progress_updated"});
        else if (t == "ProjectileManagerNode") out.insert(out.end(), {"projectile_fired", "projectile_impact"});
        else if (t == "StateMachineNode") out.insert(out.end(), {"state_entered", "state_exited", "transition_completed"});
        else if (t == "BehaviorTreeNode") out.insert(out.end(), {"tick_completed", "node_succeeded", "node_failed"});
        else if (t == "UtilityAINode" || t == "GOAPAgentNode") out.insert(out.end(), {"plan_changed", "action_selected"});
        else if (t == "SteeringControllerNode" || t == "CrowdManagerNode") out.push_back("steering_updated");
        else if (t == "BlackboardNode") out.push_back("value_changed");
        else if (t == "AIPerceptionNode") out.insert(out.end(), {"target_sensed", "target_lost", "sound_heard"});
        else if (t == "PathfinderNode") out.insert(out.end(), {"path_computed", "path_failed"});
        else if (t == "Node3D" || t == "Node2D") out.insert(out.end(), {"visibility_changed", "transform_changed"});
        else if (t == "VisualInstance3D" || t == "GeometryInstance3D") out.push_back("material_changed");
        else if (t == "CSGShape3D") out.push_back("csg_rebuilt");
        else if (t == "Light3D" || t == "Light2D") out.push_back("light_changed");
        else if (t == "VisibleOnScreenNotifier3D" || t == "VisibleOnScreenNotifier2D") out.insert(out.end(), {"screen_entered", "screen_exited"});
        else if (t == "Checkpoint3D" || t == "Checkpoint2D") out.push_back("checkpoint_reached");
        else if (t == "Portal3D") out.push_back("entity_teleported");
        else if (t == "LODGroup3D") out.push_back("lod_changed");
        else if (t == "GridMap") out.insert(out.end(), {"cell_changed", "map_rebuilt"});
        else if (t == "CollisionObject3D" || t == "CollisionObject2D") out.insert(out.end(), {"input_event", "mouse_entered", "mouse_exited"});
        else if (t == "PhysicsBody3D" || t == "PhysicsBody2D") out.insert(out.end(), {"body_entered", "body_exited"});
        else if (t == "StaticBody3D" || t == "StaticBody2D" || t == "AnimatableBody3D" || t == "AnimatableBody2D" || t == "SoftBody3D" || t == "Cloth3D" || t == "SpringPlatform2D") out.insert(out.end(), {"body_entered", "body_exited", "input_event"});
        else if (t == "RigidBody3D" || t == "RigidBody2D") out.insert(out.end(), {"body_entered", "body_exited", "sleeping_state_changed", "input_event"});
        else if (t == "CharacterBody3D" || t == "CharacterBody2D") out.insert(out.end(), {"body_entered", "body_exited", "grounded_changed", "jumped"});
        else if (t == "VehicleBody3D") out.insert(out.end(), {"body_entered", "body_exited", "wheel_slip_changed"});
        else if (t == "Destructible3D") out.insert(out.end(), {"fractured", "piece_detached", "body_entered"});
        else if (t == "Ragdoll3D") out.insert(out.end(), {"ragdoll_activated", "body_entered"});
        else if (t == "Area3D" || t == "Area2D") out.insert(out.end(), {"body_entered", "body_exited", "area_entered", "area_exited", "mouse_entered", "mouse_exited"});
        else if (t == "Joint3D" || t == "Joint2D") out.push_back("joint_broken");
        else if (t == "RayCast3D" || t == "RayCast2D" || t == "ShapeCast3D" || t == "ShapeCast2D") out.insert(out.end(), {"hit_changed", "target_entered", "target_exited"});
        else if (t == "Camera3D") out.insert(out.end(), {"current_changed", "shake_finished"});
        else if (t == "CameraShake3D" || t == "ScreenShake2D") out.insert(out.end(), {"shake_started", "shake_finished"});
        else if (t == "Camera2D") out.insert(out.end(), {"current_changed", "zoom_changed"});
        else if (t == "DirectionalLight3D" || t == "PointLight3D" || t == "SpotLight3D" || t == "PointLight2D" || t == "DirectionalLight2D") out.push_back("light_changed");
        else if (t == "GPUParticles3D" || t == "CPUParticles3D" || t == "CPUParticles2D" || t == "GPUParticles2D") out.insert(out.end(), {"emission_started", "finished"});
        else if (t == "Terrain3D") out.insert(out.end(), {"chunk_loaded", "height_changed"});
        else if (t == "Path3D" || t == "Path2D") out.push_back("curve_changed");
        else if (t == "PathFollow3D" || t == "PathFollow2D") out.push_back("path_completed");
        else if (t == "NavigationRegion3D" || t == "NavigationRegion2D") out.insert(out.end(), {"navigation_mesh_changed", "bake_finished"});
        else if (t == "NavigationAgent3D" || t == "NavigationAgent2D") out.insert(out.end(), {"target_reached", "path_changed", "navigation_finished", "velocity_computed", "link_reached"});
        else if (t == "NavigationLink3D" || t == "NavigationLink2D") out.push_back("link_traversed");
        else if (t == "Skeleton3D" || t == "Skeleton2D") out.push_back("pose_updated");
        else if (t == "SkeletonModifier3D" || t == "SkeletonModification2D") out.push_back("modification_processed");
        else if (t == "IKSolver3D") out.push_back("target_reached");
        else if (t == "BlendShape3D") out.push_back("weight_changed");
        else if (t == "AudioOcclusion3D") out.push_back("occlusion_changed");
        else if (t == "AudioReverbZone3D") out.insert(out.end(), {"zone_entered", "zone_exited"});
        else if (t == "XROrigin3D") out.insert(out.end(), {"session_started", "session_ended"});
        else if (t == "XRController3D") out.insert(out.end(), {"button_pressed", "button_released", "trigger_changed"});
        else if (t == "XRAnchor3D") out.insert(out.end(), {"anchor_updated", "anchor_lost"});
        else if (t == "OpenXRHand" || t == "OpenXRFaceTracker") out.push_back("tracking_updated");
        else if (t == "Sprite2D" || t == "Sprite3D") out.push_back("texture_changed");
        else if (t == "AnimatedSprite2D" || t == "AnimatedSprite3D") out.insert(out.end(), {"animation_changed", "animation_finished", "frame_changed"});
        else if (t == "TileMap2D") out.insert(out.end(), {"cell_changed", "map_rebuilt"});
        else if (t == "TouchScreenButton") out.insert(out.end(), {"pressed", "released"});
        else if (t == "TouchJoystick2D" || t == "VirtualJoystickUI") out.insert(out.end(), {"axis_changed", "released"});
        else if (t == "CanvasLayer") out.push_back("visibility_changed");
        else if (t == "Control") out.insert(out.end(), {"visibility_changed", "mouse_entered", "mouse_exited", "focus_entered", "focus_exited", "resized", "gui_input", "minimum_size_changed"});
        else if (t == "BaseButton" || t == "Button") out.insert(out.end(), {"pressed", "button_down", "button_up", "toggled"});
        else if (t == "Range") out.insert(out.end(), {"value_changed", "changed"});
        else if (t == "Container") out.push_back("sort_children");
        else if (t == "ColorPicker") out.insert(out.end(), {"color_changed", "preset_added", "preset_removed"});
        else if (t == "CheckBox") out.push_back("toggled");
        else if (t == "HSlider" || t == "VSlider" || t == "Slider2D") out.insert(out.end(), {"value_changed", "drag_started", "drag_ended"});
        else if (t == "HScrollBar" || t == "VScrollBar" || t == "SpinBox" || t == "ProgressBar") out.push_back("value_changed");
        else if (t == "TabContainer") out.insert(out.end(), {"tab_changed", "tab_selected"});
        else if (t == "SplitContainer") out.push_back("dragged");
        else if (t == "FoldableContainer") out.push_back("folding_changed");
        else if (t == "LineEdit") out.insert(out.end(), {"text_changed", "text_submitted"});
        else if (t == "TextEdit") out.insert(out.end(), {"text_changed", "caret_changed"});
        else if (t == "CodeEdit") out.insert(out.end(), {"breakpoint_toggled", "symbol_lookup"});
        else if (t == "Label" || t == "RichTextLabel") out.insert(out.end(), {"text_changed", "meta_clicked"});
        else if (t == "OptionButton") out.insert(out.end(), {"item_selected", "item_focused"});
        else if (t == "ColorPickerButton") out.insert(out.end(), {"color_changed", "popup_closed"});
        else if (t == "ItemList") out.insert(out.end(), {"item_selected", "item_activated"});
        else if (t == "Tree") out.insert(out.end(), {"item_selected", "item_collapsed", "item_activated"});
        else if (t == "GraphEdit") out.insert(out.end(), {"connection_request", "disconnection_request", "node_selected"});
        else if (t == "GraphNode") out.insert(out.end(), {"dragged", "resize_request", "close_request"});
        else if (t == "CarouselContainer") out.push_back("slide_changed");
        else if (t == "ToastNotification" || t == "Snackbar") out.insert(out.end(), {"shown", "dismissed", "action_clicked"});
        else if (t == "KeybindButton") out.push_back("binding_changed");
        else if (t == "CurveEditor" || t == "GradientEditor") out.push_back("curve_changed");
        else if (t == "TimelineControl") out.insert(out.end(), {"scrubbed", "keyframe_selected"});
        else if (t == "DialogBoxUI") out.insert(out.end(), {"choice_selected", "dialogue_finished"});
        else if (t == "InventoryGridUI") out.insert(out.end(), {"slot_clicked", "item_dropped"});
        else if (t == "ChatBoxUI") out.push_back("message_submitted");
        else if (t == "Popup") out.insert(out.end(), {"about_to_popup", "popup_hide"});
        else if (t == "PopupMenu") out.insert(out.end(), {"id_pressed", "index_pressed"});
        else if (t == "Window") out.insert(out.end(), {"close_requested", "size_changed", "about_to_popup"});
        else if (t == "AcceptDialog") out.push_back("confirmed");
        else if (t == "ConfirmationDialog") out.push_back("canceled");
        else if (t == "FileDialog") out.insert(out.end(), {"file_selected", "dir_selected"});
    }
    return out;
}

// ---------------------------------------------------------------------------
// Host component data per node (everything the Scene does not own).
// ---------------------------------------------------------------------------
struct SignalConnection {
    std::string signal;
    std::uint64_t target = 0;   // node uid
    std::string method;
};

// FluidVolume3D settings (engine/rendering/SPHFluid3D.h). The container is
// the node's transform applied to a box of `size` metres.
struct FluidProps {
    int particles = 3000;
    Vec3 size{4.0f, 2.5f, 2.0f};
    float smoothingRadius = 0.2f;
    float targetDensity = 630.0f;
    float pressure = 288.0f;
    float nearPressure = 2.25f;
    float viscosity = 0.001f;
    float gravity = -10.0f;
    float damping = 0.95f;
    int iterations = 3;
    float timeScale = 1.0f;
    float particleScale = 1.0f;  // render radius multiplier
    bool foam = true;
    bool simulate = true;        // run in the editor (not only while playing)

    bool operator==(const FluidProps&) const = default;
    sph::Settings toSettings() const {
        sph::Settings s;
        s.particleCount = particles;
        s.smoothingRadius = smoothingRadius;
        s.targetDensity = targetDensity;
        s.pressureMultiplier = pressure;
        s.nearPressureMultiplier = nearPressure;
        s.viscosityStrength = viscosity;
        s.gravity = gravity;
        s.collisionDamping = damping;
        s.iterationsPerFrame = iterations;
        s.timeScale = timeScale;
        s.foamEnabled = foam;
        return s;
    }
    void write(JsonWriter& w) const {
        w.beginObject().kv("particles", particles);
        w.key("size").vec3(size);
        w.kv("smoothingRadius", smoothingRadius).kv("targetDensity", targetDensity).kv("pressure", pressure)
         .kv("nearPressure", nearPressure).kv("viscosity", viscosity).kv("gravity", gravity).kv("damping", damping)
         .kv("iterations", iterations).kv("timeScale", timeScale).kv("particleScale", particleScale)
         .kv("foam", foam).kv("simulate", simulate);
        w.endObject();
    }
    // Applies one field (key without the "fluid." prefix). Values are clamped.
    bool set(const std::string& key, const JsonValue& v, std::string& err) {
        auto num = [&](double lo, double hi, float& out) {
            if (v.type() != JsonValue::Type::Number || !std::isfinite(v.asNumber())) { err = "fluid." + key + " expects a number"; return false; }
            out = float(std::max(lo, std::min(hi, v.asNumber())));
            return true;
        };
        auto inum = [&](int lo, int hi, int& out) {
            float f = 0.0f;
            if (!num(lo, hi, f)) return false;
            out = int(std::lround(f));
            return true;
        };
        auto flag = [&](bool& out) {
            if (v.type() != JsonValue::Type::Bool) { err = "fluid." + key + " expects true/false"; return false; }
            out = v.asBool();
            return true;
        };
        if (key == "particles") return inum(1, 65536, particles);
        if (key == "size") {
            if (v.type() != JsonValue::Type::Array || v.asArray().size() < 3) { err = "fluid.size expects [x,y,z]"; return false; }
            const auto& a = v.asArray();
            Vec3 n;
            float* c[3] = {&n.x, &n.y, &n.z};
            for (int i = 0; i < 3; ++i) {
                if (a[std::size_t(i)].type() != JsonValue::Type::Number || !std::isfinite(a[std::size_t(i)].asNumber())) { err = "fluid.size expects numbers"; return false; }
                *c[i] = float(std::max(0.1, std::min(500.0, a[std::size_t(i)].asNumber())));
            }
            size = n;
            return true;
        }
        if (key == "smoothingRadius") return num(0.02, 5.0, smoothingRadius);
        if (key == "targetDensity") return num(1.0, 100000.0, targetDensity);
        if (key == "pressure") return num(0.0, 10000.0, pressure);
        if (key == "nearPressure") return num(0.0, 1000.0, nearPressure);
        if (key == "viscosity") return num(0.0, 1.0, viscosity);
        if (key == "gravity") return num(-50.0, 50.0, gravity);
        if (key == "damping") return num(0.0, 1.0, damping);
        if (key == "iterations") return inum(1, 8, iterations);
        if (key == "timeScale") return num(0.0, 4.0, timeScale);
        if (key == "particleScale") return num(0.1, 4.0, particleScale);
        if (key == "foam") return flag(foam);
        if (key == "simulate") return flag(simulate);
        err = "unknown fluid property '" + key + "'";
        return false;
    }
    void read(const JsonValue& o) {
        if (o.type() != JsonValue::Type::Object) return;
        std::string ignored;
        for (const char* k : {"particles", "size", "smoothingRadius", "targetDensity", "pressure", "nearPressure", "viscosity",
                              "gravity", "damping", "iterations", "timeScale", "particleScale", "foam", "simulate"})
            if (const JsonValue* x = o.find(k)) set(k, *x, ignored);
    }
};

// Water3D settings (engine/rendering/OceanFFT.h). Water colour = node color.
struct WaterProps {
    float size = 60.0f;          // metres (square patch centred on the node)
    int grid = 128;              // mesh cells per side
    int fftResolution = 64;      // FFT size per cascade
    float windSpeed = 10.0f;     // m/s
    float windDirection = 20.0f; // degrees
    float fetch = 100.0f;        // km
    float depth = 20.0f;         // m
    float swell = 0.8f;
    float spread = 0.2f;
    float detail = 1.0f;
    float whitecap = 0.85f;
    float foamAmount = 5.0f;
    float choppiness = 1.3f;     // Tessendorf lambda (horizontal displacement scale)
    float timeScale = 1.0f;
    bool simulate = true;

    bool operator==(const WaterProps&) const = default;
    ocean::Settings toSettings() const {
        ocean::Settings s;
        s.resolution = fftResolution;
        s.depth = depth;
        const float tiles[3] = {250.0f, 67.0f, 17.0f}, disp[3] = {1.0f, 0.75f, 0.5f};
        s.cascades.clear();
        for (int i = 0; i < 3; ++i) {
            ocean::CascadeParams c;
            c.tileLength = tiles[i];
            c.displacementScale = disp[i] * choppiness;
            c.windSpeed = windSpeed;
            c.windDirection = windDirection;
            c.fetchLength = fetch;
            c.swell = swell;
            c.spread = spread;
            c.detail = detail;
            c.whitecap = whitecap;
            c.foamAmount = foamAmount;
            s.cascades.push_back(c);
        }
        return s;
    }
    void write(JsonWriter& w) const {
        w.beginObject().kv("size", size).kv("grid", grid).kv("fftResolution", fftResolution).kv("windSpeed", windSpeed)
         .kv("windDirection", windDirection).kv("fetch", fetch).kv("depth", depth).kv("swell", swell).kv("spread", spread)
         .kv("detail", detail).kv("whitecap", whitecap).kv("foamAmount", foamAmount).kv("choppiness", choppiness)
         .kv("timeScale", timeScale).kv("simulate", simulate);
        w.endObject();
    }
    bool set(const std::string& key, const JsonValue& v, std::string& err) {
        auto num = [&](double lo, double hi, float& out) {
            if (v.type() != JsonValue::Type::Number || !std::isfinite(v.asNumber())) { err = "water." + key + " expects a number"; return false; }
            out = float(std::max(lo, std::min(hi, v.asNumber())));
            return true;
        };
        auto inum = [&](int lo, int hi, int& out) {
            float f = 0.0f;
            if (!num(lo, hi, f)) return false;
            out = int(std::lround(f));
            return true;
        };
        if (key == "size") return num(1.0, 2000.0, size);
        if (key == "grid") return inum(8, 256, grid);
        if (key == "fftResolution") {
            int r = 64;
            if (!inum(16, 256, r)) return false;
            if (r & (r - 1)) { err = "water.fftResolution must be a power of two (16..256)"; return false; }
            fftResolution = r;
            return true;
        }
        if (key == "windSpeed") return num(0.5, 60.0, windSpeed);
        if (key == "windDirection") return num(-360.0, 360.0, windDirection);
        if (key == "fetch") return num(1.0, 2000.0, fetch);
        if (key == "depth") return num(0.5, 1000.0, depth);
        if (key == "swell") return num(0.0, 2.0, swell);
        if (key == "spread") return num(0.0, 1.0, spread);
        if (key == "detail") return num(0.0, 1.0, detail);
        if (key == "whitecap") return num(0.0, 2.0, whitecap);
        if (key == "foamAmount") return num(0.0, 10.0, foamAmount);
        if (key == "choppiness") return num(0.0, 3.0, choppiness);
        if (key == "timeScale") return num(0.0, 4.0, timeScale);
        if (key == "simulate") {
            if (v.type() != JsonValue::Type::Bool) { err = "water.simulate expects true/false"; return false; }
            simulate = v.asBool();
            return true;
        }
        err = "unknown water property '" + key + "'";
        return false;
    }
    void read(const JsonValue& o) {
        if (o.type() != JsonValue::Type::Object) return;
        std::string ignored;
        for (const char* k : {"size", "grid", "fftResolution", "windSpeed", "windDirection", "fetch", "depth", "swell", "spread",
                              "detail", "whitecap", "foamAmount", "choppiness", "timeScale", "simulate"})
            if (const JsonValue* x = o.find(k)) set(k, *x, ignored);
    }
};

// Water3D runtime (engine/rendering/OceanFFT.h) — one per node.
struct OceanRuntime {
    ocean::Ocean ocean;
    WaterProps props;
    int slot = -1;
    int grid = 0;
    float size = 0.0f;
    float stepMs = 0.0f;
};

struct NodeData {
    std::uint64_t uid = 0;
    std::string type = "Node3D";
    std::string mesh;                 // primitive name or ""
    Vec3 color{0.8f, 0.8f, 0.8f};     // material albedo
    std::string body = "none";        // none | static | rigid
    float mass = 1.0f;
    float restitution = 0.3f;
    float friction = 0.5f;
    std::string script;               // FM Script source
    std::string flow;                 // FM Flow graph run on this node (res://....flow), "" = none
    std::vector<std::string> groups;
    std::vector<SignalConnection> connections;
    bool visible = true;
    float fov = 75.0f;                // Camera3D (degrees)
    float energy = 1.0f;              // DirectionalLight3D
    std::string skyPreset = "studio"; // WorldEnvironment: studio | clear_day | sunset | night | overcast | custom
    float sunElevation = 28.0f;       // WorldEnvironment: degrees
    float bloomIntensity = 0.25f;     // WorldEnvironment: [0..2]
    float exposure = 1.08f;           // WorldEnvironment: [0.2..3]
    float fogDensity = 0.0f;          // WorldEnvironment: [0..0.08]
    std::string materialId;           // Assigned LayeredMaterial id
    FluidProps fluid;                 // FluidVolume3D
    WaterProps water;                 // Water3D

    void write(JsonWriter& w) const {
        w.beginObject();
        w.kv("uid", static_cast<unsigned long long>(uid)).kv("type", type).kv("mesh", mesh);
        w.key("color").vec3(color);
        w.kv("body", body).kv("mass", mass).kv("restitution", restitution).kv("friction", friction);
        w.kv("script", script).kv("flow", flow).kv("visible", visible).kv("fov", fov).kv("energy", energy);
        w.kv("skyPreset", skyPreset).kv("sunElevation", sunElevation).kv("bloomIntensity", bloomIntensity)
         .kv("exposure", exposure).kv("fogDensity", fogDensity).kv("materialId", materialId);
        if (type == "FluidVolume3D") { w.key("fluid"); fluid.write(w); }
        if (type == "Water3D") { w.key("water"); water.write(w); }
        w.key("groups").beginArray();
        for (const auto& g : groups) w.value(g);
        w.endArray();
        w.key("connections").beginArray();
        for (const auto& c : connections) {
            w.beginObject().kv("signal", c.signal).kv("target", static_cast<unsigned long long>(c.target)).kv("method", c.method).endObject();
        }
        w.endArray();
        w.endObject();
    }
    std::string toJson() const {
        JsonWriter w;
        write(w);
        return w.str();
    }
    static bool fromValue(const JsonValue& v, NodeData& d) {
        if (v.type() != JsonValue::Type::Object) return false;
        auto s = [&](const char* k, std::string& out) { if (auto* x = v.find(k)) if (x->type() == JsonValue::Type::String) out = x->asString(); };
        auto f = [&](const char* k, float& out) { if (auto* x = v.find(k)) if (x->type() == JsonValue::Type::Number && std::isfinite(x->asNumber())) out = float(x->asNumber()); };
        if (auto* x = v.find("uid")) if (x->type() == JsonValue::Type::Number && x->asNumber() > 0) d.uid = std::uint64_t(x->asNumber());
        s("type", d.type);
        if (!findNodeType(d.type)) d.type = "Node3D";
        s("mesh", d.mesh);
        if (!d.mesh.empty() && primitiveMeshIndex(d.mesh) < 0) d.mesh.clear();
        if (auto* x = v.find("color")) {
            if (x->type() == JsonValue::Type::Array && x->asArray().size() >= 3) {
                const auto& a = x->asArray();
                d.color = Vec3(float(a[0].asNumber()), float(a[1].asNumber()), float(a[2].asNumber()));
            }
        }
        s("body", d.body);
        if (d.body != "static" && d.body != "rigid") d.body = "none";
        f("mass", d.mass);
        f("restitution", d.restitution);
        f("friction", d.friction);
        s("script", d.script);
        s("flow", d.flow);
        if (auto* x = v.find("visible")) if (x->type() == JsonValue::Type::Bool) d.visible = x->asBool();
        f("fov", d.fov);
        f("energy", d.energy);
        s("skyPreset", d.skyPreset);
        if (d.skyPreset.empty()) d.skyPreset = "studio";
        f("sunElevation", d.sunElevation);
        f("bloomIntensity", d.bloomIntensity);
        f("exposure", d.exposure);
        f("fogDensity", d.fogDensity);
        s("materialId", d.materialId);
        if (auto* x = v.find("fluid")) d.fluid.read(*x);
        if (auto* x = v.find("water")) d.water.read(*x);
        if (d.type == "Water3D") d.mesh.clear();  // the ocean is a generated mesh
        d.groups.clear();
        if (auto* x = v.find("groups"))
            if (x->type() == JsonValue::Type::Array)
                for (const auto& g : x->asArray())
                    if (g.type() == JsonValue::Type::String) d.groups.push_back(g.asString());
        d.connections.clear();
        if (auto* x = v.find("connections"))
            if (x->type() == JsonValue::Type::Array)
                for (const auto& c : x->asArray()) {
                    if (c.type() != JsonValue::Type::Object) continue;
                    SignalConnection sc;
                    if (auto* y = c.find("signal")) sc.signal = y->asString();
                    if (auto* y = c.find("target")) sc.target = std::uint64_t(std::max(0.0, y->asNumber()));
                    if (auto* y = c.find("method")) sc.method = y->asString();
                    if (!sc.signal.empty() && !sc.method.empty()) d.connections.push_back(sc);
                }
        return true;
    }
    static bool fromJson(const std::string& text, NodeData& d) {
        JsonValue v;
        return parseJson(text, v) && fromValue(v, d);
    }
};

struct LogLine {
    std::uint64_t seq = 0;
    std::string level;   // info | warning | error
    std::string source;  // editor | script | physics | wasm | project
    std::string text;
};

struct FileEntry {
    std::string data;
    bool binary = false;
};

// ---------------------------------------------------------------------------
// WebEditorHost
// ---------------------------------------------------------------------------
class WebEditorHost {
public:
    // Render buffers (float layouts documented in web-preview/js/renderer.js).
    static constexpr int kCameraFloats = 64;
    static constexpr int kDrawStride = 24;
    static constexpr int kLineStride = 7;
    // Particle record: world x y z, radius, r g b a (FluidVolume3D fluid + foam).
    static constexpr int kParticleStride = 8;

    WebEditorHost() {
        session_.init(scene_, editWorld_);
        meshes_ = buildPrimitiveMeshes();
        meshRev_.assign(meshes_.size(), 1u);
        HierarchyHooks hooks;
        hooks.capture = [this](const Entity& e) {
            auto it = nodes_.find(e);
            return it == nodes_.end() ? std::string() : it->second.toJson();
        };
        hooks.restore = [this](const Entity& e, const std::string& data) {
            NodeData d;
            if (!data.empty()) NodeData::fromJson(data, d);
            if (d.uid == 0) d.uid = nextUid_++;
            bindNode(e, d);
        };
        hooks.duplicate = [this](const Entity& e, const std::string& data) {
            NodeData d;
            if (!data.empty()) NodeData::fromJson(data, d);
            d.uid = nextUid_++;
            d.connections.clear();  // Godot drops connections to the original on duplicate
            bindNode(e, d);
        };
        hooks.release = [this](const Entity& e) {
            auto it = nodes_.find(e);
            if (it == nodes_.end()) return;
            auto u = uidToEntity_.find(it->second.uid);
            if (u != uidToEntity_.end() && u->second == e) uidToEntity_.erase(u);
            nodes_.erase(it);
        };
        session_.hierarchyEditor().setHooks(hooks);
        session_.viewport().setBoundsProvider([this](const Entity& e, Vec3& mn, Vec3& mx) {
            return pickBounds(e, mn, mx);
        });
        session_.viewport().camera().setOrbit(0.7f, 0.45f, 12.0f);
        ensureWebPanels();
        projectNew("New Project");
        log("info", "editor", std::string(kEditorVersion) + " ready");
    }

    // ---- identity -----------------------------------------------------------
    static const char* version() { return kEditorVersion; }
    std::uint64_t stateVersion() const { return stateVersion_; }
    bool playing() const { return playState_ != PlayState::Stopped; }

    // ---- logging ------------------------------------------------------------
    void log(const std::string& level, const std::string& source, const std::string& text) {
        log_.push_back({++logSeq_, level, source, text});
        while (log_.size() > 4000) log_.pop_front();
    }
    std::string drainLog() {
        JsonWriter w;
        w.beginArray();
        for (const auto& l : log_) {
            if (l.seq <= drained_) continue;
            w.beginObject().kv("seq", static_cast<unsigned long long>(l.seq)).kv("level", l.level).kv("source", l.source).kv("text", l.text).endObject();
        }
        w.endArray();
        if (!log_.empty()) drained_ = log_.back().seq;
        return w.str();
    }

    // ---- project ------------------------------------------------------------
    void projectNew(const std::string& name) {
        projectNewWithTemplate(name, "empty_3d");
    }

    void projectNewWithTemplate(const std::string& name, const std::string& templateId) {
        stopGame();
        clearScene();
        files_.clear();
        dirs_.clear();
        registry_.clear();
        for (const auto& m : session_.assetRegistry().listAssets()) session_.assetRegistry().unregisterAsset(m.id);
        settings_ = ProjectSettings();
        settings_.name = name.empty() ? std::string("New Project") : name;
        settings_.physicsBackend = physics::PhysicsWorld::defaultBackend();
        recent_.clear();
        scenePath_.clear();
        dirs_.insert("res://");
        dirs_.insert("res://scripts/");
        const ProjectTemplateInfo* tpl = ProjectManager::findTemplate(templateId);
        const std::string tid = tpl ? tpl->id : std::string("empty_3d");
        mode_ = tpl ? tpl->recommendedMode : std::string("3d");
        if (tid == "platformer_2d") {
            Entity root = createNode("Node2D", "Main2D", nullEntity);
            createNode("Camera2D", "MainCamera2D", root);
            Entity player = createNode("CharacterBody2D", "Player", root);
            scene_.getTransform(player).position = Vec3(0, 60, 0);
            Entity floorNode = createNode("StaticBody2D", "Ground", root);
            scene_.getTransform(floorNode).position = Vec3(0, -80, 0);
            scene_.getTransform(floorNode).scale = Vec3(6.0f, 0.8f, 1.0f);
            select(uidOf(root));
        } else if (tid == "ui_showcase") {
            Entity root = createNode("Control", "MenuRoot", nullEntity);
            Entity title = createNode("Label", "TitleLabel", root);
            scene_.getTransform(title).position = Vec3(0, 80, 0);
            Entity btn = createNode("Button", "StartButton", root);
            scene_.getTransform(btn).position = Vec3(0, 0, 0);
            select(uidOf(root));
        } else if (tid == "starter_3d") {
            Entity root = createNode("Node3D", "Main", nullEntity);
            createNode("DirectionalLight3D", "SunLight", root);
            Entity env = createNode("WorldEnvironment", "WorldEnv", root);
            nodes_[env].skyPreset = "clear_day";
            createNode("Camera3D", "MainCamera", root);
            Entity ground = createNode("StaticBody3D", "Ground", root);
            scene_.getTransform(ground).scale = Vec3(14.0f, 0.5f, 14.0f);
            scene_.getTransform(ground).position = Vec3(0, -0.25f, 0);
            Entity player = createNode("CharacterBody3D", "Player", root);
            scene_.getTransform(player).position = Vec3(0, 1.0f, 0);
            select(uidOf(root));
            scenePath_ = "res://main.fm";
            settings_.mainScene = scenePath_;
            writeFile(scenePath_, packContainer(kSceneMagic, sceneJson()), true);
        }
        env_ = WorldEnvironmentSettings();
        if (tid == "starter_3d") env_.applyPreset("clear_day");
        else env_.applyPreset("studio");
        giSummary_ = env_.evaluateGI();
        initDefaultMaterials();
        dirty_ = false;
        bump();
    }

    std::string projectExport() {
        JsonWriter w;
        w.beginObject();
        w.kv("format", "fm-project").kv("version", 1).kv("engine", kEditorVersion);
        writeSettings(w);
        w.key("recent").beginArray();
        for (const auto& r : recent_) w.value(r);
        w.endArray();
        w.key("dirs").beginArray();
        for (const auto& d : dirs_) w.value(d);
        w.endArray();
        w.key("files").beginArray();
        for (const auto& [path, f] : files_) {
            w.beginObject().kv("path", path).kv("encoding", f.binary ? "base64" : "utf8").kv("data", f.binary ? base64Encode(f.data) : f.data).endObject();
        }
        w.endArray();
        w.kv("open_scene", scenePath_);
        w.key("environment").raw(env_.toJson());
        w.key("materials").beginArray();
        for (const auto& m : materials_) w.raw(m.toJson());
        w.endArray();
        w.kv("activeMaterialId", activeMaterialId_);
        w.key("editor").beginObject();
        const auto& cam = session_.viewport().camera();
        w.kv("yaw", cam.yaw()).kv("pitch", cam.pitch()).kv("distance", cam.distance());
        w.key("target").vec3(cam.target());
        w.kv("layout", session_.layout().serialize());
        w.endObject();
        w.endObject();
        return packContainer(kProjectMagic, w.str());
    }

    bool projectImport(const std::string& data, std::string& err) {
        std::string payload;
        if (!unpackContainer(data, kProjectMagic, "project import", payload, err)) return false;
        JsonValue root;
        if (!parseJson(payload, root) || root.type() != JsonValue::Type::Object) { err = "project import: payload is not valid JSON"; return false; }
        auto* fmt = root.find("format");
        if (!fmt || fmt->type() != JsonValue::Type::String || fmt->asString() != "fm-project") {
            err = "project import: missing \"format\": \"fm-project\"";
            return false;
        }
        projectNew("");
        settings_.physicsBackend = "fm";  // legacy files have no physics/3d/backend key
        readSettings(root);
        if (auto* r = root.find("recent"))
            if (r->type() == JsonValue::Type::Array)
                for (const auto& x : r->asArray()) if (x.type() == JsonValue::Type::String) recent_.push_back(x.asString());
        if (auto* d = root.find("dirs"))
            if (d->type() == JsonValue::Type::Array)
                for (const auto& x : d->asArray()) if (x.type() == JsonValue::Type::String && validPath(x.asString())) dirs_.insert(x.asString());
        if (auto* fl = root.find("files")) {
            if (fl->type() == JsonValue::Type::Array) {
                for (const auto& f : fl->asArray()) {
                    if (f.type() != JsonValue::Type::Object) continue;
                    const JsonValue* p = f.find("path");
                    const JsonValue* dt = f.find("data");
                    const JsonValue* enc = f.find("encoding");
                    if (!p || !dt || p->type() != JsonValue::Type::String || dt->type() != JsonValue::Type::String) continue;
                    if (!validPath(p->asString())) { log("warning", "project", "skipped invalid path " + p->asString()); continue; }
                    bool b64 = enc && enc->type() == JsonValue::Type::String && enc->asString() == "base64";
                    std::string bytes;
                    if (b64 && !base64Decode(dt->asString(), bytes)) { log("warning", "project", "bad base64 in " + p->asString()); continue; }
                    writeFile(p->asString(), b64 ? bytes : dt->asString(), b64);
                }
            }
        }
        if (auto* ed = root.find("editor")) {
            if (ed->type() == JsonValue::Type::Object) {
                auto num = [&](const char* k, float def) {
                    auto* x = ed->find(k);
                    return x && x->type() == JsonValue::Type::Number ? float(x->asNumber()) : def;
                };
                session_.viewport().camera().setOrbit(num("yaw", 0.7f), num("pitch", 0.45f), num("distance", 12.0f));
                if (auto* t = ed->find("target"))
                    if (t->type() == JsonValue::Type::Array && t->asArray().size() >= 3)
                        session_.viewport().camera().setTarget(Vec3(float(t->asArray()[0].asNumber()), float(t->asArray()[1].asNumber()),
                                                                    float(t->asArray()[2].asNumber())));
                if (auto* l = ed->find("layout"))
                    if (l->type() == JsonValue::Type::String) setLayoutJson(l->asString());
            }
        }
        if (auto* ev = root.find("environment")) {
            WorldEnvironmentSettings::fromValue(*ev, env_);
            giSummary_ = env_.evaluateGI();
        }
        if (auto* mats = root.find("materials")) {
            if (mats->type() == JsonValue::Type::Array && !mats->asArray().empty()) {
                materials_.clear();
                for (const auto& mv : mats->asArray()) {
                    LayeredMaterial lm;
                    if (LayeredMaterial::fromValue(mv, lm)) materials_.push_back(std::move(lm));
                }
                if (materials_.empty()) initDefaultMaterials();
                else activeMaterialId_ = materials_[0].id;
            }
        }
        if (auto* aid = root.find("activeMaterialId")) {
            if (aid->type() == JsonValue::Type::String && !aid->asString().empty())
                activeMaterialId_ = aid->asString();
        }
        if (!findMaterial(activeMaterialId_) && !materials_.empty()) activeMaterialId_ = materials_.front().id;
        std::string open;
        if (auto* o = root.find("open_scene")) if (o->type() == JsonValue::Type::String) open = o->asString();
        if (open.empty()) open = settings_.mainScene;
        if (!open.empty() && files_.count(open)) {
            std::string e2;
            if (!openScene(open, e2)) log("error", "project", e2);
        }
        dirty_ = false;
        log("info", "project", "opened project \"" + settings_.name + "\" (" + std::to_string(files_.size()) + " files)");
        bump();
        return true;
    }

    // ---- scene documents -----------------------------------------------------
    std::string sceneExport() const { return packContainer(kSceneMagic, sceneJson()); }

    bool sceneImport(const std::string& data, const std::string& path, std::string& err) {
        std::string payload;
        if (!unpackContainer(data, kSceneMagic, "scene import", payload, err)) return false;
        if (!loadSceneJson(payload, err)) return false;
        scenePath_ = path;
        if (!path.empty()) {
            writeFile(path, payload, false);
            touchRecent(path);
        }
        dirty_ = false;
        bump();
        return true;
    }

    // ---- commands ------------------------------------------------------------
    std::string executeCommand(const std::string& id, const std::string& argsJson) {
        Args a(argsJson);
        JsonWriter w;
        w.beginObject();
        if (!a.ok()) {
            w.kv("ok", false).kv("error", "command '" + id + "': arguments are not a JSON object");
            log("error", "editor", "command '" + id + "': arguments are not a JSON object");
            w.endObject();
            return w.str();
        }
        std::string err;
        bool ok = dispatch(id, a, w, err);
        w.kv("ok", ok);
        if (!ok) {
            w.kv("error", err);
            log("error", "editor", id + ": " + err);
        }
        w.endObject();
        if (!(ok && (id == "fs.read" || id == "flow.catalog" || id == "flow.state"))) bump();  // reads change nothing
        return w.str();
    }

    // Bakes a material on the C++ side and returns 5 RGBA8 planes of size*size:
    // albedo, normal, roughness, metallic, ao (single-channel maps expanded to grey).
    // Uploads one MaterialSource plane (raw RGBA8, side*side*4 bytes) into a material whose source
    // was declared with mat.source.set. Runtime data: bumps the material and state versions but
    // does not mark the project dirty (planes are re-cooked from the source document on load).
    // Returns "" on success, else the exact reason.
    std::string materialSetSourcePlane(const std::string& mid, const std::string& channel, int side,
                                       const std::uint8_t* rgba, std::size_t len) {
        LayeredMaterial* m = findMaterial(mid);
        if (!m) return "unknown material \"" + mid + "\"";
        if (!m->source.active()) return "material \"" + mid + "\" has no source (call mat.source.set first)";
        if (!MaterialSource::isKnownChannel(channel)) return "unknown channel \"" + channel + "\"";
        const std::size_t want = side > 0 ? std::size_t(side) * std::size_t(side) * 4 : 0;
        if (side <= 0 || side > 8192 || len != want)
            return "plane must be side*side*4 bytes (side " + std::to_string(side) + ", got " + std::to_string(len) + ")";
        if (!m->source.setPlane(channel, side, rgba, len)) return "rejected plane \"" + channel + "\"";
        ++m->version;
        bump();
        return std::string();
    }

    std::string materialBakeRGBA(const std::string& mid, int size) {
        const LayeredMaterial* m = findMaterial(mid.empty() ? activeMaterialId_ : mid);
        if (!m) return std::string();
        size = std::max(8, std::min(512, size));
        BakedMaterialMaps maps = m->bakeChannels(size, size);
        const std::size_t plane = std::size_t(size) * std::size_t(size) * 4;
        std::string outBytes(plane * 5, '\0');
        auto put = [&](const Image& img, std::size_t planeIdx) {
            const int ch = format_channels(img.format());
            const std::uint8_t* src = img.data();
            auto* dst = reinterpret_cast<std::uint8_t*>(&outBytes[plane * planeIdx]);
            const std::size_t n = std::size_t(size) * std::size_t(size);
            for (std::size_t i = 0; i < n; ++i) {
                if (ch >= 3) {
                    dst[i * 4 + 0] = src[i * std::size_t(ch) + 0];
                    dst[i * 4 + 1] = src[i * std::size_t(ch) + 1];
                    dst[i * 4 + 2] = src[i * std::size_t(ch) + 2];
                } else {
                    dst[i * 4 + 0] = dst[i * 4 + 1] = dst[i * 4 + 2] = src[i * std::size_t(ch)];
                }
                dst[i * 4 + 3] = 255;
            }
        };
        put(maps.albedo, 0);
        put(maps.normal, 1);
        put(maps.roughness, 2);
        put(maps.metallic, 3);
        put(maps.ao, 4);
        return outBytes;
    }
    std::string paletteJson() const {
        JsonWriter w;
        w.beginArray();
        for (const auto& c : editorCommands()) w.beginObject().kv("id", c[0]).kv("label", c[1]).kv("category", c[2]).endObject();
        for (const auto& c : session_.palette().all()) {
            if (overriddenPalette(c.id)) continue;
            w.beginObject().kv("id", c.id).kv("label", c.displayName).kv("category", c.category).endObject();
        }
        w.endArray();
        return w.str();
    }

    // ---- per-frame -----------------------------------------------------------
    void tick(float dt) {
        if (!(dt > 0.0f) || !std::isfinite(dt)) dt = 0.0f;
        dt = std::min(dt, 0.25f);
        fpsAccum_ += dt;
        ++fpsFrames_;
        if (fpsAccum_ >= 0.5f) {
            fps_ = float(fpsFrames_) / fpsAccum_;
            fpsAccum_ = 0.0f;
            fpsFrames_ = 0;
        }
        session_.tickProfiler();
        if (playState_ == PlayState::Playing) {
            runTime_ += dt;
            stepGame(dt);
            bump();
        }
        stepFluids(dt);
        stepWater(dt);
    }

    // ---- generated mesh slots -------------------------------------------------
    int allocMeshSlot() {
        if (!freeMeshSlots_.empty()) {
            const int i = freeMeshSlots_.back();
            freeMeshSlots_.pop_back();
            return i;
        }
        meshes_.emplace_back();
        meshRev_.push_back(0u);
        return int(meshes_.size()) - 1;
    }
    void setMeshSlot(int i, PrimitiveMeshData&& m) {
        meshes_[std::size_t(i)] = std::move(m);
        ++meshRev_[std::size_t(i)];
        ++meshLibRev_;
    }
    void touchMeshSlot(int i) { ++meshRev_[std::size_t(i)]; ++meshLibRev_; }
    void freeMeshSlot(int i) {
        if (i < 0 || i >= int(meshes_.size())) return;
        meshes_[std::size_t(i)] = PrimitiveMeshData{};
        meshes_[std::size_t(i)].name = "(free)";
        ++meshRev_[std::size_t(i)];
        ++meshLibRev_;
        freeMeshSlots_.push_back(i);
    }
    std::uint32_t meshLibraryRevision() const { return meshLibRev_; }
    std::uint32_t meshRevision(int i) const { return i >= 0 && i < int(meshRev_.size()) ? meshRev_[std::size_t(i)] : 0u; }

    // Steps every Water3D ocean and rebuilds its displaced grid mesh.
    void stepWater(float dt) {
        for (auto it = oceans_.begin(); it != oceans_.end();) {
            Entity e = entityOf(it->first);
            if (!e.isValid() || nodes_[e].type != "Water3D") {
                freeMeshSlot(it->second.slot);
                genParts_.erase(it->first);
                it = oceans_.erase(it);
            } else ++it;
        }
        forEachNode([&](const Entity& e, const NodeData& d) {
            if (d.type != "Water3D") return;
            WaterProps sp = d.water;
            sp.timeScale = 1.0f;
            sp.simulate = true;
            auto it = oceans_.find(d.uid);
            bool rebuilt = false;
            if (it == oceans_.end() || !(it->second.props == sp)) {
                OceanRuntime& rt = oceans_[d.uid];
                if (rt.slot < 0) rt.slot = allocMeshSlot();
                rt.props = sp;
                rt.ocean.init(d.water.toSettings());
                it = oceans_.find(d.uid);
                rebuilt = true;
            }
            OceanRuntime& rt = it->second;
            const bool run = playState_ == PlayState::Playing || (playState_ == PlayState::Stopped && d.water.simulate);
            if (run && dt > 0.0f && effectiveVisible(e)) {
                const auto t0 = std::chrono::steady_clock::now();
                rt.ocean.update(dt * d.water.timeScale);
                buildOceanMesh(rt, d.water);
                rt.stepMs = float(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
            } else if (rebuilt) {
                buildOceanMesh(rt, d.water);
            }
            auto& parts = genParts_[d.uid];
            parts.assign(1, GenPart{rt.slot, d.color, 2.0f});
        });
    }

    // Grid in node-local space: vertex = grid point + choppy displacement;
    // normal length encodes foam (|n| = 1 + foam) for the water shader.
    void buildOceanMesh(OceanRuntime& rt, const WaterProps& wp) {
        PrimitiveMeshData& m = meshes_[std::size_t(rt.slot)];
        const int g = wp.grid;
        const int vn = g + 1;
        if (rt.grid != g || rt.size != wp.size || m.indices.empty()) {
            m.indices.clear();
            m.indices.reserve(std::size_t(g) * std::size_t(g) * 6);
            for (int z = 0; z < g; ++z)
                for (int x = 0; x < g; ++x) {
                    const std::uint32_t a = std::uint32_t(z * vn + x), b = a + 1, c = a + std::uint32_t(vn), d2 = c + 1;
                    m.indices.insert(m.indices.end(), {a, c, b, b, c, d2});
                }
            rt.grid = g;
            rt.size = wp.size;
        }
        m.name = "ocean";
        m.vertices.resize(std::size_t(vn) * std::size_t(vn) * 6);
        const float half = wp.size * 0.5f, step = wp.size / float(g);
        float minY = 1e9f, maxY = -1e9f;
        float* o = m.vertices.data();
        for (int z = 0; z < vn; ++z)
            for (int x = 0; x < vn; ++x, o += 6) {
                const float px = -half + float(x) * step, pz = -half + float(z) * step;
                const ocean::Sample s = rt.ocean.sample(px, pz);
                o[0] = px + s.displacement.x; o[1] = s.displacement.y; o[2] = pz + s.displacement.z;
                const float k = 1.0f + s.foam;
                o[3] = s.normal.x * k; o[4] = s.normal.y * k; o[5] = s.normal.z * k;
                minY = std::min(minY, o[1]);
                maxY = std::max(maxY, o[1]);
            }
        m.boundsMin = Vec3(-half, minY, -half);
        m.boundsMax = Vec3(half, maxY, half);
        touchMeshSlot(rt.slot);
    }

    // Water height (world y) at world xz for the Water3D node uid; NaN if none.
    float waterHeightAt(std::uint64_t uid, float wx, float wz) const {
        auto it = oceans_.find(uid);
        Entity e = entityOf(uid);
        if (it == oceans_.end() || !e.isValid()) return std::nanf("");
        const Mat4 world = scene_.worldMatrix(e);
        const Vec3 local = world.inverse().transformPoint(Vec3(wx, 0.0f, wz));
        const float h = it->second.ocean.heightAt(local.x, local.z);
        return world.transformPoint(Vec3(local.x, h, local.z)).y;
    }
    const ocean::Ocean* oceanOf(std::uint64_t uid) const {
        auto it = oceans_.find(uid);
        return it == oceans_.end() ? nullptr : &it->second.ocean;
    }

    // Steps every visible FluidVolume3D whose simulation is enabled in the
    // editor (or the scene is playing). Settings changes respawn the fluid;
    // moving/rotating/scaling the node only moves the container.
    void stepFluids(float dt) {
        for (auto it = fluids_.begin(); it != fluids_.end();) {
            Entity e = entityOf(it->first);
            if (!e.isValid() || nodes_[e].type != "FluidVolume3D") it = fluids_.erase(it);
            else ++it;
        }
        forEachNode([&](const Entity& e, const NodeData& d) {
            if (d.type != "FluidVolume3D") return;
            const Mat4 box = fluidBoxMatrix(e, d);
            auto it = fluids_.find(d.uid);
            FluidProps simProps = d.fluid;
            simProps.particleScale = 1.0f;  // render-only / run-state fields never respawn
            simProps.simulate = true;
            simProps.timeScale = 1.0f;
            if (it == fluids_.end() || !(it->second.props == simProps)) {
                FluidRuntime& rt = fluids_[d.uid];
                rt.props = simProps;
                rt.sim.reset(d.fluid.toSettings(), box);
                rt.stepMs = 0.0f;
                it = fluids_.find(d.uid);
            }
            FluidRuntime& rt = it->second;
            rt.sim.setTransform(box);
            const bool run = playState_ == PlayState::Playing || (playState_ == PlayState::Stopped && d.fluid.simulate);
            if (!run || !(dt > 0.0f) || !effectiveVisible(e)) return;
            const auto t0 = std::chrono::steady_clock::now();
            rt.sim.setTimeScale(d.fluid.timeScale);
            rt.sim.step(dt);
            rt.stepMs = float(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        });
    }

    Mat4 fluidBoxMatrix(const Entity& e, const NodeData& d) const {
        return scene_.worldMatrix(e) * Mat4::scale(d.fluid.size);
    }

    // Read access for tests / tools.
    const sph::Simulation* fluidSimulation(std::uint64_t uid) const {
        auto it = fluids_.find(uid);
        return it == fluids_.end() ? nullptr : &it->second.sim;
    }

    // ---- viewport input --------------------------------------------------------
    void resize(int w, int h) {
        w = std::max(1, w);
        h = std::max(1, h);
        if (w != vw_ || h != vh_) {
            vw_ = w;
            vh_ = h;
            session_.viewport().resize(w, h);
        }
    }

    // kind: 0 down, 1 move, 2 up. button: 0 left, 1 middle, 2 right.
    // mods bit 0 shift, 1 ctrl, 2 alt, 3 meta. Returns true if a redraw or
    // snapshot refresh is needed.
    bool pointer(int kind, float x, float y, int button, int mods) {
        Viewport& vp = session_.viewport();
        const bool shift = mods & 1, alt = mods & 4;
        const bool game = mode_ == "game";
        if (kind == 0) {
            downX_ = lastX_ = x;
            downY_ = lastY_ = y;
            drag_ = Drag::None;
            if (game) return false;
            if (button == 0 && !alt) {
                Entity sel = selectedEntity();
                if (!playing() && tool_ != "select" && sel.isValid() && mode_ != "script" && mode_ != "flow") {
                    syncGizmo();
                    auto axis = hitGizmo(x, y);
                    if (axis) {
                        beginGizmoDrag(sel, *axis, x, y);
                        return true;
                    }
                }
                drag_ = Drag::Click;
                return false;
            }
            if (button == 1 || button == 2 || (button == 0 && alt)) {
                drag_ = (shift || mode_ == "2d") ? Drag::Pan : Drag::Orbit;
                return false;
            }
            return false;
        }
        if (kind == 1) {
            float dx = x - lastX_, dy = y - lastY_;
            lastX_ = x;
            lastY_ = y;
            switch (drag_) {
                case Drag::Orbit:
                    vp.orbit(-dx * 0.008f, dy * 0.008f);
                    return true;
                case Drag::Pan: {
                    auto& cam = vp.camera();
                    float wpp = worldPerPixel();
                    cam.panBy(cam.right() * (-dx * wpp) + cam.up() * (dy * wpp));
                    return true;
                }
                case Drag::Gizmo:
                    updateGizmoDrag(x, y);
                    return true;
                case Drag::Click:
                    if (std::fabs(x - downX_) + std::fabs(y - downY_) > 4.0f) drag_ = Drag::None;
                    return false;
                case Drag::None: {
                    if (playing() || tool_ == "select" || !selectedEntity().isValid() || game) return false;
                    syncGizmo();
                    auto axis = hitGizmo(x, y);
                    int h = axis ? int(*axis) : -1;
                    if (h != hoverAxis_) { hoverAxis_ = h; return true; }
                    return false;
                }
            }
            return false;
        }
        if (kind == 2) {
            Drag d = drag_;
            drag_ = Drag::None;
            if (d == Drag::Gizmo) { endGizmoDrag(); return true; }
            if (d == Drag::Click && button == 0) {
                Entity e = vp.pickEntityAt(x, y);
                if (e.isValid()) select(uidOf(e)); else select(0);
                bump();
                return true;
            }
        }
        return false;
    }

    void wheel(float /*x*/, float /*y*/, float delta) {
        if (mode_ == "game" || delta == 0.0f) return;
        session_.viewport().zoom(delta > 0.0f ? 1.12f : 1.0f / 1.12f);
    }

    void key(int code, bool down) {
        const bool was = keys_.count(code) > 0;
        if (down) keys_.insert(code); else keys_.erase(code);
        if (playState_ == PlayState::Playing && was != down) {
            const std::string name = flowKeyName(code);
            if (!name.empty()) fireFlows((down ? "KeyPressed:" : "KeyReleased:") + name, "", 0.0f);
        }
    }
    // Key names used by Flow key nodes ("space", "left", "a", "1", ...).
    static std::string flowKeyName(int code) {
        switch (code) {
        case 32: return "space"; case 37: return "left"; case 38: return "up"; case 39: return "right"; case 40: return "down";
        case 13: return "enter"; case 27: return "escape"; case 16: return "shift"; case 17: return "ctrl"; case 18: return "alt";
        case 9: return "tab"; case 8: return "backspace";
        default: break;
        }
        if (code >= 'A' && code <= 'Z') return std::string(1, char(code - 'A' + 'a'));
        if (code >= '0' && code <= '9') return std::string(1, char(code));
        return "";
    }
    static int flowKeyCode(const std::string& n) {
        static const std::pair<const char*, int> named[] = {{"space", 32}, {"left", 37}, {"up", 38}, {"right", 39}, {"down", 40},
            {"enter", 13}, {"escape", 27}, {"shift", 16}, {"ctrl", 17}, {"alt", 18}, {"tab", 9}, {"backspace", 8}};
        for (const auto& [k, c] : named) if (n == k) return c;
        if (n.size() == 1 && std::isalpha(static_cast<unsigned char>(n[0]))) return std::toupper(static_cast<unsigned char>(n[0]));
        if (n.size() == 1 && std::isdigit(static_cast<unsigned char>(n[0]))) return n[0];
        return -1;
    }

    // ---- render ---------------------------------------------------------------
    // Fills the camera / draw / line buffers for the current mode.
    int renderPrepare(int w, int h) {
        resize(w, h);
        draws_.clear();
        lines_.clear();
        overlay_.clear();
        particles_.clear();
        auto& cam = session_.viewport().camera();
        cam.updateMatrices(vw_, vh_);
        Mat4 view = cam.view(), proj = cam.projection();
        Vec3 eye = cam.position();
        bool ortho = cam.orthographic();
        const bool game = mode_ == "game";
        if (game) {
            Entity c = activeCamera();
            if (c.isValid()) {
                Mat4 world = scene_.worldMatrix(c);
                Transform t = transformFromMatrix(world);
                t.scale = Vec3(1, 1, 1);
                view = t.toMatrix().inverse();
                const NodeData& d = nodes_[c];
                float aspect = float(vw_) / float(std::max(1, vh_));
                proj = Mat4::perspective(std::max(1.0f, std::min(170.0f, d.fov)) * kDeg, aspect, 0.05f, 2000.0f);
                eye = t.position;
                ortho = false;
            }
        }
        // Camera buffer.
        std::fill(std::begin(camera_), std::end(camera_), 0.0f);
        std::memcpy(camera_, &view.m[0][0], 16 * sizeof(float));
        std::memcpy(camera_ + 16, &proj.m[0][0], 16 * sizeof(float));
        camera_[32] = eye.x; camera_[33] = eye.y; camera_[34] = eye.z;
        camera_[35] = ortho ? 1.0f : 0.0f;
        Vec3 ldir(0.4f, 0.8f, 0.45f), lcol(1, 1, 1);
        float energy = 1.0f, hasLight = 0.0f;
        forEachNode([&](const Entity& e, const NodeData& d) {
            if (hasLight > 0.0f || d.type != "DirectionalLight3D" || !effectiveVisible(e)) return;
            Transform t = transformFromMatrix(scene_.worldMatrix(e));
            ldir = t.rotation.rotate(Vec3(0, 0, 1)).normalized();  // light shines along -Z
            lcol = d.color;
            energy = d.energy;
            hasLight = 1.0f;
        });
        if (!(hasLight > 0.0f) && game) energy = 0.85f;
        camera_[36] = ldir.x; camera_[37] = ldir.y; camera_[38] = ldir.z; camera_[39] = energy;
        camera_[40] = lcol.x; camera_[41] = lcol.y; camera_[42] = lcol.z; camera_[43] = hasLight;
        camera_[44] = settings_.clearColor.x; camera_[45] = settings_.clearColor.y; camera_[46] = settings_.clearColor.z; camera_[47] = 1.0f;
        camera_[48] = 0.32f; camera_[49] = 0.34f; camera_[50] = 0.4f;
        camera_[51] = game ? 2.0f : (mode_ == "2d" ? 1.0f : 0.0f);
        camera_[52] = float(vw_); camera_[53] = float(vh_);

        // Draw list.
        const std::uint64_t sel = selectedUid_;
        forEachNode([&](const Entity& e, const NodeData& d) {
            if (!effectiveVisible(e)) return;
            auto gp = genParts_.find(d.uid);
            if (gp != genParts_.end()) {
                const Mat4 gm = scene_.worldMatrix(e);
                for (const GenPart& part : gp->second) {
                    if (part.slot < 0 || meshes_[std::size_t(part.slot)].indices.empty()) continue;
                    std::size_t base = draws_.size();
                    draws_.resize(base + kDrawStride, 0.0f);
                    std::memcpy(&draws_[base], &gm.m[0][0], 16 * sizeof(float));
                    draws_[base + 16] = part.color.x; draws_[base + 17] = part.color.y; draws_[base + 18] = part.color.z; draws_[base + 19] = 1.0f;
                    draws_[base + 20] = float(part.slot);
                    draws_[base + 21] = (!game && d.uid == sel) ? 1.0f : 0.0f;
                    draws_[base + 22] = part.shading;
                }
            }
            if (d.mesh.empty() || d.type == "Water3D") return;
            int mid = primitiveMeshIndex(d.mesh);
            if (mid < 0) return;
            Mat4 m = scene_.worldMatrix(e);
            std::size_t base = draws_.size();
            draws_.resize(base + kDrawStride, 0.0f);
            std::memcpy(&draws_[base], &m.m[0][0], 16 * sizeof(float));
            draws_[base + 16] = d.color.x; draws_[base + 17] = d.color.y; draws_[base + 18] = d.color.z; draws_[base + 19] = 1.0f;
            draws_[base + 20] = float(mid);
            draws_[base + 21] = (!game && d.uid == sel) ? 1.0f : 0.0f;
            draws_[base + 22] = d.type == "Sprite2D" ? 1.0f : 0.0f;  // unshaded
            // 1 + index into snapshot().materials (0 = no LayeredMaterial) so the web
            // renderer can bind the C++-baked PBR maps without a JS-side scene mirror.
            if (!d.materialId.empty())
                for (std::size_t mi = 0; mi < materials_.size(); ++mi)
                    if (materials_[mi].id == d.materialId) { draws_[base + 23] = float(mi + 1); break; }
        });
        buildFluidParticles(game);
        if (!game) {
            buildGrid();
            buildNodeIcons();
            Entity s = selectedEntity();
            if (s.isValid()) {
                buildSelectionBox(s);
                if (!playing() && tool_ != "select" && mode_ != "script" && mode_ != "flow") buildGizmo();
            }
        }
        return int(draws_.size() / kDrawStride);
    }

    const float* cameraBuffer() const { return camera_; }
    const float* drawBuffer() const { return draws_.data(); }
    int drawCount() const { return int(draws_.size() / kDrawStride); }
    const float* lineBuffer() const { return lines_.data(); }
    int lineVertexCount() const { return int(lines_.size() / kLineStride); }
    const float* overlayBuffer() const { return overlay_.data(); }
    const float* particleBuffer() const { return particles_.data(); }
    int particleCount() const { return int(particles_.size() / kParticleStride); }

    // Fluid particles (speed-coloured spheres) + foam (small white sprites)
    // for every visible FluidVolume3D; container outline in the editor.
    void buildFluidParticles(bool game) {
        forEachNode([&](const Entity& e, const NodeData& d) {
            if (d.type != "FluidVolume3D" || !effectiveVisible(e)) return;
            if (!game) {
                const Mat4 box = fluidBoxMatrix(e, d);
                Vec3 c[8];
                for (int i = 0; i < 8; ++i)
                    c[i] = box.transformPoint(Vec3((i & 1) ? 0.5f : -0.5f, (i & 2) ? 0.5f : -0.5f, (i & 4) ? 0.5f : -0.5f));
                static const int edges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
                const bool sel = d.uid == selectedUid_;
                for (const auto& ed : edges) pushLine(lines_, c[ed[0]], c[ed[1]], Vec3(0.25f, 0.75f, 1.0f), sel ? 1.0f : 0.55f);
            }
            auto it = fluids_.find(d.uid);
            if (it == fluids_.end() || !it->second.sim.initialised()) return;
            const sph::Simulation& sim = it->second.sim;
            const float r = std::max(0.005f, sim.spawnSpacing() * 0.5f * d.fluid.particleScale);
            const auto& P = sim.positions();
            const auto& V = sim.velocities();
            const std::size_t base = particles_.size();
            particles_.resize(base + (P.size() + sim.foam().size()) * kParticleStride);
            float* o = particles_.data() + base;
            for (std::size_t i = 0; i < P.size(); ++i, o += kParticleStride) {
                const Vec3 col = sph::speedColour(V[i].length(), 5.0f);
                o[0] = P[i].x; o[1] = P[i].y; o[2] = P[i].z; o[3] = r;
                o[4] = col.x; o[5] = col.y; o[6] = col.z; o[7] = 1.0f;
            }
            for (const auto& f : sim.foam()) {
                o[0] = f.position.x; o[1] = f.position.y; o[2] = f.position.z;
                o[3] = r * (f.kind == 2 ? 0.3f : 0.45f) * f.scale;
                o[4] = 0.92f; o[5] = 0.96f; o[6] = 1.0f;
                o[7] = f.kind == 0 ? 0.9f : (f.kind == 1 ? 0.95f : 0.55f);
                o += kParticleStride;
            }
        });
    }
    int overlayVertexCount() const { return int(overlay_.size() / kLineStride); }

    int meshCount() const { return int(meshes_.size()); }
    const PrimitiveMeshData* mesh(int i) const { return i >= 0 && i < meshCount() ? &meshes_[i] : nullptr; }

    // ---- snapshot ----------------------------------------------------------------
    std::string snapshot() {
        JsonWriter w;
        w.beginObject();
        w.kv("version", static_cast<unsigned long long>(stateVersion_)).kv("engine", kEditorVersion);
        w.kv("mode", mode_).kv("tool", tool_).kv("localSpace", localSpace_).kv("snap", snap_);
        w.kv("snapTranslate", snapTranslate_).kv("snapRotate", snapRotate_).kv("snapScale", snapScale_);
        w.kv("playState", playState_ == PlayState::Playing ? "playing" : playState_ == PlayState::Paused ? "paused" : "stopped");
        w.kv("runTime", runTime_);
        w.kv("scenePath", scenePath_).kv("sceneTitle", sceneTitle()).kv("dirty", dirty_);
        w.kv("selection", static_cast<unsigned long long>(selectedUid_));
        w.kv("selectedFile", selectedFile_);
        // Scene tree (pre-order).
        w.key("nodes").beginArray();
        HierarchyView hv(&scene_);
        hv.setOrderKey([this](const Entity& e) { auto it = nodes_.find(e); return it == nodes_.end() ? 0ull : static_cast<unsigned long long>(it->second.uid); });
        for (const auto& f : hv.flatList()) {
            auto it = nodes_.find(f.entity);
            if (it == nodes_.end()) continue;
            const NodeData& d = it->second;
            Entity p = scene_.getHierarchy(f.entity).parent;
            w.beginObject();
            w.kv("id", static_cast<unsigned long long>(d.uid)).kv("name", f.name).kv("type", d.type).kv("depth", f.depth);
            w.kv("parent", static_cast<unsigned long long>(p.isValid() && scene_.isAlive(p) ? uidOf(p) : 0));
            w.kv("visible", d.visible).kv("script", !d.script.empty()).kv("flow", !d.flow.empty()).kv("groups", int(d.groups.size()));
            w.kv("signals", int(d.connections.size()));
            w.kv("children", int(session_.hierarchyEditor().children(f.entity).size()));
            w.endObject();
        }
        w.endArray();
        writeInspector(w);
        // History (Godot History dock).
        w.key("history").beginObject();
        w.key("undo").beginArray();
        for (const auto& l : scene_.undoLabels()) w.value(l);
        w.endArray();
        w.key("redo").beginArray();
        for (const auto& l : scene_.redoLabels()) w.value(l);
        w.endArray();
        w.endObject();
        // Panel layout (PanelLayout from Studio.h).
        w.key("layout").beginArray();
        for (const auto& p : session_.layout().panels())
            w.beginObject().kv("name", p.id.name).kv("display", p.id.displayName).kv("visible", p.visible).kv("order", p.order)
                .kv("dock", p.dock).kv("active", p.active).endObject();
        w.endArray();
        w.key("docks").beginObject();
        for (const auto& [zone, z] : session_.layout().docks())
            w.key(zone).beginObject().kv("size", z.size).kv("collapsed", z.collapsed).endObject();
        w.endObject();
        // File system dock (AssetRegistry).
        w.key("files").beginArray();
        for (const auto& d : dirs_) w.beginObject().kv("path", d).kv("dir", true).endObject();
        for (const auto& [path, f] : files_) {
            const AssetMeta* meta = registryMeta(path);
            w.beginObject().kv("path", path).kv("dir", false).kv("size", static_cast<unsigned long long>(f.data.size()));
            w.kv("type", meta ? assetTypeName(meta->type) : std::string("Unknown"));
            w.kv("assetId", meta ? meta->id : 0u).endObject();
        }
        w.endArray();
        // Camera + navigation gizmo (view-space axes).
        const auto& cam = session_.viewport().camera();
        w.key("camera").beginObject();
        w.kv("yaw", cam.yaw()).kv("pitch", cam.pitch()).kv("distance", cam.distance()).kv("ortho", cam.orthographic());
        w.key("target").vec3(cam.target());
        Mat4 v = cam.view();
        w.key("axes").beginArray();
        for (int i = 0; i < 3; ++i) w.vec3(Vec3(v.m[i][0], v.m[i][1], v.m[i][2]));
        w.endArray();
        w.endObject();
        w.key("display").beginObject();
        w.kv("grid", session_.viewport().display().showGrid).kv("gizmos", session_.viewport().display().showGizmos);
        w.endObject();
        // Project.
        w.key("project").beginObject();
        writeSettings(w);
        w.key("recent").beginArray();
        for (const auto& r : recent_) w.value(r);
        w.endArray();
        w.endObject();
        // Node catalog (Create New Node dialog).
        w.key("nodeTypes").beginArray();
        for (const auto& t : nodeTypes())
            w.beginObject().kv("type", t.type).kv("base", t.base).kv("category", t.category)
                .kv("group", nodeTypeGroup(t.type)).kv("description", t.description).endObject();
        w.endArray();
        w.key("meshes").beginArray();
        for (const auto& n : primitiveMeshNames()) w.value(n);
        w.endArray();
        // Stats / debugger.
        w.key("stats").beginObject();
        w.kv("nodes", static_cast<unsigned long long>(nodes_.size())).kv("draws", drawCount()).kv("fps", fps_);
        w.kv("bodies", runWorld_ ? static_cast<unsigned long long>(runWorld_->bodyCount()) : 0ull);
        w.kv("scripts", int(runScripts_.size())).kv("undo", static_cast<unsigned long long>(scene_.undoCount()));
        w.endObject();
        w.kv("profiler", session_.formatProfiler());
        w.kv("physicsDebug", runWorld_ ? runWorld_->backend().displayName() + ", bodies: " + std::to_string(runWorld_->bodyCount()) : std::string("not running"));
        w.key("physicsBackends").beginArray();
        for (const auto& b : physics::PhysicsWorld::availableBackends())
            w.beginObject().kv("id", b.id).kv("name", b.displayName).kv("description", b.description).endObject();
        w.endArray();
        w.kv("physicsBackendDefault", physics::PhysicsWorld::defaultBackend());
        w.kv("physicsBackendActive", runWorld_ ? std::string(runWorld_->backend().id()) : std::string());
        w.key("environment").raw(env_.toJson());
        w.key("giSummary").beginObject()
         .kv("baked", giSummary_.baked).kv("bounces", giSummary_.bounces).kv("sampleCount", giSummary_.sampleCount)
         .kv("indirectEnergy", giSummary_.totalIndirectEnergy);
        w.key("skyAverage").vec3(giSummary_.skyAverageRadiance);
        w.key("groundBounce").vec3(giSummary_.groundBounceRadiance);
        w.endObject();
        w.key("materials").beginArray();
        for (const auto& m : materials_) w.raw(m.toJson());
        w.endArray();
        w.kv("activeMaterialId", activeMaterialId_);
        w.key("materialPatterns").beginArray();
        for (const auto& pn : LayeredMaterial::patternNames()) w.value(pn);
        w.endArray();
        w.key("materialPresets").beginArray();
        for (const auto& pn : LayeredMaterial::presetNames()) w.value(pn);
        w.endArray();
        w.key("materialMasks").beginArray();
        for (int mk = 0; mk <= int(MaterialMaskType::Height); ++mk) w.value(maskTypeName(MaterialMaskType(mk)));
        w.endArray();
        w.endObject();
        return w.str();
    }

    // ---- test / bridge accessors ---------------------------------------------------
    Scene& scene() { return scene_; }
    EditorSession& session() { return session_; }
    Entity entityOf(std::uint64_t uid) const {
        auto it = uidToEntity_.find(uid);
        return it == uidToEntity_.end() ? nullEntity : it->second;
    }
    std::uint64_t uidOf(const Entity& e) const {
        auto it = nodes_.find(e);
        return it == nodes_.end() ? 0 : it->second.uid;
    }
    const NodeData* nodeData(std::uint64_t uid) const {
        auto it = nodes_.find(entityOf(uid));
        return it == nodes_.end() ? nullptr : &it->second;
    }
    std::uint64_t selection() const { return selectedUid_; }

    // ---- panel layout (PanelLayout / SessionSerializer from Studio.h) --------
    // Dock zones the web editor shell renders. Panels whose dock is empty
    // (the native Studio panels such as "flow" or "cvars") are kept in the
    // layout but not shown by the web shell.
    static bool isWebDock(const std::string& d) { return d == "left" || d == "right" || d == "bottom" || d == "float"; }
    std::string layoutJson() const { return session_.layout().serialize(); }
    // Replaces the layout (e.g. restored from browser storage). Unknown or
    // missing web panels are re-added with their default dock.
    bool setLayoutJson(const std::string& text) {
        bool ok = session_.layout().deserialize(text);
        ensureWebPanels();
        bump();
        return ok;
    }
    void resetLayout() {
        session_.layout() = PanelLayout();
        ensureWebPanels();
    }
    // Full SessionSerializer output (layout + selection + play state).
    std::string sessionJson() const { return session_.serialize(); }

    // ---- picking --------------------------------------------------------------
    // Node id under viewport pixel (x, y) of the last render size, 0 if none.
    // Pure query: selection is not changed (pointer() does that on click).
    std::uint64_t pickAt(float x, float y) {
        Entity e = session_.viewport().pickEntityAt(x, y);
        return e.isValid() ? uidOf(e) : 0;
    }
    const std::map<std::string, FileEntry>& files() const { return files_; }
    std::string sceneJson() const {
        JsonWriter w;
        w.beginObject();
        w.kv("format", "fm-scene").kv("version", 1).kv("engine", kEditorVersion);
        w.key("nodes").beginArray();
        HierarchyView hv(&scene_);
        hv.setOrderKey([this](const Entity& e) { auto it = nodes_.find(e); return it == nodes_.end() ? 0ull : static_cast<unsigned long long>(it->second.uid); });
        for (const auto& f : hv.flatList()) {
            auto it = nodes_.find(f.entity);
            if (it == nodes_.end()) continue;
            const Transform& t = scene_.getTransform(f.entity);
            Entity p = scene_.getHierarchy(f.entity).parent;
            w.beginObject();
            w.kv("name", f.name).kv("parent", static_cast<unsigned long long>(p.isValid() && scene_.isAlive(p) ? uidOf(p) : 0));
            w.key("position").vec3(t.position);
            w.key("rotation").beginArray().value(t.rotation.x).value(t.rotation.y).value(t.rotation.z).value(t.rotation.w).endArray();
            w.key("scale").vec3(t.scale);
            w.key("data");
            it->second.write(w);
            w.endObject();
        }
        w.endArray();
        w.endObject();
        return w.str();
    }

private:
    enum class PlayState { Stopped, Playing, Paused };
    enum class Drag { None, Click, Orbit, Pan, Gizmo };

    struct ProjectSettings {
        std::string name = "New Project";
        std::string mainScene;
        float gravity = 9.8f;
        int physicsFps = 60;
        // physics::PhysicsWorld backend id. Projects saved before this setting
        // existed load as "fm" (what they always ran on). New projects get
        // physics::PhysicsWorld::defaultBackend().
        std::string physicsBackend = "fm";
        Vec3 clearColor{0.17f, 0.18f, 0.21f};
    };

    // Runtime script binding for one node.
    class RuntimeHost : public ScriptHost {
    public:
        RuntimeHost(WebEditorHost& ed, std::uint64_t self) : ed_(ed), self_(self) {}
        bool createNode(const std::string& name) override {
            Entity e = ed_.runtimeCreateNode(name);
            if (!e.isValid()) return false;
            aliases_[name] = ed_.uidOf(e);
            return true;
        }
        bool getNode(const std::string& name) override { return resolve(name).isValid(); }
        void setProperty(const std::string& node, const std::string& prop, const Vec3& v) override {
            Entity e = resolve(node);
            if (!e.isValid()) return;
            ed_.runtimeSetProperty(e, prop, v);
        }
        void print(const std::string& line) override {
            const NodeData* d = ed_.nodeData(self_);
            ed_.log("info", "script", (d ? ed_.scene_.getName(ed_.entityOf(self_)) : std::string("?")) + ": " + line);
        }
        Entity resolve(const std::string& name) const {
            auto a = aliases_.find(name);
            if (a != aliases_.end()) { Entity e = ed_.entityOf(a->second); if (e.isValid()) return e; }
            if (name == "self") return ed_.entityOf(self_);
            return ed_.scene_.hasName(name) ? ed_.scene_.getEntityByName(name) : nullEntity;
        }

    private:
        WebEditorHost& ed_;
        std::uint64_t self_;
        std::unordered_map<std::string, std::uint64_t> aliases_;
    };

    struct RunScript {
        std::uint64_t uid = 0;
        std::unique_ptr<ScriptInterpreter> interp;
        std::unique_ptr<RuntimeHost> host;
        bool failed = false;
        bool hasUpdate = false;
    };

    struct PlayBackup {
        Transform transform;
        NodeData data;
        bool visible = true;
    };

    // ---- core state ----
    Scene scene_;
    PhysicsWorld editWorld_;
    EditorSession session_;
    std::unordered_map<Entity, NodeData, EntityHash> nodes_;
    std::unordered_map<std::uint64_t, Entity> uidToEntity_;
    std::uint64_t nextUid_ = 1;
    std::uint64_t selectedUid_ = 0;
    std::string selectedFile_;
    std::map<std::uint64_t, std::vector<ScriptError>> scriptErrors_;

    // project / files
    ProjectSettings settings_;
    std::map<std::string, FileEntry> files_;
    std::set<std::string> dirs_;
    std::map<std::string, std::uint32_t> registry_;  // path -> asset id
    std::vector<std::string> recent_;
    std::string scenePath_;
    bool dirty_ = false;

    // editor state
    std::string mode_ = "3d";
    std::string tool_ = "select";
    bool localSpace_ = false;
    bool snap_ = false;
    float snapTranslate_ = 1.0f, snapRotate_ = 15.0f, snapScale_ = 0.1f;
    struct SavedCam { float yaw = 0.7f, pitch = 0.45f, distance = 12.0f; Vec3 target{0, 0, 0}; bool ortho = false; };
    SavedCam saved3d_, saved2d_{0.0f, 0.0f, 12.0f, Vec3(0, 0, 0), true};
    int vw_ = 1280, vh_ = 720;

    // pointer / gizmo
    Drag drag_ = Drag::None;
    float downX_ = 0, downY_ = 0, lastX_ = 0, lastY_ = 0;
    int hoverAxis_ = -1;
    int dragAxis_ = -1;
    std::uint64_t dragUid_ = 0;
    Transform dragBefore_;
    Vec3 dragOrigin_;
    Quat dragWorldRot_ = Quat::identity();
    Vec3 dragAxisDir_{1, 0, 0};
    Ray dragStartRay_;

    // run
    PlayState playState_ = PlayState::Stopped;
    std::unique_ptr<physics::PhysicsWorld> runWorld_;
    std::unordered_map<std::uint64_t, std::uint32_t> runBodies_;     // uid -> body
    std::unordered_map<std::uint32_t, std::uint64_t> runBodyOwner_;  // body -> uid
    std::unordered_map<std::uint64_t, Vec3> runVelocity_;            // non-body velocity
    std::vector<RunScript> runScripts_;
    std::unordered_map<std::uint64_t, PlayBackup> playBackup_;
    std::vector<std::uint64_t> runCreated_;
    float runTime_ = 0.0f, physicsAccum_ = 0.0f;
    std::set<int> keys_;
    FlowDocument flow_;
    struct RunFlow {
        std::uint64_t uid = 0;
        std::string path;
        FlowGraph graph;
        FlowExecutor exec;
        FlowContext ctx;
        std::unique_ptr<FlowHost> host;
        bool failed = false;
    };
    std::vector<std::unique_ptr<RunFlow>> runFlows_;
    float fps_ = 0.0f, fpsAccum_ = 0.0f;
    int fpsFrames_ = 0;

    // logging / versions
    std::deque<LogLine> log_;
    std::uint64_t logSeq_ = 0, drained_ = 0;
    std::uint64_t stateVersion_ = 1;

    // render
    std::vector<PrimitiveMeshData> meshes_;
    float camera_[kCameraFloats] = {};
    std::vector<float> draws_, lines_, overlay_, particles_;

    // FluidVolume3D runtimes (engine/rendering/SPHFluid3D.h), keyed by node uid.
    struct FluidRuntime {
        sph::Simulation sim;
        FluidProps props;
        float stepMs = 0.0f;
    };
    std::map<std::uint64_t, FluidRuntime> fluids_;

    // Generated (per-node, C++-built) meshes live in mesh-library slots after
    // the static primitives; each slot has a revision so the renderer only
    // re-uploads what changed (fm_editor_mesh_revision / _library_revision).
    std::vector<std::uint32_t> meshRev_;
    std::vector<int> freeMeshSlots_;
    std::uint32_t meshLibRev_ = 1;
    struct GenPart { int slot = -1; Vec3 color{0.8f, 0.8f, 0.8f}; float shading = 0.0f; };  // shading: 0 lit, 2 water
    std::map<std::uint64_t, std::vector<GenPart>> genParts_;

    std::map<std::uint64_t, OceanRuntime> oceans_;

    // world environment + layered material library
    WorldEnvironmentSettings env_;
    GIKernelSummary giSummary_;
    std::vector<LayeredMaterial> materials_;
    std::string activeMaterialId_ = "mat_standard";

    void initDefaultMaterials() {
        materials_.clear();
        auto addP = [&](const char* id, const char* preset) {
            LayeredMaterial m;
            m.id = id;
            m.applyPreset(preset);
            materials_.push_back(std::move(m));
        };
        addP("mat_standard", "clean_pbr");
        addP("mat_brick", "mossy_brick");
        addP("mat_steel", "brushed_steel");
        addP("mat_wood", "aged_wood");
        addP("mat_rock", "volcanic_rock");
        addP("mat_painted", "painted_metal");
        activeMaterialId_ = "mat_brick";
    }

    void touchMaterial(LayeredMaterial& m) { ++m.version; dirty_ = true; }
    // Resolves the target layer of a mat.layer.* command: "layerId" or 0-based "index"/"from".
    static MaterialLayer* layerFromArgs(LayeredMaterial& m, const Args& a) {
        if (a.has("layerId")) return m.findLayer(a.str("layerId"));
        const char* key = a.has("index") ? "index" : (a.has("from") ? "from" : nullptr);
        if (!key) return nullptr;
        double d = a.num(key, -1.0);
        if (!(d >= 0.0) || d >= double(m.layerCount())) return nullptr;
        return &m.layers()[std::size_t(d)];
    }
    // Applies layer fields; accepts the C++ names and the editor aliases
    // (color -> baseColor, scale -> uvScale, enabled -> visible, blend -> blendMode).
    static void applyLayerPatch(MaterialLayer& l, const Args& p) {
        auto f = [&](const char* k, float& dst, float lo, float hi) {
            if (p.has(k)) dst = fm::clamp(float(p.num(k, dst)), lo, hi);
        };
        auto color = [&](const char* k, Vec4& dst) {
            Vec3 c;
            if (p.vec3(k, c)) dst = Vec4(fm::clamp(c.x, 0.0f, 1.0f), fm::clamp(c.y, 0.0f, 1.0f), fm::clamp(c.z, 0.0f, 1.0f), 1.0f);
        };
        if (p.has("name")) { std::string n = p.str("name"); if (!n.empty()) l.name = n; }
        if (p.has("pattern")) l.pattern = LayeredMaterial::canonicalPattern(p.str("pattern"));
        if (p.has("visible")) l.visible = p.boolean("visible", true);
        if (p.has("enabled")) l.visible = p.boolean("enabled", true);
        if (p.has("blendMode")) l.blendMode = blendModeFromName(p.str("blendMode"));
        if (p.has("blend")) l.blendMode = blendModeFromName(p.str("blend"));
        if (p.has("maskType")) l.maskType = maskTypeFromName(p.str("maskType"));
        if (p.has("maskInvert")) l.maskInvert = p.boolean("maskInvert", false);
        f("opacity", l.opacity, 0.0f, 1.0f);
        f("metallic", l.metallic, 0.0f, 1.0f);
        f("roughness", l.roughness, 0.0f, 1.0f);
        f("height", l.height, 0.0f, 1.0f);
        f("ao", l.ao, 0.0f, 1.0f);
        f("normalStrength", l.normalStrength, 0.0f, 8.0f);
        f("uvScale", l.uvScale, 0.1f, 64.0f);
        f("scale", l.uvScale, 0.1f, 64.0f);
        f("uvRotationDeg", l.uvRotationDeg, -360.0f, 360.0f);
        f("maskThreshold", l.maskThreshold, 0.0f, 1.0f);
        f("maskContrast", l.maskContrast, 0.0f, 16.0f);
        f("variation", l.variation, 0.0f, 1.0f);
        if (p.has("seed")) l.seed = std::uint32_t(std::max(0.0, p.num("seed", 42)));
        if (p.has("octaves")) l.octaves = std::max(1, std::min(8, int(p.num("octaves", 4))));
        color("baseColor", l.baseColor);
        color("color", l.baseColor);
        color("accentColor", l.accentColor);
    }
    // Exact lookup: an unknown id is an error for the caller, never a silent fallback.
    LayeredMaterial* findMaterial(const std::string& mid) {
        for (auto& m : materials_) if (m.id == mid) return &m;
        return nullptr;
    }

    void syncEnvToWorldNodes() {
        forEachNode([&](const Entity&, NodeData& nd) {
            if (nd.type == "WorldEnvironment" || nd.type == "ProceduralSkyNode" || nd.type == "WeatherEnvironment") {
                nd.skyPreset = env_.skyPreset;
                nd.sunElevation = env_.sunElevation;
                nd.bloomIntensity = env_.bloomIntensity;
                nd.exposure = env_.exposure;
                nd.fogDensity = env_.fogDensity;
            }
        });
    }

    void syncSunToDirectionalLights() {
        Vec3 eul = env_.directionalLightEulerDeg();
        forEachNode([&](const Entity& ent, NodeData& nd) {
            if (nd.type == "DirectionalLight3D") {
                nd.color = env_.sunColor;
                nd.energy = env_.sunEnergy;
                scene_.getTransform(ent).rotation = quatFromEulerYXZ(eul);
            }
        });
    }

    void bump() { ++stateVersion_; }

    // Registers the web shell's panels in PanelLayout with Godot-like
    // default docks, without touching panels the user already placed.
    void ensureWebPanels() {
        struct Spec { const char* name; const char* display; const char* dock; };
        static const Spec kSpecs[] = {
            {"hierarchy", "Scene", "left"},  {"assets", "FileSystem", "left"},
            {"inspector", "Inspector", "right"}, {"environment", "Environment", "right"}, {"node", "Node", "right"}, {"history", "History", "right"},
            {"output", "Output", "bottom"},  {"debugger", "Debugger", "bottom"}, {"profiler", "Profiler", "bottom"},
        };
        PanelLayout& L = session_.layout();
        for (const Spec& sp : kSpecs) {
            if (!L.findPanel(sp.name)) L.addPanel({sp.name, sp.display}, L.panelCount());
            PanelLayout::PanelEntry* e = L.findPanel(sp.name);
            e->id.displayName = sp.display;
            if (isWebDock(e->dock)) continue;
            // Not placed yet: append to its default dock in spec order (tab
            // order), without stealing the front tab of that dock.
            L.movePanelToDock(sp.name, sp.dock, -1);
            L.findPanel(sp.name)->active = false;
        }
        static const std::pair<const char*, float> kSizes[] = {{"left", 260.0f}, {"right", 310.0f}, {"bottom", 190.0f}};
        for (const auto& [zone, size] : kSizes)
            if (!L.docks().count(zone)) L.setDockSize(zone, size);
        for (const char* zone : {"left", "right", "bottom", "float"}) {
            // Exactly one active tab per zone.
            bool seen = false;
            for (auto& p : L.panels()) {
                if (p.dock != zone) continue;
                if (p.active && seen) p.active = false;
                if (p.active) seen = true;
            }
            L.ensureActive(zone);
        }
    }

    // ---- node bookkeeping ----
    void bindNode(const Entity& e, const NodeData& d) {
        nodes_[e] = d;
        uidToEntity_[d.uid] = e;
        if (d.uid >= nextUid_) nextUid_ = d.uid + 1;
    }
    template <class Fn> void forEachNode(Fn fn) {
        for (auto& [e, d] : nodes_)
            if (scene_.isAlive(e)) fn(e, d);
    }
    Entity selectedEntity() const { return selectedUid_ ? entityOf(selectedUid_) : nullEntity; }
    void select(std::uint64_t uid) {
        Entity e = entityOf(uid);
        selectedUid_ = e.isValid() ? uid : 0;
        if (e.isValid()) session_.selectEntity(e); else session_.clearSelection();
        if (e.isValid()) selectedFile_.clear();
        hoverAxis_ = -1;
    }
    bool effectiveVisible(const Entity& e) const {
        Entity cur = e;
        for (int guard = 0; guard < 4096 && cur.isValid() && scene_.isAlive(cur); ++guard) {
            auto it = nodes_.find(cur);
            if (it != nodes_.end() && !it->second.visible) return false;
            cur = scene_.getHierarchy(cur).parent;
        }
        return true;
    }
    bool pickBounds(const Entity& e, Vec3& mn, Vec3& mx) const {
        auto it = nodes_.find(e);
        if (it == nodes_.end() || !effectiveVisible(e)) return false;
        const NodeData& d = it->second;
        if (mode_ == "2d" && !nodeTypeIs(d.type, "Node2D")) return false;
        if (mode_ == "3d" && nodeTypeIs(d.type, "Node2D")) return false;
        int mid = primitiveMeshIndex(d.mesh);
        if (mid >= 0) {
            mn = meshes_[mid].boundsMin;
            mx = meshes_[mid].boundsMax;
            const float pad = 0.02f;  // planes / quads have zero thickness
            mn = mn - Vec3(pad, pad, pad);
            mx = mx + Vec3(pad, pad, pad);
            return true;
        }
        if (d.type == "Node") return false;
        mn = Vec3(-0.25f, -0.25f, -0.25f);
        mx = Vec3(0.25f, 0.25f, 0.25f);
        return true;
    }
    Entity activeCamera() {
        Entity found = nullEntity;
        std::uint64_t best = ~0ull;
        forEachNode([&](const Entity& e, const NodeData& d) {
            if (d.type == "Camera3D" && effectiveVisible(e) && d.uid < best) { best = d.uid; found = e; }
        });
        return found;
    }
    std::string sceneTitle() const {
        if (!scenePath_.empty()) {
            auto slash = scenePath_.find_last_of('/');
            return slash == std::string::npos ? scenePath_ : scenePath_.substr(slash + 1);
        }
        HierarchyView hv(&scene_);
        auto tree = hv.buildTree();
        if (tree.empty()) return "[empty]";
        return tree[0].name.empty() ? std::string("[unsaved]") : tree[0].name;
    }

    void clearScene() {
        selectedUid_ = 0;
        session_.clearSelection();
        std::vector<Entity> all;
        scene_.forEachEntity([&](const Entity& e, const Transform&) { all.push_back(e); });
        for (const Entity& e : all) scene_.destroyEntity(e);
        scene_.clearUndo();
        scene_.clearRedo();
        nodes_.clear();
        uidToEntity_.clear();
        scriptErrors_.clear();
    }

    // ---- files ----
    static bool validPath(const std::string& p) {
        if (p.rfind("res://", 0) != 0 || p.size() > 512) return false;
        if (p.find("..") != std::string::npos || p.find('\\') != std::string::npos) return false;
        for (unsigned char c : p) if (c < 0x20) return false;
        return true;
    }
    static AssetType typeForPath(const std::string& p) {
        auto dot = p.find_last_of('.');
        std::string ext = dot == std::string::npos ? "" : p.substr(dot + 1);
        for (auto& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (ext == "fm" || ext == "tscn" || ext == "scn") return AssetType::Scene;
        if (ext == "fms" || ext == "gd") return AssetType::ScriptProgram;
        if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "webp" || ext == "svg") return AssetType::Texture;
        if (ext == "wav" || ext == "ogg" || ext == "mp3") return AssetType::AudioClip;
        if (ext == "flow") return AssetType::FlowGraph;
        if (ext == "mat" || ext == "tres") return AssetType::Material;
        if (ext == "glsl" || ext == "wgsl" || ext == "gdshader") return AssetType::Shader;
        if (ext == "bin") return AssetType::Buffer;
        return AssetType::Custom;
    }
    const AssetMeta* registryMeta(const std::string& path) {
        auto it = registry_.find(path);
        return it == registry_.end() ? nullptr : session_.assetRegistry().findById(it->second);
    }
    void ensureDirs(const std::string& path) {
        std::size_t pos = 6;  // after res://
        while ((pos = path.find('/', pos)) != std::string::npos) {
            dirs_.insert(path.substr(0, pos + 1));
            ++pos;
        }
    }
    void writeFile(const std::string& path, const std::string& data, bool binary) {
        files_[path] = FileEntry{data, binary};
        ensureDirs(path);
        auto& reg = session_.assetRegistry();
        auto it = registry_.find(path);
        if (it != registry_.end()) reg.unregisterAsset(it->second);
        registry_[path] = session_.assetBrowser().pipeline().import(path, typeForPath(path), data.size(), path,
                                                                     binary ? "binary" : "text");
    }
    bool removeFile(const std::string& path) {
        auto it = files_.find(path);
        if (it == files_.end()) return false;
        files_.erase(it);
        auto r = registry_.find(path);
        if (r != registry_.end()) {
            session_.assetRegistry().unregisterAsset(r->second);
            registry_.erase(r);
        }
        return true;
    }
    void touchRecent(const std::string& path) {
        recent_.erase(std::remove(recent_.begin(), recent_.end(), path), recent_.end());
        recent_.insert(recent_.begin(), path);
        if (recent_.size() > 10) recent_.resize(10);
    }

    void writeSettings(JsonWriter& w) const {
        w.kv("name", settings_.name);
        w.key("settings").beginObject();
        w.kv("application/config/name", settings_.name).kv("application/run/main_scene", settings_.mainScene);
        w.kv("physics/3d/default_gravity", settings_.gravity).kv("physics/common/physics_ticks_per_second", settings_.physicsFps);
        w.kv("physics/3d/backend", settings_.physicsBackend);
        w.key("rendering/environment/default_clear_color").vec3(settings_.clearColor);
        w.endObject();
    }
    void readSettings(const JsonValue& root) {
        if (auto* n = root.find("name")) if (n->type() == JsonValue::Type::String) settings_.name = n->asString();
        auto* s = root.find("settings");
        if (!s || s->type() != JsonValue::Type::Object) return;
        for (const auto& [k, v] : s->asObject()) {
            std::string err;
            if (k == "physics/3d/backend" && v.type() == JsonValue::Type::String &&
                !physics::PhysicsWorld::isAvailable(v.asString() == "fm-ref" ? "fm" : v.asString())) {
                // Keep the project's choice instead of silently switching solvers
                // (saving must not rewrite it). Run reports that it is missing.
                settings_.physicsBackend = v.asString();
                log("warning", "physics", "project uses physics backend '" + v.asString() +
                    "', which is not compiled into this build; Run will fail until another backend is chosen in Project Settings");
                continue;
            }
            setSetting(k, v, err);
        }
    }
    bool setSetting(const std::string& key, const JsonValue& v, std::string& err) {
        auto number = [&](double lo, double hi, double& out) {
            if (v.type() != JsonValue::Type::Number || !std::isfinite(v.asNumber())) { err = key + " expects a number"; return false; }
            if (v.asNumber() < lo || v.asNumber() > hi) { err = key + " out of range"; return false; }
            out = v.asNumber();
            return true;
        };
        if (key == "application/config/name") {
            if (v.type() != JsonValue::Type::String || v.asString().empty()) { err = "project name must be a non-empty string"; return false; }
            settings_.name = v.asString();
            return true;
        }
        if (key == "application/run/main_scene") {
            if (v.type() != JsonValue::Type::String) { err = "main scene must be a res:// path"; return false; }
            if (!v.asString().empty() && !validPath(v.asString())) { err = "main scene must be a res:// path"; return false; }
            settings_.mainScene = v.asString();
            return true;
        }
        double d = 0;
        if (key == "physics/3d/default_gravity") { if (!number(-1000, 1000, d)) return false; settings_.gravity = float(d); return true; }
        if (key == "physics/common/physics_ticks_per_second") { if (!number(10, 240, d)) return false; settings_.physicsFps = int(d); return true; }
        if (key == "physics/3d/backend") {
            if (v.type() != JsonValue::Type::String) { err = key + " expects a backend id string"; return false; }
            std::string id = v.asString();
            if (id == "fm-ref") id = "fm";  // id used by older web UIs
            if (!physics::PhysicsWorld::isAvailable(id)) {
                std::string list;
                for (const auto& b : physics::PhysicsWorld::availableBackends()) list += (list.empty() ? "" : ", ") + b.id;
                err = "physics backend '" + v.asString() + "' is not available in this build (available: " + list + ")";
                return false;
            }
            if (id != settings_.physicsBackend && playState_ != PlayState::Stopped)
                log("info", "physics", "physics backend '" + id + "' takes effect the next time the scene is run");
            settings_.physicsBackend = id;
            return true;
        }
        if (key == "rendering/environment/default_clear_color") {
            if (v.type() != JsonValue::Type::Array || v.asArray().size() < 3) { err = key + " expects [r,g,b]"; return false; }
            const auto& a = v.asArray();
            settings_.clearColor = Vec3(float(a[0].asNumber()), float(a[1].asNumber()), float(a[2].asNumber()));
            return true;
        }
        err = "unknown project setting '" + key + "'";
        return false;
    }

    // ---- scene load ----
    bool loadSceneJson(const std::string& json, std::string& err) {
        JsonValue root;
        if (!parseJson(json, root) || root.type() != JsonValue::Type::Object) { err = "scene: payload is not valid JSON"; return false; }
        auto* fmt = root.find("format");
        if (!fmt || fmt->type() != JsonValue::Type::String || fmt->asString() != "fm-scene") { err = "scene: missing \"format\": \"fm-scene\""; return false; }
        auto* list = root.find("nodes");
        if (!list || list->type() != JsonValue::Type::Array) { err = "scene: missing \"nodes\" array"; return false; }
        stopGame();
        clearScene();
        std::unordered_map<std::uint64_t, Entity> made;
        std::vector<std::pair<Entity, std::uint64_t>> parents;
        for (const auto& n : list->asArray()) {
            if (n.type() != JsonValue::Type::Object) continue;
            NodeData d;
            if (auto* x = n.find("data")) NodeData::fromValue(*x, d);
            if (d.uid == 0 || uidToEntity_.count(d.uid)) d.uid = nextUid_++;
            Entity e = scene_.createEntity();
            std::string name;
            if (auto* x = n.find("name")) if (x->type() == JsonValue::Type::String) name = x->asString();
            name = session_.hierarchyEditor().uniqueName(name.empty() ? d.type : name);
            scene_.setName(e, name);
            Transform t;
            auto vec = [&](const char* k, Vec3& out) {
                auto* x = n.find(k);
                if (x && x->type() == JsonValue::Type::Array && x->asArray().size() >= 3)
                    out = Vec3(float(x->asArray()[0].asNumber()), float(x->asArray()[1].asNumber()), float(x->asArray()[2].asNumber()));
            };
            vec("position", t.position);
            vec("scale", t.scale);
            if (auto* x = n.find("rotation"))
                if (x->type() == JsonValue::Type::Array && x->asArray().size() >= 4) {
                    const auto& a = x->asArray();
                    t.rotation = Quat(float(a[0].asNumber()), float(a[1].asNumber()), float(a[2].asNumber()), float(a[3].asNumber())).normalized();
                }
            scene_.getTransform(e) = t;
            bindNode(e, d);
            made[d.uid] = e;
            std::uint64_t parent = 0;
            if (auto* x = n.find("parent")) if (x->type() == JsonValue::Type::Number && x->asNumber() > 0) parent = std::uint64_t(x->asNumber());
            parents.push_back({e, parent});
        }
        for (const auto& [e, p] : parents) {
            auto it = made.find(p);
            if (p && it != made.end() && it->second != e) scene_.getHierarchy(e).parent = it->second;
        }
        // Break any parent cycle from a hand-edited file.
        for (const auto& [e, p] : parents) {
            (void)p;
            Entity cur = scene_.getHierarchy(e).parent;
            for (int guard = 0; guard < 4096 && cur.isValid(); ++guard) {
                if (cur == e) { scene_.getHierarchy(e).parent = nullEntity; break; }
                cur = scene_.getHierarchy(cur).parent;
            }
        }
        for (auto& [e, d] : nodes_) if (!d.script.empty()) compileNodeScript(d.uid, d.script);
        return true;
    }
    bool openScene(const std::string& path, std::string& err) {
        auto it = files_.find(path);
        if (it == files_.end()) { err = "file not found: " + path; return false; }
        std::string payload;
        if (!unpackContainer(it->second.data, kSceneMagic, path.c_str(), payload, err)) return false;
        if (!loadSceneJson(payload, err)) { err = path + ": " + err; return false; }
        scenePath_ = path;
        touchRecent(path);
        dirty_ = false;
        log("info", "editor", "opened " + path);
        return true;
    }

    // ---- scripts ----
    void compileNodeScript(std::uint64_t uid, const std::string& src) {
        auto& si = session_.scriptInspector();
        std::vector<ScriptError> errs;
        if (!src.empty() && !si.compile(src))
            for (const auto& e : si.errorList()) errs.push_back({e.line, e.message});
        scriptErrors_[uid] = errs;
    }

    // ---- inspector ----
    void writeInspector(JsonWriter& w) {
        w.key("inspector");
        Entity e = selectedEntity();
        if (!e.isValid()) {
            if (!selectedFile_.empty() && files_.count(selectedFile_)) {
                const AssetMeta* meta = registryMeta(selectedFile_);
                w.beginObject().kv("kind", "file").kv("path", selectedFile_);
                w.kv("size", static_cast<unsigned long long>(files_[selectedFile_].data.size()));
                w.kv("type", meta ? assetTypeName(meta->type) : std::string("Unknown"));
                w.kv("refCount", meta ? meta->refCount : 0).kv("assetId", meta ? meta->id : 0u);
                bool text = !files_[selectedFile_].binary;
                w.kv("text", text && files_[selectedFile_].data.size() < 200000 ? files_[selectedFile_].data : std::string());
                w.endObject();
            } else {
                w.null();
            }
            return;
        }
        const NodeData& d = nodes_[e];
        const Transform& t = scene_.getTransform(e);
        w.beginObject();
        w.kv("kind", "node").kv("id", static_cast<unsigned long long>(d.uid)).kv("name", scene_.getName(e)).kv("type", d.type);
        w.key("inherits").beginArray();
        for (const NodeTypeInfo* i = findNodeType(d.type); i; i = (*i->base ? findNodeType(i->base) : nullptr)) w.value(i->type);
        w.endArray();
        w.kv("visible", d.visible);
        w.key("position").vec3(t.position);
        w.key("rotation").vec3(eulerYXZFromQuat(t.rotation));
        w.key("scale").vec3(t.scale);
        w.kv("mesh", d.mesh);
        w.key("color").vec3(d.color);
        w.kv("body", d.body).kv("mass", d.mass).kv("restitution", d.restitution).kv("friction", d.friction);
        w.kv("fov", d.fov).kv("energy", d.energy);
        w.kv("skyPreset", d.skyPreset).kv("sunElevation", d.sunElevation).kv("bloomIntensity", d.bloomIntensity)
         .kv("exposure", d.exposure).kv("fogDensity", d.fogDensity).kv("materialId", d.materialId);
        if (d.type == "Water3D") {
            w.key("water");
            d.water.write(w);
            auto it = oceans_.find(d.uid);
            w.key("waterStats").beginObject();
            if (it != oceans_.end()) w.kv("time", it->second.ocean.time()).kv("stepMs", it->second.stepMs).kv("vertices", int(meshes_[std::size_t(it->second.slot)].vertexCount()));
            w.endObject();
        }
        if (d.type == "FluidVolume3D") {
            w.key("fluid");
            d.fluid.write(w);
            auto it = fluids_.find(d.uid);
            w.key("fluidStats").beginObject();
            if (it != fluids_.end() && it->second.sim.initialised()) {
                const auto& st = it->second.sim.lastStats();
                w.kv("particles", int(it->second.sim.particleCount())).kv("foam", st.foamCount).kv("averageDensity", st.averageDensity)
                 .kv("maxSpeed", st.maxSpeed).kv("stepMs", it->second.stepMs).kv("time", it->second.sim.time())
                 .kv("frames", static_cast<unsigned long long>(it->second.sim.frame()));
            } else {
                w.kv("particles", 0).kv("foam", 0);
            }
            w.endObject();
        }
        w.kv("script", d.script);
        w.kv("flow", d.flow);
        w.key("scriptErrors").beginArray();
        for (const auto& er : scriptErrors_[d.uid]) w.beginObject().kv("line", static_cast<unsigned long long>(er.line)).kv("message", er.message).endObject();
        w.endArray();
        if (!d.script.empty()) {
            auto& si = session_.scriptInspector();
            si.compile(d.script);
            w.key("scriptStats").beginObject().kv("functions", int(si.listFunctions().size())).kv("compiled", !si.hasErrors()).endObject();
        }
        w.key("groups").beginArray();
        for (const auto& g : d.groups) w.value(g);
        w.endArray();
        w.key("signals").beginArray();
        for (const auto& s : nodeSignals(d.type)) w.value(s);
        w.endArray();
        w.key("connections").beginArray();
        for (const auto& c : d.connections) {
            Entity te = entityOf(c.target);
            w.beginObject().kv("signal", c.signal).kv("target", static_cast<unsigned long long>(c.target));
            w.kv("targetName", te.isValid() ? scene_.getName(te) : std::string("<missing>")).kv("method", c.method).endObject();
        }
        w.endArray();
        // Runtime physics state (PhysicsInspector-style) while playing.
        auto b = runBodies_.find(d.uid);
        if (runWorld_ && b != runBodies_.end()) {
            physics::BodyState rb;
            if (runWorld_->backend().getState(b->second, rb)) {
                w.key("runtime").beginObject();
                w.kv("body", static_cast<unsigned long long>(b->second));
                w.kv("backend", std::string(runWorld_->backend().id()));
                w.key("velocity").vec3(rb.linearVelocity);
                w.key("angularVelocity").vec3(rb.angularVelocity);
                w.kv("sleeping", rb.sleeping);
                w.endObject();
            }
        }
        w.endObject();
    }

    // ---- command dispatch ----
    static const std::vector<std::array<const char*, 3>>& editorCommands() {
        static const std::vector<std::array<const char*, 3>> cmds = {
            {"scene.new", "New Scene", "Scene"},            {"scene.save", "Save Scene", "Scene"},
            {"scene.save_as", "Save Scene As...", "Scene"}, {"scene.open", "Open Scene", "Scene"},
            {"scene.close", "Close Scene", "Scene"},        {"scene.create_root", "Create Root Node", "Scene"},
            {"node.create", "Add Child Node", "Scene"},     {"node.delete", "Delete Node", "Scene"},
            {"node.rename", "Rename Node", "Scene"},        {"node.reparent", "Reparent Node", "Scene"},
            {"node.duplicate", "Duplicate Node", "Scene"},  {"node.select", "Select Node", "Scene"},
            {"node.set_transform", "Set Transform", "Inspector"}, {"node.set_property", "Set Property", "Inspector"},
            {"node.add_group", "Add to Group", "Groups"},   {"node.remove_group", "Remove from Group", "Groups"},
            {"node.connect", "Connect Signal", "Signals"},  {"node.disconnect", "Disconnect Signal", "Signals"},
            {"edit.undo", "Undo", "Edit"},                  {"edit.redo", "Redo", "Edit"},
            {"edit.history_goto", "Go to History Step", "Edit"},
            {"mode.2d", "2D Workspace", "Editor"},          {"mode.3d", "3D Workspace", "Editor"},
            {"mode.materials", "Material Maker", "Editor"},
            {"mode.script", "Script Workspace", "Editor"},  {"mode.game", "Game Workspace", "Editor"},
            {"mode.flow", "FM Flow (Blueprints) Workspace", "Editor"},
            {"flow.new", "New Flow Graph", "Flow"},          {"flow.open", "Open Flow Graph", "Flow"},
            {"flow.save", "Save Flow Graph", "Flow"},        {"flow.run", "Run Flow Event", "Flow"},
            {"flow.attach", "Attach Flow to Selected Node", "Flow"},
            {"flow.group.collapse", "Collapse Selection to Node Group", "Flow"},
            {"flow.group.expand", "Expand Node Group", "Flow"},
            {"flow.undo", "Flow: Undo", "Flow"},             {"flow.redo", "Flow: Redo", "Flow"},
            {"env.bake_gi", "Bake GI & Probes", "Environment"},
            {"fluid.reset", "Reset Fluid Simulation", "Simulation"},
            {"env.sync_sun", "Sync Sun to DirectionalLight3D", "Environment"},
            {"layout.preset", "Apply Dock Layout Preset", "View"},
            {"tool.select", "Select Mode (Q)", "Viewport"}, {"tool.move", "Move Mode (W)", "Viewport"},
            {"tool.rotate", "Rotate Mode (E)", "Viewport"}, {"tool.scale", "Scale Mode (R)", "Viewport"},
            {"tool.local_space", "Use Local Space (T)", "Viewport"}, {"tool.snap", "Use Snap (Y)", "Viewport"},
            {"view.align", "Align View to Axis", "Viewport"}, {"view.ortho", "Toggle Orthogonal", "Viewport"},
            {"view.focus", "Focus Selection (F)", "Viewport"},
            {"game.play", "Run Project (F5)", "Run"},       {"game.play_current", "Run Current Scene (F6)", "Run"},
            {"game.pause", "Pause Running Project (F7)", "Run"}, {"game.stop", "Stop Running Project (F8)", "Run"},
            {"game.step", "Step One Physics Frame", "Run"},
            {"script.compile", "Compile Script", "Script"}, {"script.save_file", "Save Script File", "Script"},
            {"project.set", "Set Project Setting", "Project"}, {"project.rename", "Rename Project", "Project"},
            {"fs.write", "Write File", "FileSystem"},       {"fs.delete", "Delete File", "FileSystem"},
            {"fs.rename", "Rename / Move File", "FileSystem"}, {"fs.mkdir", "New Folder", "FileSystem"},
            {"fs.select", "Select File", "FileSystem"},     {"panel.toggle", "Toggle Panel", "View"},
            {"panel.move", "Move Panel to Dock", "View"},    {"panel.activate", "Activate Panel Tab", "View"},
            {"panel.dock", "Resize / Collapse Dock", "View"}, {"panel.reset", "Reset Layout", "View"},
            {"fs.read", "Read Text File", "FileSystem"},
        };
        return cmds;
    }
    static bool overriddenPalette(const std::string& id) {
        return id == "play" || id == "pause" || id == "stop" || id == "step" || id == "action.undo" || id == "action.redo" ||
               id == "selection.clear" || id == "selection.entity" || id == "script.compile";
    }

    bool requireEditable(std::string& err) {
        if (playing()) { err = "the scene is running; stop it (F8) before editing"; return false; }
        return true;
    }
    bool requireNode(const Args& a, Entity& e, NodeData*& d, std::string& err, const char* key = "id") {
        std::uint64_t uid = a.id(key);
        e = entityOf(uid);
        if (!uid || !e.isValid() || !scene_.isAlive(e)) { err = std::string("no node with id ") + std::to_string(uid); return false; }
        d = &nodes_[e];
        return true;
    }

    Entity createNode(const std::string& type, const std::string& name, const Entity& parent) {
        const NodeTypeInfo* info = findNodeType(type);
        auto& he = session_.hierarchyEditor();
        Entity e = he.createNode(he.uniqueName(name.empty() ? std::string(info->type) : name), parent);
        NodeData d;
        d.uid = nextUid_++;
        d.type = info->type;
        d.mesh = info->mesh;
        d.body = info->body;
        if (d.type == "StaticBody3D") d.color = Vec3(0.55f, 0.57f, 0.6f);
        if (d.type == "RigidBody3D") d.color = Vec3(0.9f, 0.45f, 0.25f);
        if (d.type == "DirectionalLight3D") d.color = Vec3(1.0f, 0.96f, 0.88f);
        if (d.type == "Sprite2D") d.color = Vec3(0.35f, 0.6f, 0.95f);
        if (d.type == "Water3D") d.color = Vec3(0.1f, 0.15f, 0.18f);  // reference water colour
        bindNode(e, d);
        Transform& t = scene_.getTransform(e);
        if (d.type == "Camera3D") t.position = Vec3(0, 2, 6);
        if (d.type == "FluidVolume3D") t.position = Vec3(0, d.fluid.size.y * 0.5f, 0);  // container rests on y = 0
        if (d.type == "DirectionalLight3D") {
            t.position = Vec3(0, 4, 0);
            t.rotation = quatFromEulerYXZ(Vec3(-50, -30, 0));
        }
        return e;
    }

    bool dispatch(const std::string& id, const Args& a, JsonWriter& w, std::string& err) {
        auto& he = session_.hierarchyEditor();
        // ---------------- scene ----------------
        if (id == "scene.new" || id == "scene.close") {
            if (!requireEditable(err)) return false;
            clearScene();
            scenePath_.clear();
            dirty_ = false;
            log("info", "editor", "new scene");
            return true;
        }
        if (id == "scene.create_root") {
            if (!requireEditable(err)) return false;
            if (!nodes_.empty()) { err = "the scene already has a root node"; return false; }
            std::string type = a.str("type", "Node3D");
            if (!findNodeType(type)) { err = "unknown node type '" + type + "'"; return false; }
            Entity e = createNode(type, a.str("name"), nullEntity);
            select(uidOf(e));
            dirty_ = true;
            w.kv("id", static_cast<unsigned long long>(uidOf(e)));
            return true;
        }
        if (id == "scene.save" || id == "scene.save_as") {
            if (!requireEditable(err)) return false;
            std::string path = a.str("path", id == "scene.save" ? scenePath_ : std::string());
            if (path.empty()) {
                std::string base = sceneTitle();
                if (base == "[empty]" || base == "[unsaved]") base = "main";
                for (auto& c : base) if (c == ' ' || c == '/') c = '_';
                path = "res://" + base + ".fm";
            }
            if (path.size() < 4 || path.substr(path.size() - 3) != ".fm") path += ".fm";
            if (!validPath(path)) { err = "invalid path '" + path + "' (must start with res://)"; return false; }
            if (nodes_.empty()) { err = "cannot save an empty scene; create a root node first"; return false; }
            writeFile(path, packContainer(kSceneMagic, sceneJson()), true);
            scenePath_ = path;
            touchRecent(path);
            if (settings_.mainScene.empty()) settings_.mainScene = path;
            dirty_ = false;
            log("info", "editor", "saved " + path + " (" + std::to_string(files_[path].data.size()) + " bytes)");
            w.kv("path", path);
            return true;
        }
        if (id == "scene.open") {
            if (!requireEditable(err)) return false;
            return openScene(a.str("path"), err);
        }
        // ---------------- nodes ----------------
        if (id == "node.create") {
            if (!requireEditable(err)) return false;
            std::string type = a.str("type", "Node3D");
            if (!findNodeType(type)) { err = "unknown node type '" + type + "'"; return false; }
            Entity parent = nullEntity;
            if (a.id("parent")) {
                parent = entityOf(a.id("parent"));
                if (!parent.isValid()) { err = "parent node not found"; return false; }
            } else if (!nodes_.empty()) {
                // Godot adds to the selected node, else to the scene root.
                parent = selectedEntity();
                if (!parent.isValid()) {
                    HierarchyView hv(&scene_);
                    auto tree = hv.buildTree();
                    if (!tree.empty()) parent = tree[0].entity;
                }
            }
            Entity e = createNode(type, a.str("name"), parent);
            Vec3 pos;
            if (a.vec3("position", pos)) scene_.getTransform(e).position = pos;
            select(uidOf(e));
            dirty_ = true;
            w.kv("id", static_cast<unsigned long long>(uidOf(e)));
            return true;
        }
        if (id == "node.delete") {
            if (!requireEditable(err)) return false;
            Entity e; NodeData* d;
            if (!requireNode(a, e, d, err)) return false;
            std::uint64_t uid = d->uid;
            if (!he.deleteNode(e)) { err = "delete failed"; return false; }
            if (selectedUid_ && !entityOf(selectedUid_).isValid()) select(0);
            (void)uid;
            dirty_ = true;
            return true;
        }
        if (id == "node.rename") {
            if (!requireEditable(err)) return false;
            Entity e; NodeData* d;
            if (!requireNode(a, e, d, err)) return false;
            std::string name = a.str("name");
            // Godot: names may not contain . : @ / " %
            if (name.empty() || name.find_first_of(".:@/\"%") != std::string::npos) {
                err = "invalid node name (empty, or contains . : @ / \" %)";
                return false;
            }
            if (scene_.getName(e) == name) return true;
            if (scene_.hasName(name)) name = he.uniqueName(name);
            if (!he.renameNode(e, name)) { err = "rename failed"; return false; }
            dirty_ = true;
            w.kv("name", name);
            return true;
        }
        if (id == "node.reparent") {
            if (!requireEditable(err)) return false;
            Entity e; NodeData* d;
            if (!requireNode(a, e, d, err)) return false;
            Entity p = nullEntity;
            if (a.id("parent")) {
                p = entityOf(a.id("parent"));
                if (!p.isValid()) { err = "new parent not found"; return false; }
            }
            if (!p.isValid()) {
                HierarchyView hv(&scene_);
                auto tree = hv.buildTree();
                if (!tree.empty() && tree[0].entity == e) { err = "the scene root cannot be reparented"; return false; }
                if (!tree.empty()) p = tree[0].entity;  // Godot: drop on root
            }
            if (!he.reparentNode(e, p, a.boolean("keepGlobal", true))) {
                err = "cannot reparent (same parent, or the target is the node itself or one of its children)";
                return false;
            }
            dirty_ = true;
            return true;
        }
        if (id == "node.duplicate") {
            if (!requireEditable(err)) return false;
            Entity e; NodeData* d;
            if (!requireNode(a, e, d, err)) return false;
            if (!scene_.getHierarchy(e).parent.isValid()) { err = "the scene root cannot be duplicated"; return false; }
            Entity copy = he.duplicateNode(e);
            if (!copy.isValid()) { err = "duplicate failed"; return false; }
            select(uidOf(copy));
            dirty_ = true;
            w.kv("id", static_cast<unsigned long long>(uidOf(copy)));
            return true;
        }
        if (id == "fluid.stats") {
            // Cheap per-frame poll for the inspector (no full snapshot).
            std::uint64_t uid = a.id("id");
            auto it = fluids_.find(uid);
            if (it == fluids_.end()) { err = "no running fluid simulation for node " + std::to_string(uid); return false; }
            const auto& st = it->second.sim.lastStats();
            w.kv("particles", int(it->second.sim.particleCount())).kv("foam", st.foamCount).kv("averageDensity", st.averageDensity)
             .kv("maxSpeed", st.maxSpeed).kv("stepMs", it->second.stepMs).kv("time", it->second.sim.time())
             .kv("frames", static_cast<unsigned long long>(it->second.sim.frame()));
            return true;
        }
        if (id == "fluid.reset") {
            std::uint64_t uid = a.id("id");
            Entity fe = entityOf(uid);
            if (!fe.isValid() || nodes_[fe].type != "FluidVolume3D") { err = "fluid.reset expects the id of a FluidVolume3D node"; return false; }
            fluids_.erase(uid);
            stepFluids(0.0f);  // respawn now so the next frame shows the initial state
            log("info", "fluid", "reset " + scene_.getName(fe));
            bump();
            return true;
        }
        if (id == "node.select") {
            std::uint64_t uid = a.id("id");
            if (uid && !entityOf(uid).isValid()) { err = "no node with id " + std::to_string(uid); return false; }
            select(uid);
            return true;
        }
        if (id == "node.set_transform") {
            if (!requireEditable(err)) return false;
            Entity e; NodeData* d;
            if (!requireNode(a, e, d, err)) return false;
            Transform t = scene_.getTransform(e);
            Vec3 v;
            bool any = false;
            if (a.vec3("position", v)) { t.position = v; any = true; }
            if (a.vec3("rotation", v)) { t.rotation = quatFromEulerYXZ(v); any = true; }
            if (a.vec3("scale", v)) { t.scale = v; any = true; }
            if (!any) { err = "expected position / rotation / scale as [x,y,z]"; return false; }
            he.setTransform(e, t, "Set Transform");
            dirty_ = true;
            return true;
        }
        if (id == "node.set_property") {
            if (!requireEditable(err)) return false;
            Entity e; NodeData* d;
            if (!requireNode(a, e, d, err)) return false;
            return setProperty(e, a, err);
        }
        if (id == "node.add_group" || id == "node.remove_group") {
            if (!requireEditable(err)) return false;
            Entity e; NodeData* d;
            if (!requireNode(a, e, d, err)) return false;
            std::string g = a.str("group");
            if (g.empty()) { err = "group name is empty"; return false; }
            bool add = id == "node.add_group";
            bool has = std::find(d->groups.begin(), d->groups.end(), g) != d->groups.end();
            if (add == has) { err = add ? "already in group '" + g + "'" : "not in group '" + g + "'"; return false; }
            he.editComponents(e, add ? "Add to Group '" + g + "'" : "Remove from Group '" + g + "'", [&] {
                NodeData& nd = nodes_[e];
                if (add) nd.groups.push_back(g);
                else nd.groups.erase(std::remove(nd.groups.begin(), nd.groups.end(), g), nd.groups.end());
            });
            dirty_ = true;
            return true;
        }
        if (id == "node.connect" || id == "node.disconnect") {
            if (!requireEditable(err)) return false;
            Entity e; NodeData* d;
            if (!requireNode(a, e, d, err)) return false;
            SignalConnection c;
            c.signal = a.str("signal");
            c.target = a.id("target");
            c.method = a.str("method");
            auto sigs = nodeSignals(d->type);
            if (std::find(sigs.begin(), sigs.end(), c.signal) == sigs.end()) { err = d->type + " has no signal '" + c.signal + "'"; return false; }
            if (!entityOf(c.target).isValid()) { err = "target node not found"; return false; }
            if (c.method.empty()) { err = "method name is empty"; return false; }
            auto same = [&](const SignalConnection& x) { return x.signal == c.signal && x.target == c.target && x.method == c.method; };
            bool exists = std::any_of(d->connections.begin(), d->connections.end(), same);
            bool connect = id == "node.connect";
            if (connect == exists) { err = connect ? "already connected" : "no such connection"; return false; }
            he.editComponents(e, connect ? "Connect Signal '" + c.signal + "'" : "Disconnect Signal '" + c.signal + "'", [&] {
                NodeData& nd = nodes_[e];
                if (connect) nd.connections.push_back(c);
                else nd.connections.erase(std::remove_if(nd.connections.begin(), nd.connections.end(), same), nd.connections.end());
            });
            dirty_ = true;
            return true;
        }
        // ---------------- edit ----------------
        if (id == "edit.undo" || id == "edit.redo") {
            if (!requireEditable(err)) return false;
            bool undo = id == "edit.undo";
            if (undo ? !scene_.canUndo() : !scene_.canRedo()) { err = undo ? "nothing to undo" : "nothing to redo"; return false; }
            std::string label = undo ? scene_.undoLabels().back() : scene_.redoLabels().front();
            if (undo) he.undo(); else he.redo();
            if (selectedUid_ && !entityOf(selectedUid_).isValid()) select(0);
            dirty_ = true;
            log("info", "editor", std::string(undo ? "Undo: " : "Redo: ") + label);
            return true;
        }
        if (id == "edit.history_goto") {
            if (!requireEditable(err)) return false;
            // index = number of actions that should remain applied.
            long target = long(a.num("index", -1));
            long cur = long(scene_.undoCount());
            long total = cur + long(scene_.redoCount());
            if (target < 0 || target > total) { err = "history index out of range"; return false; }
            while (cur > target) { he.undo(); --cur; }
            while (cur < target) { he.redo(); ++cur; }
            if (selectedUid_ && !entityOf(selectedUid_).isValid()) select(0);
            dirty_ = true;
            return true;
        }
        // ---------------- FM Flow (blueprints) ----------------
        if (id.rfind("flow.", 0) == 0) return dispatchFlow(id, a, w, err);
        // ---------------- workspace / viewport ----------------
        if (id.rfind("mode.", 0) == 0) {
            std::string m = id.substr(5);
            if (m != "2d" && m != "3d" && m != "materials" && m != "script" && m != "flow" && m != "game") { err = "unknown mode '" + m + "'"; return false; }
            setMode(m);
            return true;
        }
        if (id.rfind("tool.", 0) == 0) {
            std::string t = id.substr(5);
            if (t == "local_space") { localSpace_ = !localSpace_; return true; }
            if (t == "snap") {
                if (a.has("translate")) snapTranslate_ = float(std::max(0.001, a.num("translate")));
                if (a.has("rotate")) snapRotate_ = float(std::max(0.1, a.num("rotate")));
                if (a.has("scale")) snapScale_ = float(std::max(0.001, a.num("scale")));
                if (!a.has("translate") && !a.has("rotate") && !a.has("scale")) snap_ = !snap_;
                return true;
            }
            if (t != "select" && t != "move" && t != "rotate" && t != "scale") { err = "unknown tool"; return false; }
            tool_ = t;
            hoverAxis_ = -1;
            return true;
        }
        if (id == "view.align") {
            std::string ax = a.str("axis");
            auto& cam = session_.viewport().camera();
            float d = cam.distance();
            if (mode_ == "2d") { err = "view axis is fixed in 2D"; return false; }
            if (ax == "+x") cam.setOrbit(kPi / 2, 0, d);
            else if (ax == "-x") cam.setOrbit(-kPi / 2, 0, d);
            else if (ax == "+y") cam.setOrbit(0, 1.5607f, d);
            else if (ax == "-y") cam.setOrbit(0, -1.5607f, d);
            else if (ax == "+z") cam.setOrbit(0, 0, d);
            else if (ax == "-z") cam.setOrbit(kPi, 0, d);
            else { err = "axis must be one of +x -x +y -y +z -z"; return false; }
            return true;
        }
        if (id == "view.ortho") {
            if (mode_ == "2d") { err = "the 2D view is always orthogonal"; return false; }
            auto& cam = session_.viewport().camera();
            cam.setOrthographic(!cam.orthographic());
            return true;
        }
        if (id == "view.focus") {
            Entity s = selectedEntity();
            if (s.isValid()) session_.viewport().frameEntity(s); else session_.viewport().frameScene();
            return true;
        }
        if (id == "panel.toggle") {
            std::string name = a.str("name");
            for (auto& p : session_.layout().panels()) {
                if (p.id.name == name) {
                    if (a.has("visible")) session_.layout().setPanelVisible(p.id, a.boolean("visible"));
                    else session_.layout().togglePanel(p.id);
                    if (!p.visible) p.active = false;
                    if (!p.dock.empty()) session_.layout().ensureActive(p.dock);
                    return true;
                }
            }
            err = "unknown panel '" + name + "'";
            return false;
        }
        if (id == "panel.move") {
            // Dock a panel tab into a zone at a tab index (-1 = last).
            std::string name = a.str("name"), dock = a.str("dock");
            if (!isWebDock(dock)) { err = "unknown dock '" + dock + "' (left, right, bottom, float)"; return false; }
            int index = a.has("index") ? static_cast<int>(a.num("index", -1)) : -1;
            if (a.has("before")) {
                // Insert in front of another panel of that dock (as shown in
                // its tab strip); unknown / same name = append.
                const std::string before = a.str("before");
                int k = 0;
                index = -1;
                for (const auto& p : session_.layout().panels()) {
                    if (p.dock != dock || p.id.name == name) continue;
                    if (p.id.name == before) { index = k; break; }
                    ++k;
                }
            }
            if (!session_.layout().movePanelToDock(name, dock, index)) { err = "unknown panel '" + name + "'"; return false; }
            return true;
        }
        if (id == "panel.activate") {
            std::string name = a.str("name");
            if (!session_.layout().setActivePanel(name)) { err = "unknown panel '" + name + "'"; return false; }
            return true;
        }
        if (id == "panel.dock") {
            // Zone geometry: {dock, size?, collapsed?}.
            std::string dock = a.str("dock");
            if (!isWebDock(dock)) { err = "unknown dock '" + dock + "' (left, right, bottom, float)"; return false; }
            if (!a.has("size") && !a.has("collapsed")) { err = "expected size and/or collapsed"; return false; }
            if (a.has("size")) {
                float size = static_cast<float>(a.num("size", 0));
                if (!(size >= 0.0f && size <= 4096.0f)) { err = "size must be in [0, 4096]"; return false; }
                session_.layout().setDockSize(dock, size);
            }
            if (a.has("collapsed")) session_.layout().setDockCollapsed(dock, a.boolean("collapsed"));
            return true;
        }
        if (id == "panel.reset") {
            resetLayout();
            return true;
        }
        if (id == "layout.preset") {
            std::string preset = a.str("preset", "default");
            PanelLayout& L = session_.layout();
            if (preset == "lookdev") {
                L.setDockCollapsed("left", false); L.setDockSize("left", 240.0f);
                L.setDockCollapsed("right", false); L.setDockSize("right", 350.0f);
                L.setDockCollapsed("bottom", true);
                L.setActivePanel("environment");
            } else if (preset == "wide") {
                L.setDockCollapsed("left", true);
                L.setDockCollapsed("right", false); L.setDockSize("right", 290.0f);
                L.setDockCollapsed("bottom", true);
            } else if (preset == "compact") {
                L.setDockCollapsed("left", true);
                L.setDockCollapsed("right", true);
                L.setDockCollapsed("bottom", true);
            } else {
                resetLayout();
            }
            return true;
        }
        // ---------------- environment / GI / path tracing ----------------
        if (id == "env.preset") {
            env_.applyPreset(a.str("preset", "clear_day"));
            giSummary_ = env_.evaluateGI();
            syncEnvToWorldNodes();
            if (a.boolean("syncSun", true)) syncSunToDirectionalLights();
            dirty_ = true;
            return true;
        }
        if (id == "env.set") {
            if (a.ok()) {
                WorldEnvironmentSettings::fromValue(a.raw(), env_);
            }
            giSummary_ = env_.evaluateGI();
            syncEnvToWorldNodes();
            if (a.boolean("syncSun", false)) syncSunToDirectionalLights();
            dirty_ = true;
            return true;
        }
        if (id == "env.sync_sun") {
            syncSunToDirectionalLights();
            dirty_ = true;
            log("info", "environment", "Synced sky sun direction, color, and energy to DirectionalLight3D.");
            return true;
        }
        if (id == "env.bake_gi") {
            giSummary_ = env_.evaluateGI();
            log("info", "gi", "Baked GI (" + env_.giMode + ", " + std::to_string(giSummary_.bounces) + " bounces, indirect energy=" +
                std::to_string(giSummary_.totalIndirectEnergy).substr(0, 5) + ").");
            return true;
        }
        // ---------------- material maker ----------------
        if (id == "mat.select") {
            std::string mid = a.str("id");
            if (auto* m = findMaterial(mid)) { activeMaterialId_ = m->id; return true; }
            err = "unknown material"; return false;
        }
        if (id == "mat.new") {
            LayeredMaterial m;
            std::size_t n = materials_.size() + 1;
            do { m.id = "mat_" + std::to_string(n++); } while (findMaterial(m.id));
            m.applyPreset(a.str("preset", "clean_pbr"));
            std::string nm = a.str("name");
            if (!nm.empty()) m.name = nm;
            materials_.push_back(std::move(m));
            activeMaterialId_ = materials_.back().id;
            w.kv("id", activeMaterialId_);
            dirty_ = true;
            return true;
        }
        if (id == "mat.delete") {
            std::string mid = a.str("id", activeMaterialId_);
            if (materials_.size() <= 1) { err = "the project must keep at least one material"; return false; }
            auto it = std::find_if(materials_.begin(), materials_.end(), [&](const LayeredMaterial& m) { return m.id == mid; });
            if (it == materials_.end()) { err = "material not found"; return false; }
            materials_.erase(it);
            for (auto& kv : nodes_) if (kv.second.materialId == mid) kv.second.materialId.clear();
            if (activeMaterialId_ == mid) activeMaterialId_ = materials_.front().id;
            dirty_ = true;
            return true;
        }
        if (id == "mat.preset") {
            if (auto* m = findMaterial(a.str("id", activeMaterialId_))) {
                m->applyPreset(a.str("preset", "clean_pbr"));
                touchMaterial(*m);
                return true;
            }
            err = "material not found"; return false;
        }
        // Material-level surface parameters ("Surface & Export").
        if (id == "mat.update") {
            auto* m = findMaterial(a.str("id", activeMaterialId_));
            if (!m) { err = "material not found"; return false; }
            if (a.has("name")) { std::string nm = a.str("name"); if (!nm.empty()) m->name = nm; }
            if (a.has("category")) m->category = a.str("category");
            if (a.has("uvScale")) m->uvScale = fm::clamp(float(a.num("uvScale", 1.0)), 0.05f, 32.0f);
            if (a.has("normalStrength")) m->normalStrength = fm::clamp(float(a.num("normalStrength", 1.0)), 0.0f, 8.0f);
            if (a.has("aoStrength")) m->aoStrength = fm::clamp(float(a.num("aoStrength", 1.0)), 0.0f, 2.0f);
            if (a.has("emissiveEnergy")) m->emissiveEnergy = fm::clamp(float(a.num("emissiveEnergy", 0.0)), 0.0f, 16.0f);
            if (a.has("useGraph")) m->useGraph = a.boolean("useGraph", m->useGraph);
            if (a.has("resolution")) m->resolution = std::max(16, std::min(2048, int(a.num("resolution", 128))));
            Vec3 e;
            if (a.vec3("emissive", e)) m->emissive = Vec4(fm::clamp(e.x, 0.0f, 1.0f), fm::clamp(e.y, 0.0f, 1.0f), fm::clamp(e.z, 0.0f, 1.0f), 1.0f);
            touchMaterial(*m);
            return true;
        }
        if (id == "mat.graph.replace") {
            auto* m = findMaterial(a.str("id", activeMaterialId_));
            if (!m) { err = "material not found"; return false; }
            if (const JsonValue* nv = a.get("nodes"); nv && nv->type() == JsonValue::Type::Array) {
                m->graphNodesJson = serializeJson(*nv);
            }
            if (const JsonValue* wv = a.get("wires"); wv && wv->type() == JsonValue::Type::Array) {
                m->graphWiresJson = serializeJson(*wv);
            }
            if (a.has("useGraph")) m->useGraph = a.boolean("useGraph", m->useGraph);
            touchMaterial(*m);
            return true;
        }
        if (id == "mat.layer.add") {
            auto* m = findMaterial(a.str("id", activeMaterialId_));
            if (!m) { err = "material not found"; return false; }
            MaterialLayer l;
            l.id.clear();
            l.name = "Layer " + std::to_string(m->layerCount() + 1);
            l.pattern = "fbm";
            l.opacity = 0.85f;
            // Fields may come flat ({name, pattern, ...}) or nested in "layer".
            if (const JsonValue* lv = a.get("layer"); lv && lv->type() == JsonValue::Type::Object) {
                Args la(serializeJson(*lv));
                applyLayerPatch(l, la);
            }
            applyLayerPatch(l, a);
            MaterialLayer& added = m->addLayer(std::move(l));
            w.kv("layerId", added.id);
            touchMaterial(*m);
            return true;
        }
        if (id == "mat.layer.update") {
            auto* m = findMaterial(a.str("id", activeMaterialId_));
            if (!m) { err = "material not found"; return false; }
            MaterialLayer* l = layerFromArgs(*m, a);
            if (!l) { err = "layer not found"; return false; }
            if (const JsonValue* pv = a.get("patch"); pv && pv->type() == JsonValue::Type::Object) {
                Args pa(serializeJson(*pv));
                applyLayerPatch(*l, pa);
            } else {
                applyLayerPatch(*l, a);
            }
            touchMaterial(*m);
            return true;
        }
        if (id == "mat.layer.remove") {
            auto* m = findMaterial(a.str("id", activeMaterialId_));
            if (!m) { err = "material not found"; return false; }
            MaterialLayer* l = layerFromArgs(*m, a);
            if (!l) { err = "layer not found"; return false; }
            if (!m->removeLayer(l->id)) { err = "cannot remove last layer"; return false; }
            touchMaterial(*m);
            return true;
        }
        if (id == "mat.layer.move") {
            auto* m = findMaterial(a.str("id", activeMaterialId_));
            if (!m) { err = "material not found"; return false; }
            MaterialLayer* l = layerFromArgs(*m, a);
            if (!l) { err = "layer not found"; return false; }
            int delta = int(a.num("delta", a.num("dir", 0)));
            if (a.has("from") && a.has("to")) delta = int(a.num("to")) - int(a.num("from"));
            if (!m->moveLayer(l->id, delta)) { err = "cannot move layer"; return false; }
            touchMaterial(*m);
            return true;
        }
        if (id == "mat.apply_to_node" || id == "mat.apply") {
            Entity target = entityOf(a.id("nodeId") ? a.id("nodeId") : selectedUid_);
            if (!target.isValid()) { err = "select a 3D node first"; return false; }
            std::string mid = a.str("materialId", a.str("id", activeMaterialId_));
            auto* m = findMaterial(mid);
            if (!m) { err = "material not found"; return false; }
            NodeData& nd = nodes_[target];
            nd.materialId = mid;
            // The viewport draws a flat albedo per node: use the baked average colour.
            const PBRMaterial sum = m->bakeChannels(16, 16).summary;
            nd.color = Vec3(sum.albedo.x, sum.albedo.y, sum.albedo.z);
            log("info", "material", "Applied \"" + m->name + "\" to node #" + std::to_string(nd.uid));
            dirty_ = true;
            return true;
        }
        // Authored source maps (MaterialCraft node graph / TextureCraft paint) under the layer stack.
        // {id?, kind: materialcraft|texturecraft, document: res://..., graph?, revision?, files?: {channel: res://...},
        //  clearLayers?: bool (default true: the source becomes the whole material)}
        if (id == "mat.source.set") {
            auto* m = findMaterial(a.str("id", activeMaterialId_));
            if (!m) { err = "material not found"; return false; }
            const std::string kind = a.str("kind");
            if (kind != "materialcraft" && kind != "texturecraft") { err = "kind must be materialcraft or texturecraft"; return false; }
            const std::string doc = a.str("document");
            if (doc.rfind("res://", 0) != 0) { err = "document must be a res:// path"; return false; }
            const bool sameDoc = m->source.kind == kind && m->source.document == doc;
            MaterialSource next = sameDoc ? m->source : MaterialSource{};
            next.kind = kind;
            next.document = doc;
            next.graph = std::max(-1, int(a.num("graph", next.graph)));
            if (a.has("revision")) next.revision = a.str("revision");
            if (const JsonValue* fv = a.get("files"); fv && fv->type() == JsonValue::Type::Object) {
                next.files.clear();
                for (const auto& ch : MaterialSource::channelNames()) {
                    if (const JsonValue* f = fv->find(ch); f && f->type() == JsonValue::Type::String) {
                        if (f->asString().rfind("res://", 0) != 0) { err = "files." + ch + " must be a res:// path"; return false; }
                        next.files[ch] = f->asString();
                    }
                }
            }
            m->source = std::move(next);
            bool clear = true;
            if (const JsonValue* cv = a.get("clearLayers"); cv && cv->type() == JsonValue::Type::Bool) clear = cv->asBool();
            if (clear) m->clearLayers();
            w.kv("id", m->id);
            touchMaterial(*m);
            log("info", "material", "\"" + m->name + "\" now uses " + kind + " source " + doc);
            return true;
        }
        if (id == "mat.source.clear") {
            auto* m = findMaterial(a.str("id", activeMaterialId_));
            if (!m) { err = "material not found"; return false; }
            if (!m->source.active()) { err = "material has no source"; return false; }
            m->source = MaterialSource{};
            if (m->layerCount() == 0) {
                const std::string keepName = m->name, keepCategory = m->category;
                m->applyPreset("clean_pbr");
                m->name = keepName; m->category = keepCategory;
            }
            touchMaterial(*m);
            return true;
        }
        // WGSL fragment emitted from the C++ layer stack (MaterialNodes.h graph).
        if (id == "mat.wgsl") {
            auto* m = findMaterial(a.str("id", activeMaterialId_));
            if (!m) { err = "material not found"; return false; }
            w.kv("wgsl", m->emitWgslShader());
            return true;
        }
        // ---------------- run ----------------
        if (id == "game.play" || id == "game.play_current") {
            if (playState_ == PlayState::Paused) { playState_ = PlayState::Playing; log("info", "editor", "resumed"); return true; }
            if (playing()) { err = "already running"; return false; }
            if (id == "game.play" && !settings_.mainScene.empty() && settings_.mainScene != scenePath_) {
                if (!openScene(settings_.mainScene, err)) return false;
            }
            if (nodes_.empty()) {
                err = id == "game.play" ? "no main scene defined and the current scene is empty (Project Settings > application/run/main_scene)"
                                        : "the current scene is empty";
                return false;
            }
            return startGame(err);
        }
        if (id == "game.pause") {
            if (!playing()) { err = "not running"; return false; }
            playState_ = playState_ == PlayState::Paused ? PlayState::Playing : PlayState::Paused;
            log("info", "editor", playState_ == PlayState::Paused ? "paused" : "resumed");
            return true;
        }
        if (id == "game.step") {
            if (playState_ != PlayState::Paused) { err = "pause the running scene first"; return false; }
            stepGame(1.0f / float(settings_.physicsFps));
            return true;
        }
        if (id == "game.stop") {
            if (!playing()) { err = "not running"; return false; }
            stopGame();
            return true;
        }
        // ---------------- script ----------------
        if (id == "script.compile") {
            std::string src = a.str("source");
            auto& si = session_.scriptInspector();
            bool ok = si.compile(src);
            w.key("errors").beginArray();
            for (const auto& e : si.errorList()) {
                w.beginObject().kv("line", static_cast<unsigned long long>(e.line)).kv("message", e.message).endObject();
                log("error", "script", "line " + std::to_string(e.line) + ": " + e.message);
            }
            w.endArray();
            w.key("functions").beginArray();
            for (const auto& f : si.listFunctions()) w.value(f.name);
            w.endArray();
            if (ok) log("info", "script", "compiled OK (" + std::to_string(si.listFunctions().size()) + " functions)");
            return true;  // compile errors are data, not a command failure
        }
        if (id == "script.save_file") {
            std::string path = a.str("path");
            if (!validPath(path)) { err = "invalid path '" + path + "'"; return false; }
            writeFile(path, a.str("source"), false);
            return true;
        }
        // ---------------- project ----------------
        if (id == "project.set") {
            std::string key = a.str("key");
            const JsonValue* v = a.get("value");
            if (!v) { err = "missing value"; return false; }
            if (!setSetting(key, *v, err)) return false;
            dirty_ = true;
            return true;
        }
        if (id == "project.rename") {
            std::string name = a.str("name");
            if (name.empty()) { err = "project name is empty"; return false; }
            settings_.name = name;
            return true;
        }
        if (id == "project.new_template") {
            projectNewWithTemplate(a.str("name", "New Project"), a.str("templateId", "empty_3d"));
            return true;
        }
        if (id == "project.templates") {
            w.key("templates").beginArray();
            for (const auto& t : ProjectManager::builtInTemplates()) {
                w.beginObject().kv("id", t.id).kv("name", t.name).kv("category", t.category)
                 .kv("description", t.description).kv("mode", t.recommendedMode).endObject();
            }
            w.endArray();
            return true;
        }
        // ---------------- file system ----------------
        if (id == "fs.write") {
            std::string path = a.str("path");
            if (!validPath(path)) { err = "invalid path '" + path + "' (must start with res://)"; return false; }
            std::string data;
            bool binary = a.has("base64");
            if (binary) {
                if (!base64Decode(a.str("base64"), data)) { err = "invalid base64 data"; return false; }
            } else {
                data = a.str("text");
            }
            writeFile(path, data, binary);
            log("info", "project", "imported " + path + " (" + std::to_string(data.size()) + " bytes)");
            return true;
        }
        if (id == "fs.delete") {
            std::string path = a.str("path");
            if (dirs_.count(path)) {
                if (path == "res://") { err = "cannot delete res://"; return false; }
                std::vector<std::string> gone;
                for (const auto& [p, f] : files_) if (p.rfind(path, 0) == 0) gone.push_back(p);
                for (const auto& p : gone) removeFile(p);
                for (auto it = dirs_.begin(); it != dirs_.end();) it = it->rfind(path, 0) == 0 ? dirs_.erase(it) : std::next(it);
                return true;
            }
            if (!removeFile(path)) { err = "file not found: " + path; return false; }
            if (selectedFile_ == path) selectedFile_.clear();
            if (scenePath_ == path) scenePath_.clear();
            return true;
        }
        if (id == "fs.rename") {
            std::string from = a.str("from"), to = a.str("to");
            if (!validPath(to)) { err = "invalid destination '" + to + "'"; return false; }
            auto it = files_.find(from);
            if (it == files_.end()) { err = "file not found: " + from; return false; }
            if (files_.count(to)) { err = "destination exists: " + to; return false; }
            FileEntry f = it->second;
            removeFile(from);
            writeFile(to, f.data, f.binary);
            if (scenePath_ == from) scenePath_ = to;
            if (settings_.mainScene == from) settings_.mainScene = to;
            if (selectedFile_ == from) selectedFile_ = to;
            for (auto& r : recent_) if (r == from) r = to;
            return true;
        }
        if (id == "fs.mkdir") {
            std::string path = a.str("path");
            if (path.empty() || path.back() != '/') path += '/';
            if (!validPath(path)) { err = "invalid folder '" + path + "'"; return false; }
            dirs_.insert(path);
            ensureDirs(path);
            return true;
        }
        if (id == "fs.read") {  // read-only: no selection / history side effects
            std::string path = a.str("path");
            auto it = files_.find(path);
            if (it == files_.end()) { err = "file not found: " + path; return false; }
            // {path, base64: true} returns any file as base64 (binary assets: .mcraft, .png, ...).
            if (a.has("base64")) {
                w.kv("path", path).kv("binary", it->second.binary).kv("base64", base64Encode(it->second.data));
                return true;
            }
            if (it->second.binary) { err = "binary file: " + path + " (read it with base64: true)"; return false; }
            w.kv("path", path).kv("text", it->second.data);
            return true;
        }
        if (id == "fs.select") {
            std::string path = a.str("path");
            if (!path.empty() && !files_.count(path)) { err = "file not found: " + path; return false; }
            selectedFile_ = path;
            if (!path.empty()) { selectedUid_ = 0; session_.clearSelection(); }
            return true;
        }
        // ---------------- legacy palette ids ----------------
        if (id == "play") return dispatch("game.play_current", a, w, err);
        if (id == "pause") return dispatch("game.pause", a, w, err);
        if (id == "stop") return dispatch("game.stop", a, w, err);
        if (id == "step") return dispatch("game.step", a, w, err);
        if (id == "action.undo") return dispatch("edit.undo", a, w, err);
        if (id == "action.redo") return dispatch("edit.redo", a, w, err);
        if (id == "selection.clear") { select(0); return true; }
        if (session_.palette().hasCommand(id)) {
            session_.palette().execute(id);
            log("info", "editor", "palette: " + id);
            return true;
        }
        err = "unknown command '" + id + "'";
        return false;
    }

    bool setProperty(const Entity& e, const Args& a, std::string& err) {
        auto& he = session_.hierarchyEditor();
        std::string key = a.str("key");
        const JsonValue* v = a.get("value");
        if (!v) { err = "missing value"; return false; }
        NodeData next = nodes_[e];
        auto num = [&](float lo, float hi, float& out) {
            if (v->type() != JsonValue::Type::Number || !std::isfinite(v->asNumber())) { err = key + " expects a number"; return false; }
            out = float(std::max<double>(lo, std::min<double>(hi, v->asNumber())));
            return true;
        };
        if (key == "mesh") {
            std::string m = v->type() == JsonValue::Type::String ? v->asString() : "";
            if (!m.empty() && primitiveMeshIndex(m) < 0) { err = "unknown mesh '" + m + "'"; return false; }
            next.mesh = m;
        } else if (key == "color") {
            if (v->type() != JsonValue::Type::Array || v->asArray().size() < 3) { err = "color expects [r,g,b]"; return false; }
            const auto& c = v->asArray();
            next.color = Vec3(float(c[0].asNumber()), float(c[1].asNumber()), float(c[2].asNumber()));
        } else if (key == "body") {
            std::string b = v->type() == JsonValue::Type::String ? v->asString() : "";
            if (b != "none" && b != "static" && b != "rigid") { err = "body must be none, static or rigid"; return false; }
            next.body = b;
        } else if (key == "mass") {
            if (!num(0.001f, 100000.0f, next.mass)) return false;
        } else if (key == "restitution") {
            if (!num(0.0f, 1.0f, next.restitution)) return false;
        } else if (key == "friction") {
            if (!num(0.0f, 1.0f, next.friction)) return false;
        } else if (key == "fov") {
            if (!num(1.0f, 179.0f, next.fov)) return false;
        } else if (key == "energy") {
            if (!num(0.0f, 16.0f, next.energy)) return false;
        } else if (key == "skyPreset") {
            std::string sp = v->type() == JsonValue::Type::String ? v->asString() : "studio";
            if (sp != "studio" && sp != "clear_day" && sp != "sunset" && sp != "night") {
                err = "skyPreset must be studio, clear_day, sunset, or night";
                return false;
            }
            next.skyPreset = sp;
        } else if (key == "sunElevation") {
            if (!num(-20.0f, 90.0f, next.sunElevation)) return false;
        } else if (key == "bloomIntensity") {
            if (!num(0.0f, 3.0f, next.bloomIntensity)) return false;
        } else if (key == "exposure") {
            if (!num(0.1f, 4.0f, next.exposure)) return false;
        } else if (key == "fogDensity") {
            if (!num(0.0f, 0.1f, next.fogDensity)) return false;
        } else if (key.rfind("water.", 0) == 0) {
            if (next.type != "Water3D") { err = key + " applies to Water3D nodes only"; return false; }
            if (!next.water.set(key.substr(6), *v, err)) return false;
        } else if (key.rfind("fluid.", 0) == 0) {
            if (next.type != "FluidVolume3D") { err = key + " applies to FluidVolume3D nodes only"; return false; }
            if (!next.fluid.set(key.substr(6), *v, err)) return false;
        } else if (key == "materialId") {
            next.materialId = v->type() == JsonValue::Type::String ? v->asString() : "";
        } else if (key == "visible") {
            if (v->type() != JsonValue::Type::Bool) { err = "visible expects true/false"; return false; }
            next.visible = v->asBool();
        } else if (key == "script") {
            if (v->type() != JsonValue::Type::String) { err = "script expects source text"; return false; }
            next.script = v->asString();
        } else if (key == "flow") {
            if (v->type() != JsonValue::Type::String) { err = "flow expects a res://....flow path"; return false; }
            const std::string fp = v->asString();
            if (!fp.empty()) {
                if (fp.size() < 6 || fp.substr(fp.size() - 5) != ".flow" || !validPath(fp)) { err = "flow expects a res://....flow path"; return false; }
                if (!files_.count(fp)) { err = "flow file not found: " + fp; return false; }
            }
            next.flow = fp;
        } else {
            err = "unknown property '" + key + "'";
            return false;
        }
        std::string label = "Set " + key;
        bool changed = he.editComponents(e, label, [&] { nodes_[e] = next; });
        if (key == "script") {
            compileNodeScript(next.uid, next.script);
            for (const auto& er : scriptErrors_[next.uid])
                log("error", "script", scene_.getName(e) + ":" + std::to_string(er.line) + ": " + er.message);
        }
        if (changed) dirty_ = true;
        return true;
    }

    void setMode(const std::string& m) {
        auto& cam = session_.viewport().camera();
        auto save = [&](SavedCam& s) { s = SavedCam{cam.yaw(), cam.pitch(), cam.distance(), cam.target(), cam.orthographic()}; };
        auto load = [&](const SavedCam& s) {
            cam.setOrthographic(s.ortho);
            cam.setOrbit(s.yaw, s.pitch, s.distance);
            cam.setTarget(s.target);
        };
        bool was2d = mode_ == "2d", is2d = m == "2d";
        if (was2d && !is2d) { save(saved2d_); load(saved3d_); }
        if (!was2d && is2d) { save(saved3d_); load(saved2d_); cam.setOrbit(0.0f, 0.0f, cam.distance()); cam.setOrthographic(true); }
        mode_ = m;
        drag_ = Drag::None;
        hoverAxis_ = -1;
    }

    // ---- gizmo ----
    float worldPerPixel() const {
        const auto& cam = session_.viewport().camera();
        float h = 2.0f * cam.distance() * std::tan(cam.fov() * kDeg * 0.5f);
        return h / float(std::max(1, vh_));
    }
    void syncGizmo() {
        Entity s = selectedEntity();
        if (!s.isValid()) return;
        Transform wt = transformFromMatrix(scene_.worldMatrix(s));
        session_.viewport().setGizmoTransform(wt.position, (localSpace_ || tool_ == "scale") ? wt.rotation : Quat::identity());
    }
    std::optional<GizmoAxis> hitGizmo(float x, float y) {
        Viewport& vp = session_.viewport();
        if (tool_ != "rotate") {
            auto hit = vp.hitTestGizmo(x, y, 9.0f);
            if (hit && mode_ == "2d" && *hit == GizmoAxis::Z) return std::nullopt;
            return hit;
        }
        // Rotation rings: distance to the projected circle of each axis.
        const auto& g = vp.gizmo();
        float r = vp.gizmoHandleLength();
        Mat4 m = vp.camera().viewProjection();
        int best = -1;
        float bestD = 9.0f;
        for (int ax = (mode_ == "2d" ? 2 : 0); ax < 3; ++ax) {
            Vec3 u, v;
            ringBasis(ax, g.rotation(), u, v);
            float px = 0, py = 0;
            bool have = false;
            for (int i = 0; i <= 64; ++i) {
                float t = float(i) / 64.0f * 2.0f * kPi;
                Vec3 p = g.position() + (u * std::cos(t) + v * std::sin(t)) * r;
                float sx, sy;
                if (!RayPicker::worldToScreen(p, m, vw_, vh_, sx, sy)) { have = false; continue; }
                if (have) {
                    float d = distToSegment(x, y, px, py, sx, sy);
                    if (d < bestD) { bestD = d; best = ax; }
                }
                px = sx; py = sy; have = true;
            }
        }
        if (best < 0) return std::nullopt;
        return static_cast<GizmoAxis>(best);
    }
    static float distToSegment(float x, float y, float ax, float ay, float bx, float by) {
        float vx = bx - ax, vy = by - ay, l2 = vx * vx + vy * vy;
        float t = l2 > 1e-9f ? std::max(0.0f, std::min(1.0f, ((x - ax) * vx + (y - ay) * vy) / l2)) : 0.0f;
        float dx = x - (ax + vx * t), dy = y - (ay + vy * t);
        return std::sqrt(dx * dx + dy * dy);
    }
    static void ringBasis(int axis, const Quat& rot, Vec3& u, Vec3& v) {
        Vec3 a = axis == 0 ? Vec3(0, 1, 0) : axis == 1 ? Vec3(0, 0, 1) : Vec3(1, 0, 0);
        Vec3 b = axis == 0 ? Vec3(0, 0, 1) : axis == 1 ? Vec3(1, 0, 0) : Vec3(0, 1, 0);
        u = rot.rotate(a);
        v = rot.rotate(b);
    }
    Vec3 axisDirection(int axis) const {
        return session_.viewport().gizmo().rotation().rotate(gizmoAxisDirection(static_cast<GizmoAxis>(axis))).normalized();
    }
    void beginGizmoDrag(const Entity& e, GizmoAxis axis, float x, float y) {
        drag_ = Drag::Gizmo;
        dragAxis_ = int(axis);
        dragUid_ = uidOf(e);
        dragBefore_ = scene_.getTransform(e);
        Transform wt = transformFromMatrix(scene_.worldMatrix(e));
        dragOrigin_ = wt.position;
        dragWorldRot_ = wt.rotation;
        dragAxisDir_ = axisDirection(dragAxis_);
        dragStartRay_ = session_.viewport().pickRay(x, y);
    }
    void updateGizmoDrag(float x, float y) {
        Entity e = entityOf(dragUid_);
        if (!e.isValid()) { drag_ = Drag::None; return; }
        Ray ray = session_.viewport().pickRay(x, y);
        Entity parent = scene_.getHierarchy(e).parent;
        Mat4 parentWorld = (parent.isValid() && scene_.isAlive(parent)) ? scene_.worldMatrix(parent) : Mat4::identity();
        Transform t = dragBefore_;
        if (tool_ == "move") {
            Vec3 delta = TransformGizmo::computeDragDelta(dragStartRay_, ray, dragOrigin_, dragAxisDir_);
            float along = delta.dot(dragAxisDir_);
            if (snap_) along = std::round(along / snapTranslate_) * snapTranslate_;
            Vec3 world = dragOrigin_ + dragAxisDir_ * along;
            Vec4 local = parentWorld.inverse() * Vec4(world.x, world.y, world.z, 1.0f);
            t.position = Vec3(local.x, local.y, local.z);
        } else if (tool_ == "rotate") {
            float ang = TransformGizmo::computeDragAngle(dragStartRay_, ray, dragOrigin_, dragAxisDir_);
            if (snap_) ang = std::round(ang / (snapRotate_ * kDeg)) * snapRotate_ * kDeg;
            Quat worldRot = (Quat::fromAxisAngle(dragAxisDir_, ang) * dragWorldRot_).normalized();
            Quat parentRot = transformFromMatrix(parentWorld).rotation;
            t.rotation = (parentRot.conjugate() * worldRot).normalized();
        } else if (tool_ == "scale") {
            float f = TransformGizmo::computeDragScale(dragStartRay_, ray, dragOrigin_, dragAxisDir_);
            if (snap_) f = std::max(snapScale_, std::round(f / snapScale_) * snapScale_);
            if (!std::isfinite(f)) f = 1.0f;
            f = std::max(-1000.0f, std::min(1000.0f, f));
            if (dragAxis_ == 0) t.scale.x *= f;
            if (dragAxis_ == 1) t.scale.y *= f;
            if (dragAxis_ == 2) t.scale.z *= f;
        }
        scene_.getTransform(e) = t;
        bump();
    }
    void endGizmoDrag() {
        Entity e = entityOf(dragUid_);
        if (!e.isValid()) return;
        const Transform& now = scene_.getTransform(e);
        bool moved = !(now.position == dragBefore_.position) || !(now.scale == dragBefore_.scale) ||
                     now.rotation.x != dragBefore_.rotation.x || now.rotation.y != dragBefore_.rotation.y ||
                     now.rotation.z != dragBefore_.rotation.z || now.rotation.w != dragBefore_.rotation.w;
        if (moved) {
            session_.hierarchyEditor().commitTransform(e, dragBefore_, tool_ == "move" ? "Move Node" : tool_ == "rotate" ? "Rotate Node" : "Scale Node");
            dirty_ = true;
        }
        dragUid_ = 0;
        dragAxis_ = -1;
        bump();
    }

    // ---- line geometry ----
    static void pushLine(std::vector<float>& buf, const Vec3& a, const Vec3& b, const Vec3& c, float alpha = 1.0f) {
        buf.insert(buf.end(), {a.x, a.y, a.z, c.x, c.y, c.z, alpha, b.x, b.y, b.z, c.x, c.y, c.z, alpha});
    }
    void buildGrid() {
        if (!session_.viewport().display().showGrid) return;
        const auto& cam = session_.viewport().camera();
        float dist = std::max(1.0f, cam.distance());
        float spacing = std::pow(10.0f, std::floor(std::log10(dist / 4.0f)));
        spacing = std::max(spacing, 0.01f);
        int half = 60;
        bool flat2d = mode_ == "2d";
        Vec3 c = cam.target();
        float cx = std::round((flat2d ? c.x : c.x) / spacing) * spacing;
        float cz = std::round((flat2d ? c.y : c.z) / spacing) * spacing;
        float ext = half * spacing;
        Vec3 minor(0.33f, 0.35f, 0.4f), major(0.45f, 0.47f, 0.52f);
        auto P = [&](float a, float b) { return flat2d ? Vec3(a, b, 0.0f) : Vec3(a, 0.0f, b); };
        for (int i = -half; i <= half; ++i) {
            float x = cx + i * spacing, z = cz + i * spacing;
            long gi = std::lround(x / spacing), gj = std::lround(z / spacing);
            float fade = 1.0f - float(std::abs(i)) / float(half + 1);
            if (gi != 0) pushLine(lines_, P(x, cz - ext), P(x, cz + ext), gi % 10 == 0 ? major : minor, 0.55f * fade);
            if (gj != 0) pushLine(lines_, P(cx - ext, z), P(cx + ext, z), gj % 10 == 0 ? major : minor, 0.55f * fade);
        }
        // Axes (Godot colours): X red; Z blue in 3D, Y green in 2D.
        pushLine(lines_, P(cx - ext, 0), P(cx + ext, 0), Vec3(0.96f, 0.2f, 0.32f), 0.9f);
        pushLine(lines_, P(0, cz - ext), P(0, cz + ext), flat2d ? Vec3(0.53f, 0.84f, 0.01f) : Vec3(0.16f, 0.55f, 0.96f), 0.9f);
        if (!flat2d) pushLine(lines_, Vec3(0, 0, 0), Vec3(0, ext * 0.25f, 0), Vec3(0.53f, 0.84f, 0.01f), 0.6f);
    }
    void buildSelectionBox(const Entity& e) {
        Vec3 mn, mx;
        if (!pickBounds(e, mn, mx)) return;
        Mat4 m = scene_.worldMatrix(e);
        Vec3 c[8];
        for (int i = 0; i < 8; ++i) {
            Vec4 p = m * Vec4((i & 1) ? mx.x : mn.x, (i & 2) ? mx.y : mn.y, (i & 4) ? mx.z : mn.z, 1.0f);
            c[i] = Vec3(p.x, p.y, p.z);
        }
        static const int edges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
        for (const auto& ed : edges) pushLine(overlay_, c[ed[0]], c[ed[1]], Vec3(1.0f, 0.62f, 0.2f), 0.9f);
    }
    void buildNodeIcons() {
        forEachNode([&](const Entity& e, const NodeData& d) {
            if (!effectiveVisible(e)) return;
            Mat4 m = scene_.worldMatrix(e);
            auto X = [&](const Vec3& p) { Vec4 r = m * Vec4(p.x, p.y, p.z, 1.0f); return Vec3(r.x, r.y, r.z); };
            if (d.type == "Camera3D") {
                // Godot draws a frustum pyramid for cameras.
                float a = std::tan(d.fov * kDeg * 0.5f) * 0.8f;
                Vec3 o = X(Vec3(0, 0, 0));
                Vec3 q[4] = {X(Vec3(-a, -a * 0.6f, -0.8f)), X(Vec3(a, -a * 0.6f, -0.8f)), X(Vec3(a, a * 0.6f, -0.8f)), X(Vec3(-a, a * 0.6f, -0.8f))};
                Vec3 col(0.75f, 0.6f, 1.0f);
                for (int i = 0; i < 4; ++i) { pushLine(lines_, o, q[i], col); pushLine(lines_, q[i], q[(i + 1) % 4], col); }
                pushLine(lines_, X(Vec3(-a * 0.4f, a * 0.7f, -0.8f)), X(Vec3(0, a * 1.1f, -0.8f)), col);
                pushLine(lines_, X(Vec3(0, a * 1.1f, -0.8f)), X(Vec3(a * 0.4f, a * 0.7f, -0.8f)), col);
            } else if (d.type == "DirectionalLight3D") {
                Vec3 col(1.0f, 0.85f, 0.35f);
                for (int i = 0; i < 8; ++i) {
                    float t = float(i) / 8.0f * 2.0f * kPi;
                    pushLine(lines_, X(Vec3(std::cos(t) * 0.18f, std::sin(t) * 0.18f, 0)), X(Vec3(std::cos(t) * 0.32f, std::sin(t) * 0.32f, 0)), col);
                }
                pushLine(lines_, X(Vec3(0, 0, 0)), X(Vec3(0, 0, -1.2f)), col);
            } else if (d.mesh.empty() && d.type != "Node") {
                Vec3 col = nodeTypeIs(d.type, "Node2D") ? Vec3(0.55f, 0.65f, 1.0f) : Vec3(0.95f, 0.45f, 0.45f);
                pushLine(lines_, X(Vec3(-0.2f, 0, 0)), X(Vec3(0.2f, 0, 0)), col);
                pushLine(lines_, X(Vec3(0, -0.2f, 0)), X(Vec3(0, 0.2f, 0)), col);
                pushLine(lines_, X(Vec3(0, 0, -0.2f)), X(Vec3(0, 0, 0.2f)), col);
            }
        });
    }
    void buildGizmo() {
        if (!session_.viewport().display().showGizmos) return;
        syncGizmo();
        Viewport& vp = session_.viewport();
        const auto& g = vp.gizmo();
        float len = vp.gizmoHandleLength();
        static const Vec3 cols[3] = {Vec3(0.96f, 0.2f, 0.32f), Vec3(0.53f, 0.84f, 0.01f), Vec3(0.16f, 0.55f, 0.96f)};
        int active = drag_ == Drag::Gizmo ? dragAxis_ : hoverAxis_;
        for (int ax = 0; ax < 3; ++ax) {
            if (mode_ == "2d" && ax == 2 && tool_ != "rotate") continue;
            if (mode_ == "2d" && ax != 2 && tool_ == "rotate") continue;
            Vec3 col = ax == active ? Vec3(1.0f, 0.9f, 0.3f) : cols[ax];
            if (tool_ == "rotate") {
                Vec3 u, v;
                ringBasis(ax, g.rotation(), u, v);
                for (int i = 0; i < 64; ++i) {
                    float t0 = float(i) / 64.0f * 2.0f * kPi, t1 = float(i + 1) / 64.0f * 2.0f * kPi;
                    pushLine(overlay_, g.position() + (u * std::cos(t0) + v * std::sin(t0)) * len,
                             g.position() + (u * std::cos(t1) + v * std::sin(t1)) * len, col);
                }
                continue;
            }
            Vec3 dir = axisDirection(ax);
            Vec3 tip = g.position() + dir * len;
            pushLine(overlay_, g.position(), tip, col);
            // Arrow head (move) or cube end (scale), built from the camera basis.
            Vec3 side = dir.cross(vp.camera().forward());
            if (side.length() < 1e-4f) side = dir.cross(Vec3(0, 1, 0));
            if (side.length() < 1e-4f) side = Vec3(1, 0, 0);
            side = side.normalized() * (len * 0.08f);
            if (tool_ == "move") {
                Vec3 back = tip - dir * (len * 0.2f);
                pushLine(overlay_, tip, back + side, col);
                pushLine(overlay_, tip, back - side, col);
                pushLine(overlay_, back + side, back - side, col);
            } else {
                Vec3 up = dir.cross(side).normalized() * (len * 0.08f);
                Vec3 q[4] = {tip + side + up, tip - side + up, tip - side - up, tip + side - up};
                for (int i = 0; i < 4; ++i) pushLine(overlay_, q[i], q[(i + 1) % 4], col);
            }
        }
    }

    // ---- FM Flow (blueprints) ----
    // Engine services for Flow graphs. `preview` = editor test run: reads the
    // scene, but writes go to a shadow copy (and the log), never the scene.
    class FlowRuntimeHost : public FlowHost {
    public:
        FlowRuntimeHost(WebEditorHost& ed, std::uint64_t self, bool preview) : ed_(ed), self_(self), preview_(preview) {}
        bool exists(const std::string& n) override { return resolve(n).isValid() || shadowSpawned_.count(n); }
        Vec3 position(const std::string& n) override {
            if (auto it = shadowPos_.find(n); it != shadowPos_.end()) return it->second;
            Entity e = resolve(n);
            return e.isValid() ? ed_.scene_.getTransform(e).position : Vec3(0, 0, 0);
        }
        void setPosition(const std::string& n, const Vec3& v) override {
            if (preview_) { shadowPos_[n] = v; return; }
            Entity e = resolve(n);
            if (e.isValid()) ed_.runtimeSetProperty(e, "position", v);
            else missing(n);
        }
        Vec3 rotation(const std::string& n) override {
            if (auto it = shadowRot_.find(n); it != shadowRot_.end()) return it->second;
            Entity e = resolve(n);
            return e.isValid() ? eulerYXZFromQuat(ed_.scene_.getTransform(e).rotation) : Vec3(0, 0, 0);
        }
        void setRotation(const std::string& n, const Vec3& deg) override {
            if (preview_) { shadowRot_[n] = deg; return; }
            Entity e = resolve(n);
            if (e.isValid()) ed_.runtimeSetProperty(e, "rotation", deg);
            else missing(n);
        }
        Vec3 scale(const std::string& n) override {
            if (auto it = shadowScale_.find(n); it != shadowScale_.end()) return it->second;
            Entity e = resolve(n);
            return e.isValid() ? ed_.scene_.getTransform(e).scale : Vec3(1, 1, 1);
        }
        void setScale(const std::string& n, const Vec3& v) override {
            if (preview_) { shadowScale_[n] = v; return; }
            Entity e = resolve(n);
            if (e.isValid()) ed_.runtimeSetProperty(e, "scale", v);
            else missing(n);
        }
        void setVisible(const std::string& n, bool v) override {
            if (preview_) { note("set visible of " + n + " = " + (v ? "true" : "false")); return; }
            Entity e = resolve(n);
            if (auto it = ed_.nodes_.find(e); e.isValid() && it != ed_.nodes_.end()) it->second.visible = v;
            else missing(n);
        }
        void setColor(const std::string& n, const Vec3& c) override {
            if (preview_) { note("set color of " + n); return; }
            Entity e = resolve(n);
            if (auto it = ed_.nodes_.find(e); e.isValid() && it != ed_.nodes_.end()) it->second.color = c;
            else missing(n);
        }
        void setVelocity(const std::string& n, const Vec3& v) override {
            if (preview_) { note("set velocity of " + n); return; }
            Entity e = resolve(n);
            if (e.isValid()) ed_.runtimeSetProperty(e, "velocity", v);
            else missing(n);
        }
        void applyImpulse(const std::string& n, const Vec3& v) override {
            if (preview_) { note("apply impulse to " + n); return; }
            Entity e = resolve(n);
            if (!e.isValid()) { missing(n); return; }
            auto it = ed_.runBodies_.find(ed_.uidOf(e));
            if (ed_.runWorld_ && it != ed_.runBodies_.end())
                if (ed_.runWorld_->backend().addImpulse(it->second, v)) return;
            log("warning", "Apply Impulse: '" + ed_.scene_.getName(e) + "' has no rigid body");
        }
        std::string spawn(const std::string& type, const std::string& name) override {
            if (preview_) {
                std::string nm = name.empty() ? std::string("node") : name;
                std::string u = nm;
                for (int i = 2; shadowSpawned_.count(u) || ed_.scene_.hasName(u); ++i) u = nm + std::to_string(i);
                shadowSpawned_.insert(u);
                note("spawn " + type + " '" + u + "'");
                return u;
            }
            Entity e = ed_.runtimeCreateNode(name.empty() ? type : name);
            if (!e.isValid()) return "";
            NodeData& d = ed_.nodes_[e];
            if (findNodeType(type)) d.type = type;
            if (type.find("RigidBody") != std::string::npos) {
                d.body = "rigid";
                if (ed_.runWorld_) ed_.createRuntimeBody(e, d);
            } else if (type.find("StaticBody") != std::string::npos) {
                d.body = "static";
                if (ed_.runWorld_) ed_.createRuntimeBody(e, d);
            }
            return ed_.scene_.getName(e);
        }
        bool destroy(const std::string& n) override {
            if (preview_) { note("destroy " + n); return exists(n); }
            Entity e = resolve(n);
            if (!e.isValid()) { missing(n); return false; }
            const std::uint64_t uid = ed_.uidOf(e);
            if (uid == self_) { log("warning", "Destroy: a graph cannot destroy its own node; hiding it instead"); }
            if (auto it = ed_.runBodies_.find(uid); it != ed_.runBodies_.end()) {
                if (ed_.runWorld_) ed_.runWorld_->removeBody(it->second);
                ed_.runBodyOwner_.erase(it->second);
                ed_.runBodies_.erase(it);
            }
            ed_.runVelocity_.erase(uid);
            auto rc = std::find(ed_.runCreated_.begin(), ed_.runCreated_.end(), uid);
            if (rc != ed_.runCreated_.end() && uid != self_) {
                ed_.runCreated_.erase(rc);
                ed_.nodes_.erase(e);
                ed_.uidToEntity_.erase(uid);
                ed_.scene_.destroyEntity(e);
            } else if (auto it = ed_.nodes_.find(e); it != ed_.nodes_.end()) {
                it->second.visible = false;  // scene nodes come back when the run stops
            }
            return true;
        }
        bool keyDown(const std::string& k) override {
            const int c = flowKeyCode(k);
            return c >= 0 && ed_.keys_.count(c) > 0;
        }
        float time() override { return ed_.runTime_; }
        void log(const std::string& level, const std::string& msg) override {
            const std::string who = ed_.entityOf(self_).isValid() ? ed_.scene_.getName(ed_.entityOf(self_)) : std::string("flow");
            ed_.log(level == "error" || level == "warning" ? level : std::string("info"), "flow", (preview_ ? "[test] " : "") + who + ": " + msg);
        }
        void playSound(const std::string& clip) override {
            if (!ed_.files_.count(clip)) log("warning", "Play Sound: file not found: " + clip);
            else log("info", "play sound " + clip);
        }
        void emitSignal(const std::string& n, const std::string& signal) override {
            if (preview_) { note("emit '" + signal + "' from " + n); return; }
            Entity e = resolve(n);
            if (e.isValid()) ed_.emitSignal(ed_.uidOf(e), signal);
            else missing(n);
        }
        Entity resolve(const std::string& name) const {
            if (name.empty() || name == "self") return ed_.entityOf(self_);
            return ed_.scene_.hasName(name) ? ed_.scene_.getEntityByName(name) : nullEntity;
        }

    private:
        void missing(const std::string& n) { log("warning", "no node named '" + n + "'"); }
        void note(const std::string& what) { log("info", "(not applied in a test run) " + what); }
        WebEditorHost& ed_;
        std::uint64_t self_;
        bool preview_;
        std::map<std::string, Vec3> shadowPos_, shadowRot_, shadowScale_;
        std::set<std::string> shadowSpawned_;
    };

    // Fires `event` on every running Flow (optionally only the one on node `only`).
    void fireFlows(const std::string& event, const std::string& text, float delta, std::uint64_t only = 0) {
        for (auto& rf : runFlows_) {
            if (rf->failed || (only && rf->uid != only)) continue;
            rf->ctx.delta = delta;
            rf->ctx.eventText = text;
            const bool ok = rf->exec.fireEvent(rf->graph, rf->ctx, event);
            drainFlow(*rf, ok, "event '" + event + "'");
        }
    }
    void drainFlow(RunFlow& rf, bool ok, const std::string& what) {
        const std::string who = entityOf(rf.uid).isValid() ? scene_.getName(entityOf(rf.uid)) : rf.path;
        for (const auto& l : rf.ctx.log) log("info", "flow", who + ": " + l);
        rf.ctx.log.clear();
        if (ok) return;
        std::string where;
        if (const FlowNode* n = rf.graph.node(rf.exec.lastErrorNode())) where = " at node '" + n->label + "' (#" + std::to_string(n->id) + ")";
        const std::string msg = rf.exec.lastError().empty() ? rf.ctx.error : rf.exec.lastError();
        log("error", "flow", who + " (" + rf.path + ") " + what + where + ": " + msg + " — graph stopped");
        rf.failed = true;
    }
    void startFlows() {
        runFlows_.clear();
        for (const auto& [e, d] : nodes_) {
            if (!scene_.isAlive(e) || d.flow.empty()) continue;
            auto rf = std::make_unique<RunFlow>();
            rf->uid = d.uid;
            rf->path = d.flow;
            auto f = files_.find(d.flow);
            std::string why;
            if (f == files_.end()) why = "file not found";
            else {
                FlowDocument probe;
                if (probe.load(d.flow, f->second.data, why)) {
                    FlowGraph::MacroExpansion rep;
                    std::unique_ptr<FlowGraph> compiled = probe.graph.compile(&rep);
                    if (!rep.ok) why = "node groups do not expand: " + (rep.errors.empty() ? std::string("unknown error") : rep.errors.front());
                    else rf->graph = std::move(*compiled);
                }
            }
            if (!why.empty()) {
                log("error", "flow", scene_.getName(e) + ": cannot run " + d.flow + ": " + why);
                continue;
            }
            rf->host = std::make_unique<FlowRuntimeHost>(*this, d.uid, false);
            rf->ctx.host = rf->host.get();
            rf->ctx.self = scene_.getName(e);
            rf->ctx.echoLog = false;
            rf->ctx.seed(static_cast<unsigned>(d.uid));
            rf->graph.applyVariableDefaults(rf->ctx.blackboard);
            rf->exec.setMaxSteps(200000);
            runFlows_.push_back(std::move(rf));
        }
        if (!runFlows_.empty()) log("info", "flow", "running " + std::to_string(runFlows_.size()) + " Flow graph(s)");
        fireFlows("Ready", "", 0.0f);
    }
    void stepFlows(float dt) {
        fireFlows("Process", "", dt);
        for (auto& rf : runFlows_) {
            if (rf->failed) continue;
            const bool ok = rf->exec.tick(rf->graph, rf->ctx, dt);
            drainFlow(*rf, ok, "latent action");
        }
    }

    // Editor-side state of the Flow workspace.
    void writeFlowState(JsonWriter& w) { w.key("flow").raw(serializeJson(flow_.stateJson())); }

    bool dispatchFlow(const std::string& id, const Args& a, JsonWriter& w, std::string& err) {
        FlowDocument& d = flow_;
        if (id == "flow.catalog") {
            w.key("catalog").raw(serializeJson(flowCatalogJson(a.boolean("hidden"))));
            return true;
        }
        if (id == "flow.state") { writeFlowState(w); return true; }
        auto finish = [&] { writeFlowState(w); return true; };
        if (id == "flow.new") {
            std::string preset = a.str("preset", "Default");
            const auto names = FlowDocument::presetNames();
            if (std::find(names.begin(), names.end(), preset) == names.end()) { err = "unknown preset '" + preset + "'"; return false; }
            std::string path = a.str("path", "res://main.flow");
            if (path.size() < 6 || path.substr(path.size() - 5) != ".flow") path += ".flow";
            if (!validPath(path)) { err = "invalid path '" + path + "' (must start with res://)"; return false; }
            d.newGraph(preset);
            d.path = path;
            d.dirty = true;
            return finish();
        }
        if (id == "flow.open") {
            std::string path = a.str("path");
            auto f = files_.find(path);
            if (f == files_.end()) { err = "file not found: " + path; return false; }
            if (!d.load(path, f->second.data, err)) return false;
            log("info", "flow", "opened " + path);
            return finish();
        }
        if (id == "flow.save") {
            std::string path = a.str("path", d.path);
            if (path.size() < 6 || path.substr(path.size() - 5) != ".flow") path += ".flow";
            if (!validPath(path)) { err = "invalid path '" + path + "' (must start with res://)"; return false; }
            writeFile(path, d.text(), false);
            d.path = path;
            d.dirty = false;
            log("info", "flow", "saved " + path + " (" + std::to_string(files_[path].data.size()) + " bytes)");
            w.kv("path", path);
            return finish();
        }
        if (id == "flow.undo" || id == "flow.redo") {
            if (!(id == "flow.undo" ? d.undo(err) : d.redo(err))) return false;
            return finish();
        }
        if (id == "flow.enter") {
            if (!d.enter(a.str("scope"), err)) return false;
            return finish();
        }
        if (id == "flow.attach") {
            if (!requireEditable(err)) return false;
            std::uint64_t uid = a.id("node") ? a.id("node") : selectedUid_;
            Entity e = entityOf(uid);
            if (!e.isValid()) { err = "select a scene node to attach the flow to"; return false; }
            writeFile(d.path, d.text(), false);
            d.dirty = false;
            if (!setProperty(e, Args("{\"key\":\"flow\",\"value\":" + serializeJson(JsonValue::makeString(d.path)) + "}"), err)) return false;
            log("info", "flow", "attached " + d.path + " to " + scene_.getName(e) + " (runs when the game plays)");
            return finish();
        }
        if (id == "flow.run") {
            std::string event = a.str("event", "Ready");
            // Node groups are inlined (Orchestrator macros): run the compiled graph and
            // map its nodes back to the document's ids for the trace.
            FlowGraph::MacroExpansion rep;
            std::unique_ptr<FlowGraph> compiled = d.graph.compile(&rep);
            if (!rep.ok) { err = "node groups do not expand: " + (rep.errors.empty() ? std::string("unknown error") : rep.errors.front()); return false; }
            FlowGraph& g = *compiled;
            FlowRuntimeHost host(*this, selectedUid_, /*preview=*/true);
            FlowContext ctx;
            ctx.host = &host;
            ctx.self = entityOf(selectedUid_).isValid() ? scene_.getName(entityOf(selectedUid_)) : std::string("self");
            ctx.echoLog = false;
            ctx.delta = float(a.num("delta", 1.0 / 60.0));
            ctx.eventText = a.str("text");
            g.applyVariableDefaults(ctx.blackboard);
            FlowExecutor ex;
            ex.setMaxSteps(200000);
            int fired = 0;
            const bool ok = ex.fireEvent(g, ctx, event, &fired);
            for (const auto& l : ctx.log) log("info", "flow", "[test] " + l);
            w.kv("event", event).kv("handlers", fired).kv("steps", static_cast<long long>(ex.lastStepCount()));
            w.key("log").beginArray();
            for (const auto& l : ctx.log) w.value(l);
            w.endArray();
            // Execution counts per node id (the UI flashes nodes that ran).
            w.key("trace").beginObject();
            const auto& counts = ex.nodeExecutionCounts();
            std::map<int, long long> byId;
            for (int i = 0; i < int(counts.size()); ++i) {
                if (counts[i] <= 0 || !g.node(i)) continue;
                const int src = rep.sourceNodeId(i);
                byId[src >= 0 ? src : g.node(i)->id] += counts[i];
            }
            for (const auto& [nid, c] : byId) w.kv(std::to_string(nid), c);
            w.endObject();
            if (!ok) {
                err = ex.lastError().empty() ? ctx.error : ex.lastError();
                if (const FlowNode* n = g.node(ex.lastErrorNode())) {
                    const int src = rep.sourceNodeId(ex.lastErrorNode());
                    err += " (node '" + n->label + "' #" + std::to_string(n->id) + ")";
                    w.kv("errorNode", src >= 0 ? src : n->id);
                }
                return false;
            }
            if (fired == 0) log("warning", "flow", "no event node handles '" + event + "'");
            return finish();
        }
        if (id == "flow.var.add" || id == "flow.var.remove" || id == "flow.var.set") {
            const std::string name = a.str("name");
            if (name.empty()) { err = "variable needs a name"; return false; }
            if (id == "flow.var.remove") {
                if (!d.graph.findVariable(name)) { err = "no variable '" + name + "'"; return false; }
                d.checkpoint();
                d.graph.removeVariable(name);
                return finish();
            }
            FlowPin p;
            const std::string type = a.str("type", "float");
            p.type = PinType::None;
            for (PinType t : {PinType::Float, PinType::Int, PinType::Bool, PinType::String, PinType::Vec2, PinType::Vec3, PinType::Vec4})
                if (type == pinTypeName(t)) p.type = t;
            if (p.type == PinType::None) { err = "unknown variable type '" + type + "' (float, int, bool, string, vec2, vec3, vec4)"; return false; }
            for (char c : name) if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) { err = "invalid variable name '" + name + "'"; return false; }
            if (id == "flow.var.add" && d.graph.findVariable(name)) { err = "variable '" + name + "' already exists"; return false; }
            if (id == "flow.var.set") {
                const FlowVariable* old = d.graph.findVariable(name);
                if (!old) { err = "no variable '" + name + "'"; return false; }
                p = old->value;
            }
            if (const JsonValue* v = a.get("value"))
                if (!FlowDocument::setPinValue(p, *v, err)) return false;
            d.checkpoint();
            d.graph.declareVariable(name, p, a.str("description", id == "flow.var.set" && d.graph.findVariable(name) ? d.graph.findVariable(name)->description : std::string()));
            return finish();
        }
        // Everything below edits the current scope.
        const std::string scope = a.str("scope", d.scope());
        FlowGraph* g = d.scopeGraph(scope, err);
        if (!g) return false;
        auto idList = [&](std::vector<int>& out) {
            const JsonValue* ids = a.get("ids");
            if (!ids || ids->type() != JsonValue::Type::Array || ids->asArray().empty()) { err = "ids must be a non-empty array of node ids"; return false; }
            for (const auto& v : ids->asArray()) {
                if (v.type() != JsonValue::Type::Number || g->indexOfId(int(v.asNumber())) < 0) { err = "no node with id " + std::to_string(int(v.asNumber())); return false; }
                out.push_back(int(v.asNumber()));
            }
            return true;
        };
        if (id == "flow.add") {
            d.checkpoint();
            int nid = d.addNode(*g, a.str("type"), Vec2{float(a.num("x")), float(a.num("y"))}, a.raw(), err);
            if (nid < 0) { d.undo(err); err = err.empty() ? "cannot add node" : err; if (err == "nothing to undo") err = "cannot add node"; return false; }
            // Optional: wire it from an existing output in one step (drag a wire into empty space).
            if (a.has("fromNode")) {
                const int fromNode = int(a.num("fromNode")), fromPin = int(a.num("fromPin"));
                const int si = g->indexOfId(fromNode), ti = g->indexOfId(nid);
                if (si >= 0 && ti >= 0) {
                    const FlowNode* src = g->node(si);
                    const FlowNode* dst = g->node(ti);
                    if (fromPin >= 0 && fromPin < int(src->outputs.size()))
                        for (int k = 0; k < int(dst->inputs.size()); ++k) {
                            std::string e2;
                            if (g->canLink(si, fromPin, -1, ti, k, -1).empty() && d.connect(*g, fromNode, fromPin, nid, k, e2)) break;
                        }
                }
            }
            w.kv("id", nid);
            return finish();
        }
        if (id == "flow.connect") {
            d.checkpoint();
            if (!d.connect(*g, int(a.num("from")), int(a.num("fromPin")), int(a.num("to")), int(a.num("toPin")), err)) {
                std::string e2;
                d.undo(e2);
                return false;
            }
            return finish();
        }
        if (id == "flow.disconnect") {
            const int s = g->indexOfId(int(a.num("from"))), t = g->indexOfId(int(a.num("to")));
            d.checkpoint();
            if (!g->removeComponentWire(s, int(a.num("fromPin")), -1, t, int(a.num("toPin")), -1)) {
                std::string e2;
                d.undo(e2);
                err = "no such wire";
                return false;
            }
            return finish();
        }
        if (id == "flow.disconnect_pin") {  // all wires on one pin (alt-click)
            const int ni = g->indexOfId(int(a.num("node")));
            const int pin = int(a.num("pin"));
            const bool input = a.boolean("input", true);
            if (ni < 0) { err = "no node with id " + a.str("node"); return false; }
            std::vector<FlowWire> drop;
            for (const auto& wr : g->wires())
                if ((input && wr.targetNode == ni && wr.targetPin == pin) || (!input && wr.sourceNode == ni && wr.sourcePin == pin)) drop.push_back(wr);
            if (drop.empty()) return finish();
            d.checkpoint();
            for (const auto& wr : drop) g->removeComponentWire(wr.sourceNode, wr.sourcePin, wr.sourceComp, wr.targetNode, wr.targetPin, wr.targetComp);
            return finish();
        }
        if (id == "flow.remove") {
            std::vector<int> ids;
            if (!idList(ids)) return false;
            for (int nid : ids) {
                const FlowNode* n = g->node(g->indexOfId(nid));
                if (n && (n->type == "MacroInputs" || n->type == "MacroOutputs" || n->type == "FunctionEntry")) { err = "the group/function tunnel nodes cannot be deleted"; return false; }
            }
            d.checkpoint();
            for (int nid : ids) g->removeNode(g->indexOfId(nid));
            return finish();
        }
        if (id == "flow.move") {
            const JsonValue* moves = a.get("moves");  // [[id,x,y],...]
            if (!moves || moves->type() != JsonValue::Type::Array) { err = "moves must be [[id,x,y],...]"; return false; }
            d.checkpoint();
            for (const auto& m : moves->asArray()) {
                if (m.type() != JsonValue::Type::Array || m.asArray().size() < 3) continue;
                FlowNode* n = g->node(g->indexOfId(int(m.asArray()[0].asNumber())));
                if (n) n->position = Vec2{float(m.asArray()[1].asNumber()), float(m.asArray()[2].asNumber())};
            }
            return finish();
        }
        if (id == "flow.duplicate") {
            std::vector<int> ids, idx;
            if (!idList(ids)) return false;
            for (int nid : ids) idx.push_back(g->indexOfId(nid));
            d.checkpoint();
            auto added = g->importNodes(g->exportNodes(idx), Vec2{40.0f, 40.0f});
            w.key("ids").beginArray();
            for (int i : added) if (g->node(i)) w.value(g->node(i)->id);
            w.endArray();
            return finish();
        }
        if (id == "flow.set") {
            FlowNode* n = g->node(g->indexOfId(int(a.num("id"))));
            if (!n) { err = "no node with id " + a.str("id"); return false; }
            if (a.has("label")) {
                d.checkpoint();
                n->label = a.str("label");
                return finish();
            }
            if (a.has("enabled")) {
                d.checkpoint();
                n->mode = a.boolean("enabled") ? FlowNode::Mode::Always : FlowNode::Mode::Disabled;
                return finish();
            }
            if (a.has("breakpoint")) {
                d.checkpoint();
                n->breakpoint = a.boolean("breakpoint") ? FlowNode::Breakpoint::Enabled : FlowNode::Breakpoint::None;
                return finish();
            }
            const std::string pin = a.str("pin");
            FlowPin* p = n->getInput(pin);
            if (!p) { err = "node '" + n->label + "' has no input '" + pin + "'"; return false; }
            const JsonValue* v = a.get("value");
            if (!v) { err = "missing value"; return false; }
            FlowPin trial = *p;
            if (!FlowDocument::setPinValue(trial, *v, err)) return false;
            d.checkpoint();
            *p = trial;
            return finish();
        }
        if (id == "flow.group.collapse") {
            std::vector<int> ids;
            if (!idList(ids)) return false;
            const std::string name = a.str("name", "Group");
            d.checkpoint();
            const int inst = flowCollapseToGroup(d.graph, *g, ids, name, err);
            if (inst < 0) { std::string e2; d.undo(e2); return false; }
            w.kv("id", inst);
            return finish();
        }
        if (id == "flow.group.expand") {
            d.checkpoint();
            std::vector<int> added = flowExpandGroup(d.graph, *g, int(a.num("id")), err);
            if (!err.empty()) { std::string e2; d.undo(e2); return false; }
            w.key("ids").beginArray();
            for (int i : added) w.value(i);
            w.endArray();
            return finish();
        }
        if (id == "flow.group.rename") {
            const std::string from = a.str("name"), to = a.str("to");
            if (!d.graph.findMacro(from)) { err = "no node group '" + from + "'"; return false; }
            d.checkpoint();
            if (!d.graph.renameMacro(from, to)) { std::string e2; d.undo(e2); err = "cannot rename group to '" + to + "'"; return false; }
            if (d.scope() == "group:" + from) d.enter("group:" + to, err);
            return finish();
        }
        err = "unknown flow command '" + id + "'";
        return false;
    }

    // ---- runtime ----
    bool startGame(std::string& err) {
        playBackup_.clear();
        runCreated_.clear();
        runBodies_.clear();
        runBodyOwner_.clear();
        runVelocity_.clear();
        runScripts_.clear();
        runFlows_.clear();
        {
            physics::WorldSettings ws;
            ws.gravity = Vec3(0.0f, -settings_.gravity, 0.0f);
            std::string perr;
            runWorld_ = physics::PhysicsWorld::create(settings_.physicsBackend, ws, perr);
            if (!runWorld_) {
                // No silent fallback to another solver: the run does not start.
                err = "cannot run: " + perr;
                log("error", "physics", err);
                return false;
            }
        }
        for (const auto& [e, d] : nodes_) {
            if (!scene_.isAlive(e)) continue;
            playBackup_[d.uid] = PlayBackup{scene_.getTransform(e), d, d.visible};
        }
        for (auto& [e, d] : nodes_) {
            if (!scene_.isAlive(e) || d.body == "none") continue;
            createRuntimeBody(e, d);
        }
        playState_ = PlayState::Playing;
        runTime_ = 0.0f;
        physicsAccum_ = 0.0f;
        log("info", "editor", "running scene \"" + sceneTitle() + "\" (" + std::to_string(nodes_.size()) + " nodes, " +
                                  std::to_string(runBodies_.size()) + " bodies, " + runWorld_->backend().displayName() + ")");
        // Scripts: run the top level once (Godot _ready order: children first).
        std::vector<std::uint64_t> order;
        HierarchyView hv(&scene_);
        hv.setOrderKey([this](const Entity& e) { auto it = nodes_.find(e); return it == nodes_.end() ? 0ull : static_cast<unsigned long long>(it->second.uid); });
        for (const auto& f : hv.flatList()) order.push_back(uidOf(f.entity));
        for (auto it = order.rbegin(); it != order.rend(); ++it) {
            const NodeData* d = nodeData(*it);
            if (!d || d->script.empty()) continue;
            RunScript rs;
            rs.uid = *it;
            rs.interp = std::make_unique<ScriptInterpreter>();
            rs.host = std::make_unique<RuntimeHost>(*this, *it);
            rs.interp->setHost(rs.host.get());
            rs.interp->setMaxSteps(200000);
            bindNatives(*rs.interp, *it);
            std::string name = scene_.getName(entityOf(*it));
            if (!rs.interp->load(d->script)) {
                for (const auto& er : rs.interp->errors()) log("error", "script", name + ":" + std::to_string(er.line) + ": " + er.message);
                rs.failed = true;
            } else if (!rs.interp->run()) {
                for (const auto& er : rs.interp->errors()) log("error", "script", name + ":" + std::to_string(er.line) + ": " + er.message);
                rs.failed = true;
            }
            rs.hasUpdate = !rs.failed && rs.interp->hasFunction("update");
            runScripts_.push_back(std::move(rs));
        }
        for (auto it = order.rbegin(); it != order.rend(); ++it) emitSignal(*it, "ready");
        startFlows();
        bump();
        return true;
    }

    void createRuntimeBody(const Entity& e, const NodeData& d) {
        Transform wt = transformFromMatrix(scene_.worldMatrix(e));
        Vec3 s(std::fabs(wt.scale.x), std::fabs(wt.scale.y), std::fabs(wt.scale.z));
        physics::BodyDesc bd;
        physics::ShapeDesc& c = bd.shape;
        if (d.mesh == "sphere" || d.mesh == "quadsphere" || d.mesh == "torus" || d.mesh.empty()) {
            c.type = physics::ShapeDesc::Type::Sphere;
            c.radius = 0.5f * std::max({s.x, s.y, s.z});
        } else if (d.mesh == "cylinder" || d.mesh == "capsule" || d.mesh == "cone") {
            c.type = physics::ShapeDesc::Type::Cylinder;
            c.radius = 0.5f * std::max(s.x, s.z);
            c.halfHeight = 0.5f * s.y;
        } else if (d.mesh == "plane" || d.mesh == "quad" || d.mesh == "triangle" || d.mesh == "circle" || d.mesh == "polygon" || d.mesh == "star" || d.mesh == "diamond") {
            c.type = physics::ShapeDesc::Type::Box;
            c.halfExtents = d.mesh == "plane" ? Vec3(0.5f * s.x, 0.05f, 0.5f * s.z) : Vec3(0.5f * s.x, 0.5f * s.y, 0.05f);
        } else {
            c.type = physics::ShapeDesc::Type::Box;
            c.halfExtents = Vec3(0.5f * s.x, 0.5f * s.y, 0.5f * s.z);
        }
        bd.motion = d.body == "static" ? physics::MotionType::Static : physics::MotionType::Dynamic;
        bd.position = wt.position;
        bd.rotation = wt.rotation;
        bd.mass = d.mass;
        bd.restitution = d.restitution;
        bd.friction = d.friction;
        std::string perr;
        const physics::BodyId id = runWorld_->backend().createBody(bd, perr);
        if (id == physics::kInvalidBody) {
            log("error", "physics", scene_.getName(e) + ": " + perr);
            return;
        }
        runBodies_[d.uid] = id;
        runBodyOwner_[id] = d.uid;
    }

    void bindNatives(ScriptInterpreter& in, std::uint64_t self) {
        auto arg = [](const std::vector<ScriptValue>& a, std::size_t i) { return i < a.size() ? a[i].asNumber() : 0.0f; };
        in.registerFunction("translate", [this, self, arg](const std::vector<ScriptValue>& a) {
            Entity e = entityOf(self);
            if (e.isValid()) {
                Vec3 d(arg(a, 0), arg(a, 1), arg(a, 2));
                Transform& t = scene_.getTransform(e);
                t.position += d;
                syncBodyFromTransform(self);
            }
            return ScriptValue(0.0f);
        });
        in.registerFunction("rotate", [this, self, arg](const std::vector<ScriptValue>& a) {
            Entity e = entityOf(self);
            if (e.isValid()) {
                Transform& t = scene_.getTransform(e);
                t.rotation = (t.rotation * quatFromEulerYXZ(Vec3(arg(a, 0), arg(a, 1), arg(a, 2)))).normalized();
                syncBodyFromTransform(self);
            }
            return ScriptValue(0.0f);
        });
        in.registerFunction("set_velocity", [this, self, arg](const std::vector<ScriptValue>& a) {
            Entity e = entityOf(self);
            if (e.isValid()) runtimeSetProperty(e, "velocity", Vec3(arg(a, 0), arg(a, 1), arg(a, 2)));
            return ScriptValue(0.0f);
        });
        in.registerFunction("impulse", [this, self, arg](const std::vector<ScriptValue>& a) {
            auto it = runBodies_.find(self);
            if (runWorld_ && it != runBodies_.end())
                runWorld_->backend().addImpulse(it->second, Vec3(arg(a, 0), arg(a, 1), arg(a, 2)));
            return ScriptValue(0.0f);
        });
        auto pos = [this, self](int i) {
            Entity e = entityOf(self);
            if (!e.isValid()) return ScriptValue(0.0f);
            Vec3 p = scene_.getTransform(e).position;
            return ScriptValue(i == 0 ? p.x : i == 1 ? p.y : p.z);
        };
        in.registerFunction("pos_x", [pos](const std::vector<ScriptValue>&) { return pos(0); });
        in.registerFunction("pos_y", [pos](const std::vector<ScriptValue>&) { return pos(1); });
        in.registerFunction("pos_z", [pos](const std::vector<ScriptValue>&) { return pos(2); });
        in.registerFunction("time", [this](const std::vector<ScriptValue>&) { return ScriptValue(runTime_); });
        in.registerFunction("key", [this](const std::vector<ScriptValue>& a) {
            if (a.empty()) return ScriptValue(false);
            int code = 0;
            if (a[0].isString()) {
                const std::string& s = a[0].asStringRef();
                if (s == "left") code = 37; else if (s == "up") code = 38; else if (s == "right") code = 39;
                else if (s == "down") code = 40; else if (s == "space") code = 32;
                else if (!s.empty()) code = std::toupper(static_cast<unsigned char>(s[0]));
            } else {
                code = int(a[0].asNumber());
            }
            return ScriptValue(keys_.count(code) > 0);
        });
        in.registerFunction("emit", [this, self](const std::vector<ScriptValue>& a) {
            if (!a.empty() && a[0].isString()) emitSignal(self, a[0].asStringRef());
            return ScriptValue(0.0f);
        });
    }

    void syncBodyFromTransform(std::uint64_t uid) {
        auto it = runBodies_.find(uid);
        if (!runWorld_ || it == runBodies_.end()) return;
        Entity e = entityOf(uid);
        Transform wt = transformFromMatrix(scene_.worldMatrix(e));
        runWorld_->backend().setTransform(it->second, wt.position, wt.rotation, true);
    }

    Entity runtimeCreateNode(const std::string& name) {
        Entity parent = nullEntity;
        HierarchyView hv(&scene_);
        auto tree = hv.buildTree();
        if (!tree.empty()) parent = tree[0].entity;
        Entity e = scene_.createEntity();
        scene_.setName(e, session_.hierarchyEditor().uniqueName(name.empty() ? std::string("node") : name));
        if (parent.isValid()) scene_.getHierarchy(e).parent = parent;
        NodeData d;
        d.uid = nextUid_++;
        d.type = "MeshInstance3D";
        d.mesh = "box";
        d.color = Vec3(0.4f, 0.8f, 0.55f);
        bindNode(e, d);
        runCreated_.push_back(d.uid);
        return e;
    }

    void runtimeSetProperty(const Entity& e, const std::string& prop, const Vec3& v) {
        Transform& t = scene_.getTransform(e);
        std::uint64_t uid = uidOf(e);
        if (prop == "position") { t.position = v; syncBodyFromTransform(uid); }
        else if (prop == "scale") t.scale = v;
        else if (prop == "rotation") { t.rotation = quatFromEulerYXZ(v); syncBodyFromTransform(uid); }
        else if (prop == "velocity") {
            auto it = runBodies_.find(uid);
            if (!(runWorld_ && it != runBodies_.end() && runWorld_->backend().setLinearVelocity(it->second, v)))
                runVelocity_[uid] = v;
        }
    }

    void emitSignal(std::uint64_t from, const std::string& signal, const std::string& text = "") {
        const NodeData* d = nodeData(from);
        if (!d) return;
        // Flow graphs on the emitting node: body signals map to the gameplay
        // events, any other signal fires the custom Event of the same name.
        if (signal == "body_entered") fireFlows("BodyEntered", text, 0.0f, from);
        else if (signal == "body_exited") fireFlows("BodyExited", text, 0.0f, from);
        else if (signal != "ready") fireFlows(signal, text, 0.0f, from);
        for (const auto& c : d->connections) {
            if (c.signal != signal) continue;
            for (auto& rs : runScripts_) {
                if (rs.uid != c.target || rs.failed) continue;
                if (!rs.interp->hasFunction(c.method)) {
                    log("warning", "script", scene_.getName(entityOf(c.target)) + ": signal '" + signal + "' targets missing function '" + c.method + "'");
                    continue;
                }
                rs.interp->call(c.method, {});
                if (!rs.interp->errors().empty()) {
                    for (const auto& er : rs.interp->errors())
                        log("error", "script", scene_.getName(entityOf(rs.uid)) + ":" + std::to_string(er.line) + ": " + er.message);
                    rs.failed = true;
                }
            }
        }
    }

    void stepGame(float dt) {
        if (!runWorld_) return;
        const float fixed = 1.0f / float(std::max(10, settings_.physicsFps));
        physicsAccum_ += dt;
        int steps = 0;
        while (physicsAccum_ >= fixed && steps < 8) {
            // Contact begin/end events come from physics::CollisionSystem (it keeps
            // pairs between two sleeping bodies, so a resting stack does not "exit").
            // The events are copied because scripts may destroy bodies from a handler.
            const std::vector<physics::CollisionSystem::Event> events = runWorld_->step(fixed);
            for (const auto& ev : events) {
                const char* sig = ev.entered ? "body_entered" : "body_exited";
                emitBody(ev.a, ev.b, sig);
                emitBody(ev.b, ev.a, sig);
            }
            fireFlows("PhysicsProcess", "", fixed);
            physicsAccum_ -= fixed;
            ++steps;
        }
        if (steps == 8) physicsAccum_ = 0.0f;
        // Bodies -> transforms (world -> parent-local).
        for (const auto& [uid, id] : runBodies_) {
            Entity e = entityOf(uid);
            physics::BodyState bs;
            if (!e.isValid() || !runWorld_->backend().getState(id, bs) || bs.motion != physics::MotionType::Dynamic) continue;
            Entity parent = scene_.getHierarchy(e).parent;
            Mat4 parentWorld = (parent.isValid() && scene_.isAlive(parent)) ? scene_.worldMatrix(parent) : Mat4::identity();
            Transform& t = scene_.getTransform(e);
            Transform wt = transformFromMatrix(scene_.worldMatrix(e));
            Transform nw;
            nw.position = bs.position;
            nw.rotation = bs.rotation;
            nw.scale = wt.scale;
            Transform local = transformFromMatrix(parentWorld.inverse() * nw.toMatrix());
            t.position = local.position;
            t.rotation = local.rotation;
        }
        for (const auto& [uid, v] : runVelocity_) {
            Entity e = entityOf(uid);
            if (e.isValid()) scene_.getTransform(e).position += v * dt;
        }
        for (auto& rs : runScripts_) {
            if (rs.failed || !rs.hasUpdate) continue;
            rs.interp->setDelta(dt);
            rs.interp->call("update", {ScriptValue(dt)});
            if (!rs.interp->errors().empty()) {
                for (const auto& er : rs.interp->errors())
                    log("error", "script", scene_.getName(entityOf(rs.uid)) + ":" + std::to_string(er.line) + ": " + er.message + " (script stopped)");
                rs.failed = true;
            }
        }
        stepFlows(dt);
    }

    void emitBody(std::uint32_t body, std::uint32_t other, const char* signal) {
        auto it = runBodyOwner_.find(body);
        if (it == runBodyOwner_.end()) return;
        auto ot = runBodyOwner_.find(other);
        Entity oe = ot == runBodyOwner_.end() ? nullEntity : entityOf(ot->second);
        emitSignal(it->second, signal, oe.isValid() ? scene_.getName(oe) : std::string());
    }

    void stopGame() {
        if (playState_ == PlayState::Stopped) return;
        runScripts_.clear();
        runFlows_.clear();
        // Remove script-created nodes, restore everything else.
        for (std::uint64_t uid : runCreated_) {
            Entity e = entityOf(uid);
            if (!e.isValid()) continue;
            nodes_.erase(e);
            uidToEntity_.erase(uid);
            scene_.destroyEntity(e);
        }
        for (const auto& [uid, b] : playBackup_) {
            Entity e = entityOf(uid);
            if (!e.isValid()) continue;
            scene_.getTransform(e) = b.transform;
            nodes_[e] = b.data;
        }
        if (selectedUid_ && !entityOf(selectedUid_).isValid()) select(0);
        runCreated_.clear();
        playBackup_.clear();
        runBodies_.clear();
        runBodyOwner_.clear();
        runVelocity_.clear();
        runWorld_.reset();
        playState_ = PlayState::Stopped;
        keys_.clear();
        log("info", "editor", "stopped after " + std::to_string(runTime_).substr(0, 5) + " s");
        bump();
    }
};

} // namespace web
} // namespace fm
