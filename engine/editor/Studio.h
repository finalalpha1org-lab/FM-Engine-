// ============================================================================
// FM Engine — Editor: FM Studio Session Manager (Step 24n, Phase 1)
// ----------------------------------------------------------------------------
// Unified editor session that ties together all inspector tools (Steps
// 24c–24l) into a single workspace with panels, a command palette, and
// persistent layout state. This is the user-facing layer for AAAA-quality
// editing: dockable panels, command search, session save/load.
//
//   EditorSession    — owns all inspector instances, active panel,
//                      playback state, and wires them together.
//   PanelLayout      — dockable panel registry: types, visibility,
//                      order, persistence (serialize/deserialize).
//   CommandPalette   — command registration, search, and execution.
//   SessionSerializer — serialize/deserialize session layout + state
//                      to JSON for workspace persistence.
//
// No existing engine system is modified — this is a new editor-side
// facility built on top of the existing inspectors and Scene/ECS APIs.
// ============================================================================
#pragma once

#include <editor/Editor.h>
#include <editor/HierarchyEditor.h>
#include <editor/FlowInspector.h>
#include <editor/PhysicsInspector.h>
#include <editor/SceneInspector.h>
#include <editor/ScriptInspector.h>
#include <editor/AssetInspector.h>

#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <functional>
#include <cstdio>
#include <algorithm>
#include <sstream>

namespace fm {

// ============================================================================
// Panel IDs (unique identifiers for each inspector panel)
// ============================================================================
struct PanelId {
    std::string name;
    std::string displayName;

    bool operator==(const PanelId& other) const { return name == other.name; }
    bool operator!=(const PanelId& other) const { return !(*this == other); }
};

inline bool operator<(const PanelId& a, const PanelId& b) {
    return a.name < b.name;
}

// Standard panel IDs used by FM Studio.
inline const PanelId PANEL_SCENE()       { return {"scene", "Scene"}; }
inline const PanelId PANEL_HIERARCHY()   { return {"hierarchy", "Hierarchy"}; }
inline const PanelId PANEL_PHYSICS()     { return {"physics", "Physics"}; }
inline const PanelId PANEL_FLOW()        { return {"flow", "Flow Graph"}; }
inline const PanelId PANEL_SCRIPT()      { return {"script", "Script"}; }
inline const PanelId PANEL_ASSETS()      { return {"assets", "Assets"}; }
inline const PanelId PANEL_INSPECTOR()   { return {"inspector", "Entity Inspector"}; }
inline const PanelId PANEL_PROFILER()    { return {"profiler", "Profiler"}; }
inline const PanelId PANEL_CVARS()       { return {"cvars", "CVar Dashboard"}; }

// ============================================================================
// PanelLayout — dockable panel registry
// ============================================================================
class PanelLayout {
public:
    struct PanelEntry {
        PanelId id;
        bool visible = true;
        int order = 0;  // position in the layout
    };

    PanelLayout() {
        // Default layout with all standard panels.
        addPanel(PANEL_SCENE(), 0);
        addPanel(PANEL_HIERARCHY(), 1);
        addPanel(PANEL_PHYSICS(), 2);
        addPanel(PANEL_FLOW(), 3);
        addPanel(PANEL_SCRIPT(), 4);
        addPanel(PANEL_ASSETS(), 5);
        addPanel(PANEL_INSPECTOR(), 6);
        addPanel(PANEL_PROFILER(), 7);
        addPanel(PANEL_CVARS(), 8);
    }

    // Add a panel to the layout.
    void addPanel(const PanelId& id, int order) {
        for (auto& entry : panels_) {
            if (entry.id == id) {
                entry.order = order;
                entry.visible = true;
                return;
            }
        }
        panels_.push_back({id, true, order});
        std::sort(panels_.begin(), panels_.end(),
                  [](const PanelEntry& a, const PanelEntry& b) {
                      return a.order < b.order;
                  });
    }

    // Remove a panel.
    bool removePanel(const PanelId& id) {
        for (auto it = panels_.begin(); it != panels_.end(); ++it) {
            if (it->id == id) {
                panels_.erase(it);
                return true;
            }
        }
        return false;
    }

    // Toggle panel visibility.
    bool togglePanel(const PanelId& id) {
        for (auto& entry : panels_) {
            if (entry.id == id) {
                entry.visible = !entry.visible;
                return entry.visible;
            }
        }
        return false;
    }

    // Show/hide a panel explicitly.
    bool setPanelVisible(const PanelId& id, bool visible) {
        for (auto& entry : panels_) {
            if (entry.id == id) {
                entry.visible = visible;
                return true;
            }
        }
        return false;
    }

    // Get all panels (sorted by order).
    const std::vector<PanelEntry>& panels() const { return panels_; }

    // Get visible panels.
    std::vector<PanelEntry> visiblePanels() const {
        std::vector<PanelEntry> out;
        for (const auto& p : panels_) {
            if (p.visible) out.push_back(p);
        }
        return out;
    }

    // Get a panel entry.
    const PanelEntry* getPanel(const PanelId& id) const {
        for (const auto& p : panels_) {
            if (p.id == id) return &p;
        }
        return nullptr;
    }

    // Check if a panel exists.
    bool hasPanel(const PanelId& id) const {
        for (const auto& p : panels_) {
            if (p.id == id) return true;
        }
        return false;
    }

    // Count panels.
    int panelCount() const { return static_cast<int>(panels_.size()); }
    int visibleCount() const { return static_cast<int>(visiblePanels().size()); }

    // Reorder panels.
    bool reorderPanel(const PanelId& id, int newOrder) {
        // Find the panel.
        auto it = std::find_if(panels_.begin(), panels_.end(),
                               [&id](const PanelEntry& e) { return e.id == id; });
        if (it == panels_.end()) return false;
        PanelEntry entry = *it;
        panels_.erase(it);
        // Insert at newOrder (clamped).
        if (newOrder < 0) newOrder = 0;
        if (newOrder > static_cast<int>(panels_.size())) newOrder = static_cast<int>(panels_.size());
        panels_.insert(panels_.begin() + newOrder, entry);
        // Renumber.
        for (size_t i = 0; i < panels_.size(); ++i) {
            panels_[i].order = static_cast<int>(i);
        }
        return true;
    }

    // Serialize layout to JSON-like string.
    std::string serialize() const {
        std::ostringstream oss;
        oss << "{";
        oss << "\"panels\":[";
        for (size_t i = 0; i < panels_.size(); ++i) {
            if (i > 0) oss << ",";
            oss << "{\"name\":\"" << panels_[i].id.name
                << "\",\"display\":\"" << panels_[i].id.displayName
                << "\",\"visible\":" << (panels_[i].visible ? "true" : "false")
                << ",\"order\":" << panels_[i].order << "}";
        }
        oss << "]}";
        return oss.str();
    }

    // Deserialize layout from JSON-like string.
    bool deserialize(const std::string& text) {
        // Simple parser — look for panel entries.
        // Save current state to restore on failure.
        auto savedPanels = panels_;

        // Reset to defaults first.
        panels_.clear();

        // Find "panels" array.
        auto pos = text.find("\"panels\":[");
        if (pos == std::string::npos) {
            panels_ = savedPanels;
            return false;
        }

        size_t start = text.find('[', pos);
        if (start == std::string::npos) { panels_ = savedPanels; return false; }
        size_t end = text.rfind(']');
        if (end == std::string::npos || end <= start) { panels_ = savedPanels; return false; }

        std::string arrayStr = text.substr(start + 1, end - start - 1);
        int order = 0;

        // Parse each panel object.
        size_t searchPos = 0;
        while (searchPos < arrayStr.size()) {
            size_t namePos = arrayStr.find("\"name\":", searchPos);
            if (namePos == std::string::npos) break;
            size_t nameStart = arrayStr.find('"', namePos + 7);
            if (nameStart == std::string::npos) break;
            size_t nameEnd = arrayStr.find('"', nameStart + 1);
            if (nameEnd == std::string::npos) break;
            std::string name = arrayStr.substr(nameStart + 1, nameEnd - nameStart - 1);

            size_t dispPos = arrayStr.find("\"display\":", nameEnd);
            std::string display = name;
            if (dispPos != std::string::npos) {
                size_t dStart = arrayStr.find('"', dispPos + 10);
                size_t dEnd = arrayStr.find('"', dStart + 1);
                if (dStart != std::string::npos && dEnd != std::string::npos) {
                    display = arrayStr.substr(dStart + 1, dEnd - dStart - 1);
                }
            }

            size_t visPos = arrayStr.find("\"visible\":", nameEnd);
            bool visible = true;
            if (visPos != std::string::npos) {
                visible = arrayStr.substr(visPos + 10, 4) == "true";
            }

            size_t ordPos = arrayStr.find("\"order\":", nameEnd);
            int panelOrder = order;
            if (ordPos != std::string::npos) {
                size_t oStart = ordPos + 8;
                while (oStart < arrayStr.size() &&
                       (arrayStr[oStart] == ' ' || arrayStr[oStart] == '\t')) ++oStart;
                // Parse integer.
                size_t oEnd = oStart;
                while (oEnd < arrayStr.size() &&
                       (std::isdigit(static_cast<unsigned char>(arrayStr[oEnd])) ||
                        arrayStr[oEnd] == '-')) ++oEnd;
                panelOrder = std::atoi(arrayStr.substr(oStart, oEnd - oStart).c_str());
            }

            panels_.push_back({{name, display}, visible, panelOrder});
            order = panelOrder + 1;

            searchPos = nameEnd + 1;
        }

        std::sort(panels_.begin(), panels_.end(),
                  [](const PanelEntry& a, const PanelEntry& b) {
                      return a.order < b.order;
                  });
        if (panels_.empty()) {
            panels_ = savedPanels;
            return false;
        }
        return true;
    }

private:
    std::vector<PanelEntry> panels_;
};

// ============================================================================
// CommandPalette — command registration, search, and execution
// ============================================================================
class CommandPalette {
public:
    struct Command {
        std::string id;
        std::string displayName;
        std::string category;
        std::function<void()> action;
    };

    // Register a command.
    void registerCommand(const std::string& id, const std::string& displayName,
                         const std::string& category, std::function<void()> action) {
        commands_[id] = Command{id, displayName, category, std::move(action)};
    }

    // Execute a command by id.
    bool execute(const std::string& id) {
        auto it = commands_.find(id);
        if (it == commands_.end()) return false;
        if (it->second.action) it->second.action();
        return true;
    }

    // Search commands by query (matches id, displayName, or category).
    std::vector<Command> search(const std::string& query) const {
        std::vector<Command> out;
        for (const auto& [id, cmd] : commands_) {
            if (query.empty() ||
                cmd.displayName.find(query) != std::string::npos ||
                cmd.id.find(query) != std::string::npos ||
                cmd.category.find(query) != std::string::npos) {
                out.push_back(cmd);
            }
        }
        // Sort by display name for stable ordering.
        std::sort(out.begin(), out.end(),
                  [](const Command& a, const Command& b) {
                      return a.displayName < b.displayName;
                  });
        return out;
    }

    // Get all commands.
    std::vector<Command> all() const {
        std::vector<Command> out;
        for (const auto& [id, cmd] : commands_) {
            out.push_back(cmd);
        }
        std::sort(out.begin(), out.end(),
                  [](const Command& a, const Command& b) {
                      return a.displayName < b.displayName;
                  });
        return out;
    }

    // Get command count.
    int count() const { return static_cast<int>(commands_.size()); }

    // Check if a command exists.
    bool hasCommand(const std::string& id) const {
        return commands_.find(id) != commands_.end();
    }

    // Unregister a command.
    bool unregister(const std::string& id) {
        return commands_.erase(id) > 0;
    }

private:
    std::unordered_map<std::string, Command> commands_;
};

// ============================================================================
// EditorSession — unified editor workspace
// ============================================================================
class EditorSession {
public:
    EditorSession() = default;

    // ---- Session lifecycle ----

    void init(Scene& scene, PhysicsWorld& world) {
        scene_ = &scene;
        world_ = &world;

        // Initialize inspectors.
        hierEditor_ = std::make_unique<HierarchyEditor>(&scene);
        sceneInsp_ = std::make_unique<SceneInspector>(scene);
        physInsp_ = std::make_unique<PhysicsInspector>(world);
        pscene_ = std::make_unique<PhysicsScene>(world, scene);
        physEditor_ = std::make_unique<PhysicsSceneEditor>(world, pscene_.get());
        flowGraph_ = std::make_unique<FlowGraph>();
        flowInsp_ = std::make_unique<FlowInspector>(flowGraph_.get());
        flowEditor_ = std::make_unique<FlowGraphEditor>(flowGraph_.get());
        scriptInsp_ = std::make_unique<ScriptInspector>();
        assetReg_ = std::make_unique<AssetRegistry>();
        assetInsp_ = std::make_unique<AssetInspector>(*assetReg_);
        refTracker_ = std::make_unique<AssetReferenceTracker>(*assetReg_);

        // Register default commands.
        registerDefaultCommands();

        initialized_ = true;
    }

    bool isInitialized() const { return initialized_; }

    // ---- Inspector access ----

    HierarchyEditor& hierarchyEditor() { return *hierEditor_; }
    SceneInspector& sceneInspector() { return *sceneInsp_; }
    PhysicsInspector& physicsInspector() { return *physInsp_; }
    PhysicsSceneEditor& physicsEditor() { return *physEditor_; }
    FlowInspector& flowInspector() { return *flowInsp_; }
    FlowGraphEditor& flowEditor() { return *flowEditor_; }
    ScriptInspector& scriptInspector() { return *scriptInsp_; }
    AssetInspector& assetInspector() { return *assetInsp_; }
    AssetReferenceTracker& referenceTracker() { return *refTracker_; }
    AssetRegistry& assetRegistry() { return *assetReg_; }

    // ---- Playback state ----

    void play() { editorState_.play(); }
    void pause() { editorState_.pause(); }
    void stop() { editorState_.stop(); }

    bool isPlaying() const { return editorState_.isPlaying(); }
    bool isPaused() const { return editorState_.isPaused(); }
    bool isStopped() const { return editorState_.isStopped(); }

    void setTimeScale(double scale) { editorState_.setTimeScale(scale); }
    double timeScale() const { return editorState_.timeScale(); }

    // ---- Panel layout ----

    PanelLayout& layout() { return layout_; }
    const PanelLayout& layout() const { return layout_; }

    // ---- Command palette ----

    CommandPalette& palette() { return palette_; }
    const CommandPalette& palette() const { return palette_; }

    // ---- Session serialization ----

    struct SessionSnapshot {
        std::string layout;
        std::string playState;
        double timeScale = 1.0;
        int assetCount = 0;
        int flowNodeCount = 0;
        int flowWireCount = 0;
    };

    SessionSnapshot snapshot() const {
        SessionSnapshot s;
        s.layout = layout_.serialize();
        s.playState = isPlaying() ? "playing" : (isPaused() ? "paused" : "stopped");
        s.timeScale = editorState_.timeScale();
        s.assetCount = static_cast<int>(assetReg_ ? assetReg_->count() : 0);
        s.flowNodeCount = flowGraph_ ? flowGraph_->nodeCount() : 0;
        s.flowWireCount = flowGraph_ ? flowGraph_->wireCount() : 0;
        return s;
    }

    // Serialize session to JSON-like string.
    std::string serialize() const {
        auto snap = snapshot();
        std::ostringstream oss;
        oss << "{";
        oss << "\"playState\":\"" << snap.playState << "\",";
        oss << "\"timeScale\":" << snap.timeScale << ",";
        oss << "\"assetCount\":" << snap.assetCount << ",";
        oss << "\"flowNodeCount\":" << snap.flowNodeCount << ",";
        oss << "\"flowWireCount\":" << snap.flowWireCount << ",";
        oss << "\"layout\":" << snap.layout;
        oss << "}";
        return oss.str();
    }

    // Deserialize session from JSON-like string.
    bool deserialize(const std::string& text) {
        // Parse playState.
        auto playPos = text.find("\"playState\":\"");
        if (playPos != std::string::npos) {
            size_t valStart = playPos + 13;  // skip past "playState":"
            size_t valEnd = text.find('"', valStart);
            if (valStart < text.size() && valEnd != std::string::npos) {
                std::string state = text.substr(valStart, valEnd - valStart);
                if (state == "playing") editorState_.play();
                else if (state == "paused") editorState_.pause();
                else editorState_.stop();
            }
        }

        // Parse timeScale.
        auto tsPos = text.find("\"timeScale\":");
        if (tsPos != std::string::npos) {
            size_t s = tsPos + 12;
            while (s < text.size() && (text[s] == ' ' || text[s] == '\t')) ++s;
            size_t e = s;
            while (e < text.size() &&
                   (std::isdigit(static_cast<unsigned char>(text[e])) ||
                    text[e] == '.' || text[e] == '-')) ++e;
            if (e > s) editorState_.setTimeScale(std::atof(text.substr(s, e - s).c_str()));
        }

        // Parse layout.
        auto layoutPos = text.find("\"layout\":");
        if (layoutPos != std::string::npos) {
            size_t s = layoutPos + 9;
            while (s < text.size() && (text[s] == ' ' || text[s] == '\t')) ++s;
            if (text[s] == '{') {
                // Find matching closing brace.
                int depth = 0;
                size_t e = s;
                for (; e < text.size(); ++e) {
                    if (text[e] == '{') ++depth;
                    else if (text[e] == '}') {
                        --depth;
                        if (depth == 0) break;
                    }
                }
                if (e < text.size()) {
                    layout_.deserialize(text.substr(s, e - s + 1));
                }
            }
        }
        return true;
    }

private:
    void registerDefaultCommands() {
        palette_.registerCommand("play", "Play", "Playback", [this]() { play(); });
        palette_.registerCommand("pause", "Pause", "Playback", [this]() { pause(); });
        palette_.registerCommand("stop", "Stop", "Playback", [this]() { stop(); });
        palette_.registerCommand("step", "Step Frame", "Playback", [this]() {
            if (world_) physInsp_->step(1.0f / 60.0f * editorState_.timeScale());
        });

        palette_.registerCommand("panel.toggle.scene", "Toggle Scene Panel", "Panels", [this]() {
            layout_.togglePanel(PANEL_SCENE());
        });
        palette_.registerCommand("panel.toggle.hierarchy", "Toggle Hierarchy Panel", "Panels", [this]() {
            layout_.togglePanel(PANEL_HIERARCHY());
        });
        palette_.registerCommand("panel.toggle.physics", "Toggle Physics Panel", "Panels", [this]() {
            layout_.togglePanel(PANEL_PHYSICS());
        });
        palette_.registerCommand("panel.toggle.flow", "Toggle Flow Panel", "Panels", [this]() {
            layout_.togglePanel(PANEL_FLOW());
        });
        palette_.registerCommand("panel.toggle.script", "Toggle Script Panel", "Panels", [this]() {
            layout_.togglePanel(PANEL_SCRIPT());
        });
        palette_.registerCommand("panel.toggle.assets", "Toggle Assets Panel", "Panels", [this]() {
            layout_.togglePanel(PANEL_ASSETS());
        });

        palette_.registerCommand("script.compile", "Compile Script", "Script", [this]() {
            // No source loaded — no-op.
        });
        palette_.registerCommand("flow.run", "Run Flow Graph", "Flow", [this]() {
            if (flowGraph_ && flowEditor_) {
                FlowContext ctx;
                FlowExecutor executor;
                flowEditor_->runGraph(executor, ctx, flowInsp_.get());
            }
        });
        palette_.registerCommand("assets.save", "Save Asset Registry", "Assets", [this]() {
            // No-op — registry is in-memory.
        });
    }

    bool initialized_ = false;
    Scene* scene_ = nullptr;
    PhysicsWorld* world_ = nullptr;

    std::unique_ptr<HierarchyEditor> hierEditor_;
    std::unique_ptr<SceneInspector> sceneInsp_;
    std::unique_ptr<PhysicsInspector> physInsp_;
    std::unique_ptr<PhysicsSceneEditor> physEditor_;
    std::unique_ptr<PhysicsScene> pscene_;
    std::unique_ptr<FlowGraph> flowGraph_;
    std::unique_ptr<FlowInspector> flowInsp_;
    std::unique_ptr<FlowGraphEditor> flowEditor_;
    std::unique_ptr<ScriptInspector> scriptInsp_;
    std::unique_ptr<AssetRegistry> assetReg_;
    std::unique_ptr<AssetInspector> assetInsp_;
    std::unique_ptr<AssetReferenceTracker> refTracker_;

    EditorState editorState_;
    PanelLayout layout_;
    CommandPalette palette_;
};

} // namespace fm
