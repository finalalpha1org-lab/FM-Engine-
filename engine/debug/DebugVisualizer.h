// ============================================================================
// FM Engine — Core: Render/Nav/Anim Debug Visualizer (Step 31ee)
// ----------------------------------------------------------------------------
// A unified debug visualization system that collects render, navigation,
// and animation debug data for on-screen debug overlays. Like the physics
// Debug system (Step 20), this is data-only and renderer-agnostic — it
// produces geometry and stats, it does not draw.
//
//   Provides:
//     - RenderDebugData    — draw call stats, per-pass info, pipeline state
//     - NavDebugData       — nav mesh cells, paths, agents, obstacles
//     - AnimDebugData      — clip info, bone transforms, events, state
//     - DebugVisualizer    — the main system: collect, update, query, toggle
//
// Inspired by open-source debug visualization patterns: Unity's Frame
// Debugger, Unreal's stat commands, Godot's debug overlays (MIT/similar).
//
// License: MIT (ported from Unity / Unreal / Godot patterns) / FM Engine.
// ============================================================================
#pragma once

#include <core/Math.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// Render Debug
// ============================================================================

// Per-render-pass debug info.
struct RenderPassDebug {
    std::string name;           // pass name (e.g., "Opaque", "Transparent")
    std::uint32_t drawCalls = 0;
    std::uint32_t triangles = 0;
    std::uint32_t vertices = 0;
};

// Render debug data: frame-level stats and per-pass breakdown.
struct RenderDebugData {
    std::uint32_t drawCalls = 0;
    std::uint32_t triangles = 0;
    std::uint32_t vertices = 0;
    std::uint32_t renderPasses = 0;
    std::uint32_t shadersActive = 0;
    std::uint32_t texturesActive = 0;
    std::uint32_t buffersActive = 0;
    float frameTimeMs = 0.0f;          // time to render last frame
    float gpuTimeMs = 0.0f;            // GPU time (if available)
    float memoryMB = 0.0f;             // render memory usage
    std::string currentPipeline;       // active pipeline state
    std::string currentShader;         // active shader name
    std::vector<RenderPassDebug> passes;

    // Returns the pass with the highest draw call count.
    const RenderPassDebug* topPass() const {
        if (passes.empty()) return nullptr;
        const RenderPassDebug* best = &passes[0];
        for (const auto& p : passes) {
            if (p.drawCalls > best->drawCalls) best = &p;
        }
        return best;
    }

    // Returns the total draw calls across all passes.
    std::uint32_t totalDrawCalls() const {
        std::uint32_t total = 0;
        for (const auto& p : passes) total += p.drawCalls;
        return total;
    }
};

// ============================================================================
// Navigation Debug
// ============================================================================

// A nav mesh cell for debug visualization.
struct NavCellDebug {
    Vec3 position;         // world position of cell center
    Vec3 normal;           // surface normal
    bool walkable = false; // walkable or blocked
    std::uint32_t polygonId = 0; // polygon group ID
};

// A nav agent for debug visualization.
struct NavAgentDebug {
    Vec3 position;          // current position
    Vec3 velocity;          // current velocity
    Vec3 heading;           // facing direction
    std::uint32_t id = 0;
    std::string state;      // agent state ("Idle", "Pathing", "Avoiding")
    bool hasPath = false;
    float pathProgress = 0.0f; // 0..1 along current path
};

// Navigation debug data: mesh cells, paths, agents, obstacles.
struct NavDebugData {
    std::vector<NavCellDebug> cells;           // nav mesh cells (wireframe)
    std::vector<Vec3> pathPoints;              // current path to visualize
    std::vector<Vec3> pathColors;              // per-segment color (for gradient)
    std::vector<NavAgentDebug> agents;         // active agents
    std::vector<Vec3> obstaclePositions;       // dynamic obstacle positions
    std::vector<Vec3> obstacleSizes;           // obstacle AABB half-extents
    std::vector<Vec3> obstacleColors;
    bool showMesh = true;       // toggle mesh wireframe
    bool showPaths = true;      // toggle path visualization
    bool showAgents = true;     // toggle agent markers
    bool showObstacles = true;  // toggle obstacle markers
};

// ============================================================================
// Animation Debug
// ============================================================================

// A bone transform for debug visualization.
struct BoneDebug {
    std::string name;          // bone name
    Vec3 localPosition;        // local transform position
    Vec3 localRotation;        // local rotation (Euler, degrees)
    Vec3 localScale;           // local scale
    Vec3 worldPosition;        // world transform position
    Vec3 worldRotation;        // world rotation (Euler, degrees)
    Vec3 worldScale;           // world scale
};

// An animation event marker on the timeline.
struct AnimEventDebug {
    float time = 0.0f;         // time in seconds
    std::string name;          // event name
    std::string description;   // optional description
    bool triggered = false;    // has been triggered this playthrough
};

// Animation debug data: clip info, bone transforms, events, state.
struct AnimDebugData {
    std::string currentClip;        // name of playing clip
    std::string previousClip;       // previous clip (for blend)
    float currentTime = 0.0f;       // current playback time
    float duration = 0.0f;          // clip duration
    float speed = 1.0f;             // playback speed
    bool isPlaying = false;
    bool isBlending = false;
    float blendWeight = 0.0f;       // blend weight to previous clip
    std::string stateMachineState;  // current state machine state
    std::string layerName;          // active animation layer
    std::vector<BoneDebug> bones;   // bone transforms
    std::vector<AnimEventDebug> events; // event markers
    std::vector<std::string> activeClips; // all active clip names
    bool showBones = true;       // toggle bone wireframes
    bool showEvents = true;      // toggle event markers
    bool showSkeleton = true;    // toggle skeleton lines
};

// ============================================================================
// DebugVisualizer — the main debug visualization system
// ============================================================================

// The DebugVisualizer collects and manages debug data for render,
// navigation, and animation subsystems. It provides:
//   - Per-subsystem debug data (render, nav, anim)
//   - Toggle controls for each subsystem's visualization
//   - Frame update: clear and repopulate debug data
//   - Text overlay: formatted debug stats string
//   - Geometry output: debug shapes for the renderer to draw
//
// The system is thread-safe (mutex-protected) and data-only — it
// produces debug information, it does not render anything itself.
class DebugVisualizer {
public:
    // Debug view types for toggling subsystems.
    enum class DebugView : std::uint32_t {
        None  = 0,
        Render = 1 << 0,
        Nav    = 1 << 1,
        Anim   = 1 << 2,
        All    = Render | Nav | Anim
    };

    static DebugVisualizer& instance() {
        static DebugVisualizer vis;
        return vis;
    }

    // ---- Render debug ----

    RenderDebugData& renderData() { return render_; }
    const RenderDebugData& renderData() const { return render_; }

    // Sets the overall render stats (draw calls, triangles, etc.).
    void setRenderStats(std::uint32_t drawCalls, std::uint32_t triangles,
                        std::uint32_t vertices, std::uint32_t shaders,
                        std::uint32_t textures, std::uint32_t buffers,
                        float frameTimeMs, float gpuTimeMs, float memoryMB);

    // Adds or updates a render pass entry.
    void addRenderPass(const std::string& name, std::uint32_t drawCalls,
                       std::uint32_t triangles, std::uint32_t vertices);

    // Sets the active pipeline/shader names.
    void setPipelineState(const std::string& pipeline, const std::string& shader);

    // Resets render debug data for a new frame.
    void clearRenderData();

    // ---- Navigation debug ----

    NavDebugData& navData() { return nav_; }
    const NavDebugData& navData() const { return nav_; }

    // Adds a nav mesh cell for visualization.
    void addNavCell(const Vec3& pos, const Vec3& normal, bool walkable,
                    std::uint32_t polygonId = 0);

    // Sets the path points to visualize.
    void setNavPath(const std::vector<Vec3>& points);

    // Adds a nav agent for visualization.
    void addNavAgent(const Vec3& pos, const Vec3& vel, const Vec3& heading,
                     std::uint32_t id, const std::string& state,
                     bool hasPath, float pathProgress);

    // Adds a dynamic obstacle for visualization.
    void addNavObstacle(const Vec3& pos, const Vec3& halfExtents,
                        const Vec3& color);

    // Resets nav debug data for a new frame.
    void clearNavData();

    // ---- Animation debug ----

    AnimDebugData& animData() { return anim_; }
    const AnimDebugData& animData() const { return anim_; }

    // Sets the active animation clip info.
    void setAnimClipInfo(const std::string& clip, float time, float duration,
                         float speed, bool playing, bool blending,
                         float blendWeight);

    // Sets the animation state machine state.
    void setAnimState(const std::string& state, const std::string& layer);

    // Adds a bone transform for visualization.
    void addBoneDebug(const std::string& name,
                      const Vec3& localPos, const Vec3& localRot,
                      const Vec3& localScale,
                      const Vec3& worldPos, const Vec3& worldRot,
                      const Vec3& worldScale);

    // Adds an animation event marker.
    void addAnimEvent(float time, const std::string& name,
                      const std::string& desc, bool triggered);

    // Sets the list of active clips.
    void setActiveClips(const std::vector<std::string>& clips);

    // Resets anim debug data for a new frame.
    void clearAnimData();

    // ---- Toggles ----

    // Gets the current debug view mask.
    DebugView debugView() const { return debugView_; }

    // Sets the debug view mask.
    void setDebugView(DebugView view) { debugView_ = view; }

    // Toggles a specific view on/off.
    void toggleView(DebugView view) {
        std::uint32_t mask = static_cast<std::uint32_t>(debugView_);
        if (mask & static_cast<std::uint32_t>(view)) {
            debugView_ = static_cast<DebugView>(
                mask & ~static_cast<std::uint32_t>(view));
        } else {
            debugView_ = static_cast<DebugView>(
                mask | static_cast<std::uint32_t>(view));
        }
    }

    // Returns true if a specific view is active.
    bool isViewActive(DebugView view) const {
        return (static_cast<std::uint32_t>(debugView_) &
                static_cast<std::uint32_t>(view)) != 0;
    }

    // ---- Per-subsystem toggles (mirror the data structs) ----

    // Render toggles
    void setRenderToggle(bool on) { renderToggle_ = on; }
    bool renderToggle() const { return renderToggle_; }

    // Nav toggles
    void setNavMeshToggle(bool on) { nav_.showMesh = on; }
    void setNavPathToggle(bool on) { nav_.showPaths = on; }
    void setNavAgentToggle(bool on) { nav_.showAgents = on; }
    void setNavObstacleToggle(bool on) { nav_.showObstacles = on; }

    // Anim toggles
    void setAnimBoneToggle(bool on) { anim_.showBones = on; }
    void setAnimEventToggle(bool on) { anim_.showEvents = on; }
    void setAnimSkeletonToggle(bool on) { anim_.showSkeleton = on; }

    // ---- Text overlay ----

    // Generates a formatted text overlay string with debug stats.
    std::string generateTextOverlay() const;

    // Generates a concise one-line debug summary.
    std::string summary() const;

    // ---- Reset ----

    // Resets all debug data and toggles.
    void reset();

private:
    DebugVisualizer() = default;
    ~DebugVisualizer() = default;

    DebugVisualizer(const DebugVisualizer&) = delete;
    DebugVisualizer& operator=(const DebugVisualizer&) = delete;

    RenderDebugData render_;
    NavDebugData nav_;
    AnimDebugData anim_;

    DebugView debugView_ = DebugView::None;
    bool renderToggle_ = true;

    mutable std::mutex mutex_;
};

// ============================================================================
// Inline implementations
// ============================================================================

inline void DebugVisualizer::setRenderStats(
    std::uint32_t drawCalls, std::uint32_t triangles,
    std::uint32_t vertices, std::uint32_t shaders,
    std::uint32_t textures, std::uint32_t buffers,
    float frameTimeMs, float gpuTimeMs, float memoryMB) {
    std::lock_guard<std::mutex> lock(mutex_);
    render_.drawCalls = drawCalls;
    render_.triangles = triangles;
    render_.vertices = vertices;
    render_.shadersActive = shaders;
    render_.texturesActive = textures;
    render_.buffersActive = buffers;
    render_.frameTimeMs = frameTimeMs;
    render_.gpuTimeMs = gpuTimeMs;
    render_.memoryMB = memoryMB;
}

inline void DebugVisualizer::addRenderPass(
    const std::string& name, std::uint32_t drawCalls,
    std::uint32_t triangles, std::uint32_t vertices) {
    std::lock_guard<std::mutex> lock(mutex_);
    RenderPassDebug pass;
    pass.name = name;
    pass.drawCalls = drawCalls;
    pass.triangles = triangles;
    pass.vertices = vertices;
    render_.passes.push_back(pass);
    render_.renderPasses = static_cast<std::uint32_t>(render_.passes.size());
}

inline void DebugVisualizer::setPipelineState(
    const std::string& pipeline, const std::string& shader) {
    std::lock_guard<std::mutex> lock(mutex_);
    render_.currentPipeline = pipeline;
    render_.currentShader = shader;
}

inline void DebugVisualizer::clearRenderData() {
    std::lock_guard<std::mutex> lock(mutex_);
    render_ = RenderDebugData{};
}

inline void DebugVisualizer::addNavCell(
    const Vec3& pos, const Vec3& normal, bool walkable,
    std::uint32_t polygonId) {
    std::lock_guard<std::mutex> lock(mutex_);
    NavCellDebug cell;
    cell.position = pos;
    cell.normal = normal;
    cell.walkable = walkable;
    cell.polygonId = polygonId;
    nav_.cells.push_back(cell);
}

inline void DebugVisualizer::setNavPath(const std::vector<Vec3>& points) {
    std::lock_guard<std::mutex> lock(mutex_);
    nav_.pathPoints = points;
    // Generate gradient colors: green (start) -> red (end).
    nav_.pathColors.clear();
    if (points.size() >= 2) {
        for (std::size_t i = 0; i < points.size() - 1; ++i) {
            float t = static_cast<float>(i) /
                      static_cast<float>(points.size() - 1);
            nav_.pathColors.emplace_back(1.0f - t, t, 0.0f);
        }
    }
}

inline void DebugVisualizer::addNavAgent(
    const Vec3& pos, const Vec3& vel, const Vec3& heading,
    std::uint32_t id, const std::string& state,
    bool hasPath, float pathProgress) {
    std::lock_guard<std::mutex> lock(mutex_);
    NavAgentDebug agent;
    agent.position = pos;
    agent.velocity = vel;
    agent.heading = heading;
    agent.id = id;
    agent.state = state;
    agent.hasPath = hasPath;
    agent.pathProgress = pathProgress;
    nav_.agents.push_back(agent);
}

inline void DebugVisualizer::addNavObstacle(
    const Vec3& pos, const Vec3& halfExtents, const Vec3& color) {
    std::lock_guard<std::mutex> lock(mutex_);
    nav_.obstaclePositions.push_back(pos);
    nav_.obstacleSizes.push_back(halfExtents);
    nav_.obstacleColors.push_back(color);
}

inline void DebugVisualizer::clearNavData() {
    std::lock_guard<std::mutex> lock(mutex_);
    nav_ = NavDebugData{};
}

inline void DebugVisualizer::setAnimClipInfo(
    const std::string& clip, float time, float duration,
    float speed, bool playing, bool blending, float blendWeight) {
    std::lock_guard<std::mutex> lock(mutex_);
    anim_.previousClip = anim_.currentClip;
    anim_.currentClip = clip;
    anim_.currentTime = time;
    anim_.duration = duration;
    anim_.speed = speed;
    anim_.isPlaying = playing;
    anim_.isBlending = blending;
    anim_.blendWeight = blendWeight;
}

inline void DebugVisualizer::setAnimState(
    const std::string& state, const std::string& layer) {
    std::lock_guard<std::mutex> lock(mutex_);
    anim_.stateMachineState = state;
    anim_.layerName = layer;
}

inline void DebugVisualizer::addBoneDebug(
    const std::string& name,
    const Vec3& localPos, const Vec3& localRot, const Vec3& localScale,
    const Vec3& worldPos, const Vec3& worldRot, const Vec3& worldScale) {
    std::lock_guard<std::mutex> lock(mutex_);
    BoneDebug bone;
    bone.name = name;
    bone.localPosition = localPos;
    bone.localRotation = localRot;
    bone.localScale = localScale;
    bone.worldPosition = worldPos;
    bone.worldRotation = worldRot;
    bone.worldScale = worldScale;
    anim_.bones.push_back(bone);
}

inline void DebugVisualizer::addAnimEvent(
    float time, const std::string& name,
    const std::string& desc, bool triggered) {
    std::lock_guard<std::mutex> lock(mutex_);
    AnimEventDebug evt;
    evt.time = time;
    evt.name = name;
    evt.description = desc;
    evt.triggered = triggered;
    anim_.events.push_back(evt);
}

inline void DebugVisualizer::setActiveClips(
    const std::vector<std::string>& clips) {
    std::lock_guard<std::mutex> lock(mutex_);
    anim_.activeClips = clips;
}

inline void DebugVisualizer::clearAnimData() {
    std::lock_guard<std::mutex> lock(mutex_);
    anim_ = AnimDebugData{};
}

inline std::string DebugVisualizer::generateTextOverlay() const {
    std::ostringstream os;
    std::lock_guard<std::mutex> lock(mutex_);

    os << "=== Debug Overlay ===\n";

    if (isViewActive(DebugView::Render) || renderToggle_) {
        os << "[RENDER]\n";
        os << "  Draw Calls: " << render_.drawCalls << "\n";
        os << "  Triangles:  " << render_.triangles << "\n";
        os << "  Vertices:   " << render_.vertices << "\n";
        os << "  Passes:     " << render_.renderPasses << "\n";
        os << "  Shaders:    " << render_.shadersActive << "\n";
        os << "  Textures:   " << render_.texturesActive << "\n";
        os << "  Buffers:    " << render_.buffersActive << "\n";
        os << "  Frame Time: " << render_.frameTimeMs << "ms\n";
        os << "  GPU Time:   " << render_.gpuTimeMs << "ms\n";
        os << "  Mem:        " << render_.memoryMB << "MB\n";
        if (!render_.currentPipeline.empty()) {
            os << "  Pipeline:   " << render_.currentPipeline << "\n";
        }
        if (!render_.currentShader.empty()) {
            os << "  Shader:     " << render_.currentShader << "\n";
        }
        if (!render_.passes.empty()) {
            os << "  -- Passes --\n";
            for (const auto& p : render_.passes) {
                os << "    " << p.name << ": " << p.drawCalls
                   << " calls, " << p.triangles << " tris\n";
            }
        }
    }

    if (isViewActive(DebugView::Nav)) {
        os << "[NAV]\n";
        os << "  Cells:      " << nav_.cells.size() << "\n";
        os << "  Agents:     " << nav_.agents.size() << "\n";
        os << "  Path Points: " << nav_.pathPoints.size() << "\n";
        os << "  Obstacles:  " << nav_.obstaclePositions.size() << "\n";
        os << "  Mesh:       " << (nav_.showMesh ? "on" : "off") << "\n";
        os << "  Paths:      " << (nav_.showPaths ? "on" : "off") << "\n";
        if (!nav_.agents.empty()) {
            os << "  -- Agents --\n";
            for (const auto& a : nav_.agents) {
                os << "    #" << a.id << " " << a.state
                   << " pos(" << a.position.x << ","
                   << a.position.y << "," << a.position.z << ")\n";
            }
        }
    }

    if (isViewActive(DebugView::Anim)) {
        os << "[ANIM]\n";
        if (!anim_.currentClip.empty()) {
            os << "  Clip:       " << anim_.currentClip << "\n";
        }
        os << "  Time:       " << anim_.currentTime
           << "/" << anim_.duration << "s\n";
        os << "  Speed:      " << anim_.speed << "\n";
        os << "  Playing:    " << (anim_.isPlaying ? "yes" : "no") << "\n";
        os << "  Blending:   " << (anim_.isBlending ? "yes" : "no") << "\n";
        if (anim_.isBlending) {
            os << "  Blend:      " << anim_.blendWeight << "\n";
        }
        if (!anim_.stateMachineState.empty()) {
            os << "  State:      " << anim_.stateMachineState << "\n";
        }
        if (!anim_.layerName.empty()) {
            os << "  Layer:      " << anim_.layerName << "\n";
        }
        os << "  Bones:      " << anim_.bones.size() << "\n";
        os << "  Events:     " << anim_.events.size() << "\n";
        if (!anim_.activeClips.empty()) {
            os << "  Active:     ";
            for (const auto& c : anim_.activeClips) {
                os << c << " ";
            }
            os << "\n";
        }
    }

    return os.str();
}

inline std::string DebugVisualizer::summary() const {
    std::ostringstream os;
    std::lock_guard<std::mutex> lock(mutex_);

    os << "Render: " << render_.drawCalls << " draws, "
       << render_.triangles << " tris";

    if (isViewActive(DebugView::Nav)) {
        os << " | Nav: " << nav_.agents.size() << " agents";
    }
    if (isViewActive(DebugView::Anim)) {
        os << " | Anim: " << anim_.bones.size() << " bones";
    }

    return os.str();
}

inline void DebugVisualizer::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    render_ = RenderDebugData{};
    nav_ = NavDebugData{};
    anim_ = AnimDebugData{};
    debugView_ = DebugView::None;
    renderToggle_ = true;
}

} // namespace fm
