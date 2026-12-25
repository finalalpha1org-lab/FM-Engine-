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

#include <map>

#include <editor/Editor.h>
#include <editor/HierarchyEditor.h>
#include <editor/FlowInspector.h>
#include <editor/PhysicsInspector.h>
#include <editor/SceneInspector.h>
#include <editor/ScriptInspector.h>
#include <editor/AssetInspector.h>
#include <editor/Viewport.h>
#include <editor/ImGui.h>
#include <editor/PanelRender.h>
#include <editor/AssetBrowser.h>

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
inline const PanelId PANEL_VIEWPORT()    { return {"viewport", "Viewport"}; }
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
        // Docking (optional; empty dock = not placed by a docking host).
        // Hosts such as the web editor put panels into named zones
        // ("left", "right", "bottom", "float"); within a zone, `order`
        // is the tab order and `active` marks the front tab.
        std::string dock;
        bool active = false;
    };

    // Per-zone geometry for docking hosts: size in CSS/device-independent
    // pixels (0 = host default) and whether the zone is collapsed.
    struct DockZone {
        float size = 0.0f;
        bool collapsed = false;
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
        PanelEntry entry;
        entry.id = id;
        entry.order = order;
        panels_.push_back(entry);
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
    std::vector<PanelEntry>& panels() { return panels_; }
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

    // ---- Docking ---------------------------------------------------------

    // Mutable entry lookup (nullptr if absent).
    PanelEntry* findPanel(const std::string& name) {
        for (auto& p : panels_) if (p.id.name == name) return &p;
        return nullptr;
    }

    // Panels placed in `dock`, in tab order.
    std::vector<PanelEntry> panelsInDock(const std::string& dock) const {
        std::vector<PanelEntry> out;
        for (const auto& p : panels_) if (p.dock == dock) out.push_back(p);
        return out;
    }

    // Moves a panel into `dock` at tab position `index` (clamped) among the
    // panels already in that dock, makes it visible and the active tab.
    // Global order is renumbered so docks keep a stable relative order.
    bool movePanelToDock(const std::string& name, const std::string& dock, int index) {
        auto it = std::find_if(panels_.begin(), panels_.end(),
                               [&](const PanelEntry& e) { return e.id.name == name; });
        if (it == panels_.end() || dock.empty()) return false;
        PanelEntry entry = *it;
        const std::string oldDock = entry.dock;
        panels_.erase(it);
        entry.dock = dock;
        entry.visible = true;
        // Insert before the index-th panel of the target dock, or after
        // its last panel (or at the end if the dock is empty).
        std::size_t insertAt = panels_.size();
        int seen = 0;
        std::size_t lastInDock = panels_.size();
        for (std::size_t i = 0; i < panels_.size(); ++i) {
            if (panels_[i].dock != dock) continue;
            if (seen == index) { insertAt = i; break; }
            ++seen;
            lastInDock = i;
        }
        if (insertAt == panels_.size() && lastInDock != panels_.size()) insertAt = lastInDock + 1;
        panels_.insert(panels_.begin() + static_cast<std::ptrdiff_t>(insertAt), entry);
        for (std::size_t i = 0; i < panels_.size(); ++i) panels_[i].order = static_cast<int>(i);
        setActivePanel(name);
        // The source dock keeps a front tab if it still has panels.
        if (!oldDock.empty() && oldDock != dock) ensureActive(oldDock);
        return true;
    }

    // Makes `name` the front tab of its dock (and visible).
    bool setActivePanel(const std::string& name) {
        PanelEntry* e = findPanel(name);
        if (!e) return false;
        for (auto& p : panels_) if (p.dock == e->dock && !e->dock.empty()) p.active = false;
        e->active = true;
        e->visible = true;
        return true;
    }

    // Guarantees that a dock with visible panels has exactly one active one.
    void ensureActive(const std::string& dock) {
        PanelEntry* first = nullptr;
        for (auto& p : panels_) {
            if (p.dock != dock || !p.visible) continue;
            if (p.active) return;
            if (!first) first = &p;
        }
        if (first) first->active = true;
    }

    void setDockSize(const std::string& dock, float size) { docks_[dock].size = size < 0.0f ? 0.0f : size; }
    void setDockCollapsed(const std::string& dock, bool collapsed) { docks_[dock].collapsed = collapsed; }
    const std::map<std::string, DockZone>& docks() const { return docks_; }
    std::map<std::string, DockZone>& docks() { return docks_; }

    // Serialize layout to JSON-like string. Docking fields are written only
    // when used, so layouts without docking serialize exactly as before.
    std::string serialize() const {
        std::ostringstream oss;
        oss << "{";
        if (!docks_.empty()) {
            oss << "\"docks\":{";
            bool firstDock = true;
            for (const auto& [name, z] : docks_) {
                if (!firstDock) oss << ",";
                firstDock = false;
                oss << "\"" << name << "\":{\"size\":" << z.size
                    << ",\"collapsed\":" << (z.collapsed ? "true" : "false") << "}";
            }
            oss << "},";
        }
        oss << "\"panels\":[";
        for (size_t i = 0; i < panels_.size(); ++i) {
            if (i > 0) oss << ",";
            oss << "{\"name\":\"" << panels_[i].id.name
                << "\",\"display\":\"" << panels_[i].id.displayName
                << "\",\"visible\":" << (panels_[i].visible ? "true" : "false")
                << ",\"order\":" << panels_[i].order;
            if (!panels_[i].dock.empty())
                oss << ",\"dock\":\"" << panels_[i].dock
                    << "\",\"active\":" << (panels_[i].active ? "true" : "false");
            oss << "}";
        }
        oss << "]}";
        return oss.str();
    }

    // Deserialize layout from JSON-like string.
    bool deserialize(const std::string& text) {
        // Simple parser — look for panel entries.
        // Save current state to restore on failure.
        auto savedPanels = panels_;
        auto savedDocks = docks_;

        // Reset to defaults first.
        panels_.clear();

        // Find "panels" array.
        auto pos = text.find("\"panels\":[");
        if (pos == std::string::npos) {
            panels_ = savedPanels;
            return false;
        }

        // Optional dock zones: "docks":{"left":{"size":N,"collapsed":B},...}
        docks_.clear();
        auto dpos = text.find("\"docks\":{");
        if (dpos != std::string::npos && dpos < pos) {
            size_t d = text.find('{', dpos) + 1;
            while (d < pos) {
                size_t kS = text.find('"', d);
                if (kS == std::string::npos || kS >= pos) break;
                size_t kE = text.find('"', kS + 1);
                size_t oS = text.find('{', kE);
                size_t oE = text.find('}', oS);
                if (kE == std::string::npos || oS == std::string::npos || oE == std::string::npos || oE > pos) break;
                std::string obj = text.substr(oS, oE - oS + 1);
                DockZone z;
                auto sp = obj.find("\"size\":");
                if (sp != std::string::npos) z.size = static_cast<float>(std::atof(obj.c_str() + sp + 7));
                auto cp = obj.find("\"collapsed\":");
                if (cp != std::string::npos) z.collapsed = obj.compare(cp + 12, 4, "true") == 0;
                docks_[text.substr(kS + 1, kE - kS - 1)] = z;
                d = oE + 1;
                // Stop at the end of the docks object.
                size_t next = text.find_first_not_of(" \t\r\n", d);
                if (next == std::string::npos || text[next] != ',') break;
                d = next + 1;
            }
        }

        size_t start = text.find('[', pos);
        if (start == std::string::npos) { panels_ = savedPanels; docks_ = savedDocks; return false; }
        size_t end = text.rfind(']');
        if (end == std::string::npos || end <= start) { panels_ = savedPanels; docks_ = savedDocks; return false; }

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
            // Keys are looked up only inside this panel's object, so a
            // missing key never picks up the value of the next panel.
            const size_t objEnd = std::min(arrayStr.find('}', nameEnd), arrayStr.size());
            auto findKey = [&](const char* key) {
                size_t p = arrayStr.find(key, nameEnd);
                return p < objEnd ? p : std::string::npos;
            };

            size_t dispPos = findKey("\"display\":");
            std::string display = name;
            if (dispPos != std::string::npos) {
                size_t dStart = arrayStr.find('"', dispPos + 10);
                size_t dEnd = arrayStr.find('"', dStart + 1);
                if (dStart != std::string::npos && dEnd != std::string::npos) {
                    display = arrayStr.substr(dStart + 1, dEnd - dStart - 1);
                }
            }

            size_t visPos = findKey("\"visible\":");
            bool visible = true;
            if (visPos != std::string::npos) {
                visible = arrayStr.substr(visPos + 10, 4) == "true";
            }

            size_t ordPos = findKey("\"order\":");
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

            PanelEntry entry;
            entry.id = {name, display};
            entry.visible = visible;
            entry.order = panelOrder;
            size_t dockPos = findKey("\"dock\":");
            if (dockPos != std::string::npos) {
                size_t dS = arrayStr.find('"', dockPos + 7);
                size_t dE = dS == std::string::npos ? dS : arrayStr.find('"', dS + 1);
                if (dS != std::string::npos && dE != std::string::npos && dE < objEnd)
                    entry.dock = arrayStr.substr(dS + 1, dE - dS - 1);
            }
            size_t actPos = findKey("\"active\":");
            if (actPos != std::string::npos) entry.active = arrayStr.compare(actPos + 9, 4, "true") == 0;
            panels_.push_back(entry);
            order = panelOrder + 1;

            searchPos = nameEnd + 1;
        }

        std::sort(panels_.begin(), panels_.end(),
                  [](const PanelEntry& a, const PanelEntry& b) {
                      return a.order < b.order;
                  });
        if (panels_.empty()) {
            panels_ = savedPanels;
            docks_ = savedDocks;
            return false;
        }
        return true;
    }

private:
    std::vector<PanelEntry> panels_;
    std::map<std::string, DockZone> docks_;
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
// SelectionManager — active selection & context binding
// ----------------------------------------------------------------------------
// Single source of truth for what the user has currently selected in the
// Studio. Inspectors bind to this to know which entity/flow-node/asset to
// display, so all panels stay in sync with one selection.
// ============================================================================
class SelectionManager {
public:
    enum class Type { None, Entity, FlowNode, ScriptVar, Asset };
    using Callback = std::function<void(Type, Entity, int)>;

    SelectionManager() = default;

    // Set the active selection and notify listeners.
    void setSelection(Type type, Entity entity, int index) {
        type_ = type;
        entity_ = entity;
        index_ = index;
        notify();
    }

    // Select an entity.
    void selectEntity(Entity entity) { setSelection(Type::Entity, entity, -1); }

    // Select a flow node by its graph-local index.
    void selectFlowNode(int index) { setSelection(Type::FlowNode, Entity{}, index); }

    // Select a script variable by index.
    void selectScriptVar(int index) { setSelection(Type::ScriptVar, Entity{}, index); }

    // Select an asset by registry index.
    void selectAsset(int index) { setSelection(Type::Asset, Entity{}, index); }

    // Clear the selection.
    void clear() { setSelection(Type::None, Entity{}, -1); }

    // ---- Accessors ----
    Type type() const { return type_; }
    Entity entity() const { return entity_; }
    int index() const { return index_; }
    bool hasSelection() const { return type_ != Type::None; }
    bool isEntity() const { return type_ == Type::Entity; }
    bool isFlowNode() const { return type_ == Type::FlowNode; }
    bool isScriptVar() const { return type_ == Type::ScriptVar; }
    bool isAsset() const { return type_ == Type::Asset; }

    // ---- Callback ----
    void setCallback(Callback cb) { callback_ = std::move(cb); }

    // Serialize selection to JSON-like string.
    std::string serialize() const {
        std::ostringstream oss;
        oss << "{\"type\":\"";
        switch (type_) {
            case Type::Entity:   oss << "entity"; break;
            case Type::FlowNode: oss << "flownode"; break;
            case Type::ScriptVar: oss << "scriptvar"; break;
            case Type::Asset:    oss << "asset"; break;
            case Type::None:     oss << "none"; break;
        }
        oss << "\",\"index\":" << index_;
        if (type_ == Type::Entity) {
            oss << ",\"entityIndex\":" << entity_.index
                << ",\"entityGen\":" << entity_.generation;
        }
        oss << "}";
        return oss.str();
    }

    // Deserialize selection from JSON-like string.
    bool deserialize(const std::string& text) {
        auto typePos = text.find("\"type\":\"");
        if (typePos == std::string::npos) return false;
        size_t valStart = typePos + 8;  // after the opening quote of the value
        size_t valEnd = text.find('"', valStart);
        if (valEnd == std::string::npos) return false;
        std::string typeStr = text.substr(valStart, valEnd - valStart);
        Type t = Type::None;
        if (typeStr == "entity") t = Type::Entity;
        else if (typeStr == "flownode") t = Type::FlowNode;
        else if (typeStr == "scriptvar") t = Type::ScriptVar;
        else if (typeStr == "asset") t = Type::Asset;

        auto idxPos = text.find("\"index\":");
        int idx = -1;
        if (idxPos != std::string::npos) {
            size_t v = idxPos + 8;
            while (v < text.size() && (text[v] == ' ' || text[v] == '\t')) ++v;
            size_t vend = v;
            while (vend < text.size() &&
                   (std::isdigit(static_cast<unsigned char>(text[vend])) ||
                    text[vend] == '-')) ++vend;
            if (vend > v) idx = std::atoi(text.substr(v, vend - v).c_str());
        }

        type_ = t;
        if (t == Type::Entity) {
            // Entity selection — read entityIndex/entityGen from serialized form.
            uint32_t ei = 0, eg = 0;
            auto eiPos = text.find("\"entityIndex\":");
            if (eiPos != std::string::npos) {
                size_t v = eiPos + 14;
                while (v < text.size() && (text[v] == ' ' || text[v] == '\t')) ++v;
                size_t vend = v;
                while (vend < text.size() &&
                       (std::isdigit(static_cast<unsigned char>(text[vend])) ||
                        text[vend] == '-')) ++vend;
                if (vend > v) ei = static_cast<uint32_t>(std::atoll(text.substr(v, vend - v).c_str()));
            }
            auto egPos = text.find("\"entityGen\":");
            if (egPos != std::string::npos) {
                size_t v = egPos + 12;
                while (v < text.size() && (text[v] == ' ' || text[v] == '\t')) ++v;
                size_t vend = v;
                while (vend < text.size() &&
                       (std::isdigit(static_cast<unsigned char>(text[vend])) ||
                        text[vend] == '-')) ++vend;
                if (vend > v) eg = static_cast<uint32_t>(std::atoll(text.substr(v, vend - v).c_str()));
            }
            entity_ = Entity{ei, eg};
            index_ = -1;
        } else {
            entity_ = Entity{};
            index_ = idx;
        }
        notify();
        return true;
    }

private:
    void notify() {
        if (callback_) callback_(type_, entity_, index_);
    }

    Type type_ = Type::None;
    Entity entity_;
    int index_ = -1;
    Callback callback_;
};

// ============================================================================
// WorkspacePreset — captured editor state snapshot
// ----------------------------------------------------------------------------
// A named snapshot of the editor workspace: panel layout, selection,
// playback state, and time scale. Presets can be saved, loaded, listed,
// and deleted independently of the live session.
// ============================================================================
struct WorkspacePreset {
    std::string name;
    std::string layoutJson;
    std::string selectionJson;
    std::string playState;
    double timeScale = 1.0;
    std::map<std::string, std::string> cvarValues;
};

// ============================================================================
// WorkspacePresetManager — save/load/list/delete presets
// ----------------------------------------------------------------------------
// Manages named workspace presets. Each preset captures the full editor
// workspace state at the moment of saving. Loading a preset restores
// layout, selection, playback, and time scale.
// ============================================================================
class WorkspacePresetManager {
public:
    // Save a preset from the current session state.
    void save(const std::string& name, const std::string& layoutJson,
              const std::string& selectionJson, const std::string& playState,
              double timeScale) {
        WorkspacePreset p;
        p.name = name;
        p.layoutJson = layoutJson;
        p.selectionJson = selectionJson;
        p.playState = playState;
        p.timeScale = timeScale;
        presets_[name] = p;
    }

    // Save a preset from a captured snapshot struct.
    void save(const WorkspacePreset& preset) {
        presets_[preset.name] = preset;
    }

    // Load a preset by name. Returns the preset data.
    bool load(const std::string& name, WorkspacePreset& out) const {
        auto it = presets_.find(name);
        if (it == presets_.end()) return false;
        out = it->second;
        return true;
    }

    // Check if a preset exists.
    bool has(const std::string& name) const {
        return presets_.find(name) != presets_.end();
    }

    // Delete a preset.
    bool remove(const std::string& name) {
        return presets_.erase(name) > 0;
    }

    // Get all preset names (sorted).
    std::vector<std::string> list() const {
        std::vector<std::string> names;
        for (const auto& [name, _] : presets_) {
            names.push_back(name);
        }
        std::sort(names.begin(), names.end());
        return names;
    }

    // Get preset count.
    int count() const { return static_cast<int>(presets_.size()); }

    // Clear all presets.
    void clear() { presets_.clear(); }

    // Get a preset by name (non-const reference).
    WorkspacePreset* get(const std::string& name) {
        auto it = presets_.find(name);
        return it != presets_.end() ? &it->second : nullptr;
    }

private:
    std::map<std::string, WorkspacePreset> presets_;
};

// ============================================================================
// SessionActions — undo/redo orchestration, batch operations, templates
// ----------------------------------------------------------------------------
// Provides session-level action history (complementing Scene's command
// stack), batched operations grouped as single undoable units, and
// quick-start workspace templates for common editing scenarios.
// ============================================================================
class SessionActions {
public:
    using ActionFn = std::function<void()>;
    using UndoFn = std::function<void()>;

    struct Action {
        std::string name;
        ActionFn forward;
        UndoFn    backward;
    };

    // Execute an action and record it in history.
    void pushAction(const std::string& name, ActionFn forward, UndoFn backward) {
        // Clear redo stack.
        redoStack_.clear();
        // Execute the forward action.
        if (forward) forward();
        executed_.push_back(Action{name, std::move(forward), std::move(backward)});
    }

    // Execute a named action without recording (for batches).
    void runAction(ActionFn forward) {
        if (forward) forward();
    }

    // Undo the last action.
    bool undo() {
        if (executed_.empty()) return false;
        auto action = std::move(executed_.back());
        executed_.pop_back();
        if (action.backward) action.backward();
        redoStack_.push_back(std::move(action));
        return true;
    }

    // Redo the last undone action.
    bool redo() {
        if (redoStack_.empty()) return false;
        auto action = std::move(redoStack_.back());
        redoStack_.pop_back();
        if (action.forward) action.forward();
        executed_.push_back(std::move(action));
        return true;
    }

    bool canUndo() const { return !executed_.empty(); }
    bool canRedo() const { return !redoStack_.empty(); }
    int undoCount() const { return static_cast<int>(executed_.size()); }
    int redoCount() const { return static_cast<int>(redoStack_.size()); }

    // Get the name of the last executed action.
    std::string lastActionName() const {
        if (executed_.empty()) return "";
        return executed_.back().name;
    }

    // ---- Batch operations ----
    // Execute a set of sub-actions as a single undoable unit.
    void batch(const std::string& name, const std::vector<std::pair<ActionFn, UndoFn>>& steps) {
        ActionFn forwardFn = [this, steps]() {
            for (const auto& [f, _] : steps) if (f) f();
        };
        UndoFn backwardFn = [this, steps]() {
            // Undo in reverse order.
            for (size_t i = steps.size(); i-- > 0;) {
                if (steps[i].second) steps[i].second();
            }
        };
        pushAction(name, forwardFn, backwardFn);
    }

    // Clear all history.
    void clearHistory() {
        executed_.clear();
        redoStack_.clear();
    }

    // ---- Quick-start templates ----
    // Pre-configured workspace layouts for common scenarios.
    struct Template {
        std::string name;
        std::string description;
        std::vector<PanelId> visiblePanels;
    };

    static std::vector<Template> getTemplates() {
        std::vector<Template> out;
        out.emplace_back(Template{"Level Editor", "Full layout for level design",
            std::vector<PanelId>{PANEL_SCENE(), PANEL_HIERARCHY(), PANEL_PHYSICS(),
                                 PANEL_ASSETS(), PANEL_INSPECTOR(), PANEL_PROFILER()}});
        out.emplace_back(Template{"Physics Debug", "Focused on physics inspection",
            std::vector<PanelId>{PANEL_SCENE(), PANEL_PHYSICS(),
                                 PANEL_INSPECTOR(), PANEL_PROFILER()}});
        out.emplace_back(Template{"Script Workspace", "Focused on script editing",
            std::vector<PanelId>{PANEL_SCENE(), PANEL_SCRIPT(),
                                 PANEL_FLOW(), PANEL_INSPECTOR()}});
        out.emplace_back(Template{"Flow Graph View", "Focused on flow graph editing",
            std::vector<PanelId>{PANEL_SCENE(), PANEL_FLOW(),
                                 PANEL_INSPECTOR(), PANEL_PROFILER()}});
        out.emplace_back(Template{"Minimal", "Single scene + inspector",
            std::vector<PanelId>{PANEL_SCENE(), PANEL_INSPECTOR()}});
        return out;
    }

private:
    std::vector<Action> executed_;
    std::vector<Action> redoStack_;
};

// ============================================================================
// RuntimeDebug — live debugging tools for the Studio
// ----------------------------------------------------------------------------
// Integrates the engine's Profiler and CVar systems into the editor
// workspace: live frame timing, scope profiling, CVar inspection,
// and runtime editing. Provides a unified interface for the Studio
// to read profiling data and edit CVars at runtime.
// ============================================================================
class RuntimeDebug {
public:
    RuntimeDebug() = default;

    // ---- Profiler integration ----

    // Advance the profiler by one frame (begin + end).
    void tickFrame(Profiler& profiler) {
        profiler.beginFrame();
        profiler.endFrame();
    }

    // Record a scope timing.
    void recordScope(Profiler& profiler, const std::string& name, double timeMs) {
        profiler.beginScope(name);
        // Simulate scope: record as if the scope ran for timeMs.
        // beginScope/endScope pair would be used in real usage; here we
        // directly record via endScope after a no-op.
        profiler.endScope();
    }

    // Get profiling summary.
    struct ProfilerSnapshot {
        double frameTimeMs = 0.0;
        double avgFrameTimeMs = 0.0;
        double fps = 0.0;
        size_t frameCount = 0;
        std::vector<std::pair<std::string, double>> topScopes;
    };

    ProfilerSnapshot profilerSnapshot(const Profiler& profiler) const {
        ProfilerSnapshot snap;
        snap.frameTimeMs = profiler.frameTime();
        snap.avgFrameTimeMs = profiler.averageFrameTime();
        snap.fps = profiler.fps();
        snap.frameCount = profiler.frameCount();
        snap.topScopes = profiler.topScopes(10);
        return snap;
    }

    // Format profiling data as a human-readable report.
    std::string formatProfiler(const Profiler& profiler) const {
        auto snap = profilerSnapshot(profiler);
        std::ostringstream oss;
        oss << "Runtime Debug — Profiler\n";
        oss << "-------------------------\n";
        oss << "  Frame Time:   " << snap.frameTimeMs << " ms\n";
        oss << "  Avg Frame:    " << snap.avgFrameTimeMs << " ms\n";
        oss << "  FPS:          " << snap.fps << "\n";
        oss << "  Frames:       " << snap.frameCount << "\n";
        oss << "-------------------------\n";
        if (!snap.topScopes.empty()) {
            oss << "Top Scopes:\n";
            for (const auto& [name, time] : snap.topScopes) {
                oss << "  " << name << ": " << time << " ms\n";
            }
        }
        return oss.str();
    }

    // ---- CVar integration ----

    // Register a CVar in the registry.
    CVar& registerCVar(CVarRegistry& registry, const std::string& name,
                       CVarType type, double intVal, double floatVal,
                       bool boolVal, const std::string& strVal,
                       const std::string& desc = "", bool hidden = false) {
        return registry.registerCVar(name, type, intVal, floatVal,
                                     boolVal, strVal, desc, hidden);
    }

    // Register typed CVars.
    CVar& registerInt(CVarRegistry& registry, const std::string& name,
                      double value, const std::string& desc = "") {
        return registry.registerInt(name, value, desc);
    }
    CVar& registerFloat(CVarRegistry& registry, const std::string& name,
                        double value, const std::string& desc = "") {
        return registry.registerFloat(name, value, desc);
    }
    CVar& registerBool(CVarRegistry& registry, const std::string& name,
                       bool value, const std::string& desc = "") {
        return registry.registerBool(name, value, desc);
    }
    CVar& registerString(CVarRegistry& registry, const std::string& name,
                         const std::string& value, const std::string& desc = "") {
        return registry.registerString(name, value, desc);
    }

    // Edit a CVar at runtime.
    bool setCVar(CVarRegistry& registry, const std::string& name, double v) {
        return registry.set(name, v);
    }
    bool setCVarString(CVarRegistry& registry, const std::string& name,
                       const std::string& v) {
        return registry.setString(name, v);
    }

    // Get a CVar snapshot.
    struct CVarSnapshot {
        std::string name;
        CVarType type;
        std::string valueStr;
        std::string description;
    };

    std::vector<CVarSnapshot> cvarSnapshot(CVarRegistry& registry) const {
        auto cvars = registry.allCVars(false);
        std::vector<CVarSnapshot> result;
        result.reserve(cvars.size());
        for (const CVar* cvar : cvars) {
            CVarSnapshot snap;
            snap.name = cvar->name();
            snap.type = cvar->type();
            snap.description = cvar->description();
            switch (cvar->type()) {
                case CVarType::Int:
                    snap.valueStr = std::to_string(static_cast<long long>(cvar->getInt()));
                    break;
                case CVarType::Float:
                    snap.valueStr = std::to_string(cvar->getFloat());
                    break;
                case CVarType::Bool:
                    snap.valueStr = cvar->getBool() ? "true" : "false";
                    break;
                case CVarType::String:
                    snap.valueStr = cvar->getString();
                    break;
            }
            result.push_back(std::move(snap));
        }
        return result;
    }

    // Format CVar data as a human-readable report.
    std::string formatCVars(CVarRegistry& registry) const {
        auto snaps = cvarSnapshot(registry);
        std::ostringstream oss;
        oss << "Runtime Debug — CVars\n";
        oss << "-----------------------\n";
        for (const auto& snap : snaps) {
            oss << "  " << snap.name << " = " << snap.valueStr;
            if (!snap.description.empty()) {
                oss << "  (" << snap.description << ")";
            }
            oss << "\n";
        }
        oss << "-----------------------\n";
        return oss.str();
    }

    // ---- Performance HUD ----
    // Compact one-line summary for a debug HUD overlay.
    std::string performanceHUD(const Profiler& profiler) const {
        auto snap = profilerSnapshot(profiler);
        std::ostringstream oss;
        oss << "FPS: " << snap.fps
            << " | Frame: " << snap.frameTimeMs << "ms"
            << " | Avg: " << snap.avgFrameTimeMs << "ms"
            << " | Frames: " << snap.frameCount;
        return oss.str();
    }
};

// ============================================================================
// SystemDebug — live physics / memory / audio debugging
// ----------------------------------------------------------------------------
// Provides unified live views over the engine's physics, memory, and
// audio subsystems for the Studio. Integrates with SelectionManager so
// that selecting an entity/body/asset automatically surfaces relevant
// debug data. All read-only — no existing engine system is modified.
// ============================================================================
class SystemDebug {
public:
    // ---- Physics debug ----

    struct PhysicsDebugSnapshot {
        int bodyCount = 0;
        int dynamicCount = 0;
        int staticCount = 0;
        int kinematicCount = 0;
        int sleepingCount = 0;
        int contactCount = 0;
        std::size_t jointCount = 0;
        std::size_t solverCount = 0;
        float totalKineticEnergy = 0.0f;
        float maxSpeed = 0.0f;
        fm::Vec3 gravity{0, -9.81f, 0};
        int substeps = 1;
        int solverIterations = 1;
        // Selected body detail (if any).
        bool hasSelectedBody = false;
        PhysicsInspector::BodyDetail selectedBody;
    };

    PhysicsDebugSnapshot physicsSnapshot(PhysicsInspector& physInsp) const {
        PhysicsDebugSnapshot s;
        auto st = physInsp.stats();
        s.bodyCount = st.bodyCount;
        s.dynamicCount = st.dynamicCount;
        s.staticCount = st.staticCount;
        s.kinematicCount = st.kinematicCount;
        s.sleepingCount = st.sleepingCount;
        s.contactCount = physInsp.contactCount();
        s.jointCount = physInsp.jointCount();
        s.solverCount = physInsp.solverCount();
        s.totalKineticEnergy = st.totalKineticEnergy;
        s.maxSpeed = st.maxSpeed;
        s.gravity = physInsp.gravity();
        s.substeps = physInsp.substeps();
        s.solverIterations = physInsp.solverIterations();
        return s;
    }

    // Set the selected body ID for detail viewing.
    void selectBody(uint32_t bodyId, PhysicsInspector& physInsp) {
        selectedBodyId_ = bodyId;
        selectedBody_ = physInsp.getBody(bodyId);
        hasSelectedBody_ = true;
    }

    void clearSelectedBody() {
        selectedBodyId_ = 0;
        selectedBody_ = PhysicsInspector::BodyDetail{};
        hasSelectedBody_ = false;
    }

    bool hasSelectedBody() const { return hasSelectedBody_; }
    PhysicsInspector::BodyDetail selectedBody() const { return selectedBody_; }
    uint32_t selectedBodyId() const { return selectedBodyId_; }

    std::string formatPhysics(PhysicsInspector& physInsp) const {
        auto s = physicsSnapshot(physInsp);
        std::ostringstream oss;
        oss << "System Debug — Physics\n";
        oss << "--------------------------\n";
        oss << "  Gravity: (" << s.gravity.x << ", " << s.gravity.y << ", " << s.gravity.z << ")\n";
        oss << "  Substeps: " << s.substeps
            << "  Solver iters: " << s.solverIterations << "\n";
        oss << "  Bodies: " << s.bodyCount
            << " (dyn " << s.dynamicCount
            << ", static " << s.staticCount
            << ", kinematic " << s.kinematicCount
            << ", sleeping " << s.sleepingCount << ")\n";
        oss << "  Joints: " << s.jointCount
            << "  Solvers: " << s.solverCount << "\n";
        oss << "  Contacts: " << s.contactCount << "\n";
        oss << "  Kinetic energy: " << s.totalKineticEnergy
            << "  Max speed: " << s.maxSpeed << "\n";
        if (hasSelectedBody_) {
            auto& b = selectedBody_;
            oss << "--------------------------\n";
            oss << "  Selected Body #" << b.id << "\n";
            oss << "    Mode: " << b.mode << "\n";
            oss << "    Mass: " << b.mass << "  InvMass: " << b.invMass << "\n";
            oss << "    Position: (" << b.position.x << ", " << b.position.y << ", " << b.position.z << ")\n";
            oss << "    Velocity: (" << b.velocity.x << ", " << b.velocity.y << ", " << b.velocity.z << ")\n";
            oss << "    Shapes: " << b.shapeCount
                << "  Kinetic: " << b.kineticEnergy << "\n";
            oss << "    Sleeping: " << (b.sleeping ? "yes" : "no") << "\n";
        }
        return oss.str();
    }

    // ---- Asset debug ----

    struct AssetDebugSnapshot {
        int totalAssets = 0;
        int sceneCount = 0;
        int audioCount = 0;
        int physicsCount = 0;
        int flowCount = 0;
        int scriptCount = 0;
        int textureCount = 0;
        int bufferCount = 0;
        int shaderCount = 0;
        int customCount = 0;
    };

    AssetDebugSnapshot assetSnapshot(AssetInspector& assetInsp) const {
        AssetDebugSnapshot s;
        auto stats = assetInsp.stats();
        s.totalAssets = stats.totalAssets;
        s.sceneCount = stats.sceneCount;
        s.audioCount = stats.audioCount;
        s.physicsCount = stats.physicsCount;
        s.flowCount = stats.flowCount;
        s.scriptCount = stats.scriptCount;
        s.textureCount = stats.textureCount;
        s.bufferCount = stats.bufferCount;
        s.shaderCount = stats.shaderCount;
        s.customCount = stats.customCount;
        return s;
    }

    std::string formatAssets(AssetInspector& assetInsp) const {
        auto s = assetSnapshot(assetInsp);
        std::ostringstream oss;
        oss << "System Debug — Assets\n";
        oss << "----------------------\n";
        oss << "  Total: " << s.totalAssets << "\n";
        oss << "  Scenes: " << s.sceneCount
            << "  Audio: " << s.audioCount
            << "  Physics: " << s.physicsCount << "\n";
        oss << "  Flow: " << s.flowCount
            << "  Script: " << s.scriptCount
            << "  Texture: " << s.textureCount << "\n";
        oss << "  Buffer: " << s.bufferCount
            << "  Shader: " << s.shaderCount
            << "  Custom: " << s.customCount << "\n";
        return oss.str();
    }

    // ---- Audio debug ----

    struct AudioDebugSnapshot {
        std::size_t sourceCount = 0;
        std::size_t clipCount = 0;
        float masterVolume = 1.0f;
    };

    AudioDebugSnapshot audioSnapshot(NullAudioBackend& audio) const {
        AudioDebugSnapshot s;
        s.sourceCount = audio.sourceCount();
        s.masterVolume = audio.masterVolume();
        return s;
    }

    std::string formatAudio(NullAudioBackend& audio) const {
        auto s = audioSnapshot(audio);
        std::ostringstream oss;
        oss << "System Debug — Audio\n";
        oss << "---------------------\n";
        oss << "  Sources: " << s.sourceCount << "\n";
        oss << "  Master volume: " << s.masterVolume << "\n";
        return oss.str();
    }

    // ---- Memory debug ----

    struct MemoryDebugSnapshot {
        long allocations = 0;
        long deallocations = 0;
        long liveCount = 0;
        std::size_t estimatedBytes = 0;
    };

    // Track allocations for debugging (manual increment/decrement).
    void trackAlloc(std::size_t bytes) {
        ++allocations_;
        liveCount_ = allocations_ - deallocations_;
        estimatedBytes_ += bytes;
    }
    void trackDealloc(std::size_t bytes) {
        ++deallocations_;
        liveCount_ = allocations_ - deallocations_;
        if (estimatedBytes_ >= bytes) estimatedBytes_ -= bytes;
        else estimatedBytes_ = 0;
    }

    MemoryDebugSnapshot memorySnapshot() const {
        MemoryDebugSnapshot s;
        s.allocations = allocations_;
        s.deallocations = deallocations_;
        s.liveCount = liveCount_;
        s.estimatedBytes = estimatedBytes_;
        return s;
    }

    void resetMemoryTracker() {
        allocations_ = 0;
        deallocations_ = 0;
        liveCount_ = 0;
        estimatedBytes_ = 0;
    }

    std::string formatMemory() const {
        auto s = memorySnapshot();
        std::ostringstream oss;
        oss << "System Debug — Memory\n";
        oss << "----------------------\n";
        oss << "  Allocations: " << s.allocations << "\n";
        oss << "  Deallocations: " << s.deallocations << "\n";
        oss << "  Live: " << s.liveCount << "\n";
        oss << "  Est. bytes: " << s.estimatedBytes << "\n";
        return oss.str();
    }

    // ---- Combined debug report ----
    std::string formatAll(PhysicsInspector& physInsp,
                          AssetInspector& assetInsp,
                          NullAudioBackend& audio) const {
        return formatPhysics(physInsp) + "\n" +
               formatAssets(assetInsp) + "\n" +
               formatAudio(audio) + "\n" +
               formatMemory() + "\n";
    }

private:
    uint32_t selectedBodyId_ = 0;
    PhysicsInspector::BodyDetail selectedBody_;
    bool hasSelectedBody_ = false;
    long allocations_ = 0;
    long deallocations_ = 0;
    long liveCount_ = 0;
    std::size_t estimatedBytes_ = 0;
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

        // Initialize asset browser.
        assetBrowser_ = std::make_unique<AssetBrowser>(*assetReg_);

        // Initialize audio backend.
        audioEngine_ = std::make_unique<NullAudioBackend>();
        audioEngine_->open();

        // Initialize viewport (rendering + picking).
        viewport_.init(&scene, 1280, 720);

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

    // ---- Asset Browser ----

    AssetBrowser& assetBrowser() { return *assetBrowser_; }
    const AssetBrowser& assetBrowser() const { return *assetBrowser_; }

    // ---- Viewport ----

    Viewport& viewport() { return viewport_; }
    const Viewport& viewport() const { return viewport_; }

    // ---- Selection ----

    SelectionManager& selection() { return selection_; }
    const SelectionManager& selection() const { return selection_; }

    // Convenience: select an entity in the scene.
    void selectEntity(Entity entity) { selection_.selectEntity(entity); }
    void clearSelection() { selection_.clear(); }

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

    // ---- System debug (physics/memory/audio) ----

    SystemDebug& systemDebug() { return systemDebug_; }
    const SystemDebug& systemDebug() const { return systemDebug_; }

    // Physics debug snapshot.
    SystemDebug::PhysicsDebugSnapshot physicsDebugSnapshot() const {
        return systemDebug_.physicsSnapshot(*physInsp_);
    }

    // Asset debug snapshot.
    SystemDebug::AssetDebugSnapshot assetDebugSnapshot() const {
        return systemDebug_.assetSnapshot(*assetInsp_);
    }

    // Audio debug snapshot.
    SystemDebug::AudioDebugSnapshot audioDebugSnapshot() const {
        if (audioEngine_) return systemDebug_.audioSnapshot(*audioEngine_);
        return {};
    }

    // Memory debug snapshot.
    SystemDebug::MemoryDebugSnapshot memoryDebugSnapshot() const {
        return systemDebug_.memorySnapshot();
    }

    // Format debug reports.
    std::string formatPhysicsDebug() const {
        return systemDebug_.formatPhysics(*physInsp_);
    }
    std::string formatAssetDebug() const {
        return systemDebug_.formatAssets(*assetInsp_);
    }
    std::string formatAudioDebug() const {
        return audioEngine_ ? systemDebug_.formatAudio(*audioEngine_)
                            : std::string("System Debug — Audio\n---------------------\n  No audio engine\n");
    }
    std::string formatMemoryDebug() const {
        return systemDebug_.formatMemory();
    }
    std::string formatAllDebug() const {
        if (audioEngine_)
            return systemDebug_.formatAll(*physInsp_, *assetInsp_, *audioEngine_);
        return systemDebug_.formatPhysics(*physInsp_) + "\n" +
               systemDebug_.formatAssets(*assetInsp_) + "\n" +
               systemDebug_.formatMemory() + "\n";
    }

    // Select a body for detail viewing.
    void selectBodyForDebug(uint32_t bodyId) {
        systemDebug_.selectBody(bodyId, *physInsp_);
    }
    void clearBodyDebug() { systemDebug_.clearSelectedBody(); }

    // Memory tracking.
    void trackMemoryAlloc(std::size_t bytes) { systemDebug_.trackAlloc(bytes); }
    void trackMemoryDealloc(std::size_t bytes) { systemDebug_.trackDealloc(bytes); }
    void resetMemoryDebug() { systemDebug_.resetMemoryTracker(); }

    // ---- Runtime debug ----

    RuntimeDebug& runtimeDebug() { return runtimeDebug_; }
    const RuntimeDebug& runtimeDebug() const { return runtimeDebug_; }

    // Owns a Profiler instance for live profiling in the Studio.
    Profiler& profiler() { return profiler_; }
    const Profiler& profiler() const { return profiler_; }

    // CVar registry (uses the global singleton).
    CVarRegistry& cvarRegistry() { return CVarRegistry::instance(); }

    // Tick the profiler one frame.
    void tickProfiler() { runtimeDebug_.tickFrame(profiler_); }

    // Get profiler snapshot.
    RuntimeDebug::ProfilerSnapshot profilerSnapshot() const {
        return runtimeDebug_.profilerSnapshot(profiler_);
    }

    // Get CVar snapshot.
    std::vector<RuntimeDebug::CVarSnapshot> cvarSnapshot() const {
        return runtimeDebug_.cvarSnapshot(CVarRegistry::instance());
    }

    // Format profiling data.
    std::string formatProfiler() const {
        return runtimeDebug_.formatProfiler(profiler_);
    }

    // Format CVar data.
    std::string formatCVars() const {
        return runtimeDebug_.formatCVars(CVarRegistry::instance());
    }

    // Performance HUD string.
    std::string performanceHUD() const {
        return runtimeDebug_.performanceHUD(profiler_);
    }

    // Edit a CVar at runtime.
    bool editCVar(const std::string& name, double value) {
        return runtimeDebug_.setCVar(CVarRegistry::instance(), name, value);
    }
    bool editCVarString(const std::string& name, const std::string& value) {
        return runtimeDebug_.setCVarString(CVarRegistry::instance(), name, value);
    }

    // ---- Viewport rendering ----

    // Renders the viewport panel via ImGui. Draws the grid, camera
    // controls info, and handles mouse picking/orbit input. Returns true
    // if the viewport window is open and was drawn this frame.
    bool renderViewport(ImGuiContext& imgui, const std::string& panelName = "Viewport") {
        if (!scene_) return false;

        if (!ImGui::begin(imgui, panelName)) return false;

        // Update viewport size from the window.
        viewport_.resize(
            static_cast<int>(imgui.windows[panelName].sizeX),
            static_cast<int>(imgui.windows[panelName].sizeY));

        // Handle mouse input for orbit/pan/pick.
        if (imgui.isMouseHovering(
                imgui.windows[panelName].posX, imgui.windows[panelName].posY,
                imgui.windows[panelName].sizeX, imgui.windows[panelName].sizeY)) {
            float mx = imgui.mouseX;
            float my = imgui.mouseY;

            if (imgui.isMouseClicked(0)) {
                // Left click: pick entity at cursor, or start gizmo drag.
                int hit = viewport_.pickAt(static_cast<int>(mx),
                                            static_cast<int>(my));
                if (hit >= 0 && static_cast<std::size_t>(hit) < scene_->entityCount()) {
                    Entity selected;
                    selected.index = static_cast<uint32_t>(hit);
                    selectEntity(selected);
                }
            }

            if (imgui.isMouseDown(1)) {
                // Right-drag: orbit camera.
                // (Accumulated delta approximated by current mouse position.)
                viewport_.orbit(0.01f, 0.01f);
            }
            if (imgui.isMouseDown(2)) {
                // Middle-drag: pan camera.
                viewport_.pan(fm::Vec3(0.0f, 0.0f, 0.0f));
            }
        }

        // Draw the grid lines into the ImGui draw list.
        ViewportGrid& grid = viewport_.grid();
        if (viewport_.display().showGrid) {
            // Project grid center to screen space.
            fm::Vec3 gridCenter = viewport_.camera().target();
            fm::Vec4 clip = viewport_.camera().viewProjection()
                            * fm::Vec4(gridCenter.x, gridCenter.y, gridCenter.z, 1.0f);
            if (std::fabs(clip.w) > 0.001f) {
                float ndcX = clip.x / clip.w;
                float ndcY = clip.y / clip.w;
                float cx = (ndcX * 0.5f + 0.5f) * viewport_.width();
                float cy = (1.0f - (ndcY * 0.5f + 0.5f)) * viewport_.height();

                // Draw a crosshair at grid center.
                float sz = 8.0f;
                imgui.drawCommands.push_back(fm::DrawCommand::makeLine(
                    cx - sz, cy, cx + sz, cy, 120, 120, 120, 200));
                imgui.drawCommands.push_back(fm::DrawCommand::makeLine(
                    cx, cy - sz, cx, cy + sz, 120, 120, 120, 200));
            }
        }

        // Draw HUD info: camera distance, entity count, grid state.
        std::ostringstream hud;
        hud << "Cam dist: " << viewport_.camera().distance() << "  "
            << "Entities: " << viewport_.visibleEntityCount() << "  "
            << "Grid: " << (viewport_.display().showGrid ? "on" : "off");
        auto win = imgui.windows[panelName];
        imgui.drawCommands.push_back(fm::DrawCommand::makeText(
            win.posX + imgui.padding, win.posY + imgui.padding + 32,
            0, 16, 200, 200, 200, 255, hud.str()));

        ImGui::end(imgui);
        return true;
    }

    // ---- Panel rendering (Hierarchy, Inspector, Assets) ----

    // Renders the hierarchy panel via ImGui. Returns true if drawn.
    bool renderHierarchyPanel(ImGuiContext& imgui,
                              const std::string& panelName = "Hierarchy") {
        if (!hierEditor_ || !sceneInsp_) return false;
        return fm::renderHierarchyPanel(imgui, *hierEditor_, *sceneInsp_, panelName);
    }

    // Renders the scene inspector panel via ImGui. Returns true if drawn.
    bool renderScenePanel(ImGuiContext& imgui,
                          const std::string& panelName = "Scene Inspector") {
        if (!sceneInsp_) return false;
        return fm::renderSceneInspectorPanel(imgui, *sceneInsp_, panelName);
    }

    // Renders the asset inspector panel via ImGui. Returns true if drawn.
    bool renderAssetPanel(ImGuiContext& imgui,
                          const std::string& panelName = "Assets") {
        if (!assetInsp_) return false;
        return fm::renderAssetInspectorPanel(imgui, *assetInsp_, panelName);
    }

    // Renders the asset browser panel via ImGui (grid/list view,
    // preview, drag-drop, import pipeline). Returns true if drawn.
    bool renderAssetBrowserPanel(ImGuiContext& imgui,
                                  const std::string& panelName = "Asset Browser") {
        if (!assetBrowser_) return false;
        return assetBrowser_->render(imgui, panelName);
    }

    // Frame the viewport camera to fit all scene entities.
    void frameViewport() {
        if (scene_) viewport_.frameScene();
    }

    // ---- Session actions ----

    SessionActions& actions() { return actions_; }
    const SessionActions& actions() const { return actions_; }

    // Apply a quick-start template to the current layout.
    bool applyTemplate(const std::string& templateName) {
        auto templates = SessionActions::getTemplates();
        for (const auto& t : templates) {
            if (t.name == templateName) {
                // Start with all panels hidden.
                for (auto& entry : layout_.panels()) {
                    entry.visible = false;
                }
                // Show template panels.
                for (const auto& id : t.visiblePanels) {
                    layout_.setPanelVisible(id, true);
                }
                return true;
            }
        }
        return false;
    }

    // List available template names.
    std::vector<std::string> listTemplates() const {
        auto templates = SessionActions::getTemplates();
        std::vector<std::string> names;
        for (const auto& t : templates) {
            names.push_back(t.name);
        }
        return names;
    }

    // ---- Workspace presets ----

    WorkspacePresetManager& presetManager() { return presetManager_; }
    const WorkspacePresetManager& presetManager() const { return presetManager_; }

    // Save the current workspace state as a preset.
    void savePreset(const std::string& name) {
        WorkspacePreset p;
        p.name = name;
        p.layoutJson = layout_.serialize();
        p.selectionJson = selection_.serialize();
        p.playState = isPlaying() ? "playing" : (isPaused() ? "paused" : "stopped");
        p.timeScale = editorState_.timeScale();
        p.cvarValues = cvarRegistry().exportConfig();
        presetManager_.save(p);
    }

    // Apply a preset to the current session.
    bool applyPreset(const std::string& name) {
        WorkspacePreset p;
        if (!presetManager_.load(name, p)) return false;

        // Restore layout.
        layout_.deserialize(p.layoutJson);

        // Restore selection.
        selection_.deserialize(p.selectionJson);

        // Restore playback state.
        if (p.playState == "playing") editorState_.play();
        else if (p.playState == "paused") editorState_.pause();
        else editorState_.stop();

        // Restore time scale.
        editorState_.setTimeScale(p.timeScale);

        // Restore CVar values.
        cvarRegistry().importConfig(p.cvarValues);
        return true;
    }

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
        oss << "\"layout\":" << snap.layout << ",";
        oss << "\"selection\":" << selection_.serialize();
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

        // Parse selection.
        auto selPos = text.find("\"selection\":");
        if (selPos != std::string::npos) {
            size_t s = selPos + 12;
            while (s < text.size() && (text[s] == ' ' || text[s] == '\t')) ++s;
            if (text[s] == '{') {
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
                    selection_.deserialize(text.substr(s, e - s + 1));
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

        palette_.registerCommand("selection.clear", "Clear Selection", "Selection", [this]() {
            selection_.clear();
        });
        palette_.registerCommand("selection.entity", "Select Entity", "Selection", [this]() {
            // Select the first entity in the scene (demo action).
            if (scene_ && scene_->entityCount() > 0) {
                bool found = false;
                Entity first{};
                scene_->forEachEntity([&](Entity e, const Transform&) {
                    if (!found) { found = true; first = e; }
                });
                if (found) selection_.selectEntity(first);
            }
        });
        palette_.registerCommand("selection.asset", "Select First Asset", "Selection", [this]() {
            if (assetReg_ && assetReg_->count() > 0) {
                selection_.selectAsset(0);
            }
        });

        palette_.registerCommand("preset.save", "Save Workspace Preset", "Presets", [this]() {
            // Demo: save current state as "preset1".
            savePreset("preset1");
        });
        palette_.registerCommand("preset.load", "Load Workspace Preset", "Presets", [this]() {
            // Demo: load "preset1".
            applyPreset("preset1");
        });
        palette_.registerCommand("preset.list", "List Workspace Presets", "Presets", [this]() {
            // No-op — presets are in-memory.
        });
        palette_.registerCommand("preset.delete", "Delete Workspace Preset", "Presets", [this]() {
            // Demo: delete "preset1".
            presetManager_.remove("preset1");
        });

        palette_.registerCommand("action.undo", "Undo Last Action", "Actions", [this]() {
            actions_.undo();
        });
        palette_.registerCommand("action.redo", "Redo Last Action", "Actions", [this]() {
            actions_.redo();
        });
        palette_.registerCommand("action.clear", "Clear Action History", "Actions", [this]() {
            actions_.clearHistory();
        });
        palette_.registerCommand("template.apply", "Apply Level Editor Template", "Templates", [this]() {
            applyTemplate("Level Editor");
        });
        palette_.registerCommand("template.minimal", "Apply Minimal Template", "Templates", [this]() {
            applyTemplate("Minimal");
        });

        palette_.registerCommand("viewport.frame", "Frame Viewport Camera", "Viewport", [this]() {
            frameViewport();
        });
        palette_.registerCommand("viewport.reset", "Reset Viewport Camera", "Viewport", [this]() {
            if (scene_) {
                viewport_.frameScene();
                viewport_.orbit(0.0f, 0.0f);
            }
        });
        palette_.registerCommand("viewport.toggle_grid", "Toggle Grid", "Viewport", [this]() {
            viewport_.display().showGrid = !viewport_.display().showGrid;
        });
        palette_.registerCommand("viewport.toggle_gizmos", "Toggle Gizmos", "Viewport", [this]() {
            viewport_.display().showGizmos = !viewport_.display().showGizmos;
        });
        palette_.registerCommand("assets.browser.import", "Import Asset", "Asset Browser", [this]() {
            if (assetBrowser_) {
                assetBrowser_->importAsset("Imported Asset", AssetType::Custom, 0, "");
            }
        });
        palette_.registerCommand("assets.browser.toggle_view", "Toggle Asset Browser View", "Asset Browser", [this]() {
            if (assetBrowser_) {
                auto& ab = *assetBrowser_;
                ab.setViewMode(ab.viewMode() == AssetBrowser::ViewMode::Grid
                    ? AssetBrowser::ViewMode::List
                    : AssetBrowser::ViewMode::Grid);
            }
        });
        palette_.registerCommand("assets.browser.reset", "Reset Asset Browser", "Asset Browser", [this]() {
            if (assetBrowser_) {
                assetBrowser_->pipeline().reset();
                assetBrowser_->endDrag();
            }
        });

        palette_.registerCommand("profiler.tick", "Tick Profiler Frame", "Debug", [this]() {
            tickProfiler();
        });
        palette_.registerCommand("profiler.reset", "Reset Profiler", "Debug", [this]() {
            profiler_.reset();
        });
        palette_.registerCommand("cvar.toggle.debug", "Toggle Debug CVar", "Debug", [this]() {
            CVarRegistry::instance().registerBool("fm.debug", true,
                "Enable debug output", false);
            // Toggle the value.
            const CVar* cv = CVarRegistry::instance().get("fm.debug");
            if (cv) editCVar("fm.debug", cv->getBool() ? 0.0 : 1.0);
        });
        palette_.registerCommand("cvar.set.gravity", "Set Gravity CVar", "Debug", [this]() {
            CVarRegistry::instance().registerFloat("fm.gravity", 9.81,
                "Gravity constant", false);
            editCVar("fm.gravity", 20.0);
        });
        palette_.registerCommand("hud.show", "Show Performance HUD", "Debug", [this]() {
            // Demo: tick profiler and print HUD (no-op in headless mode).
            tickProfiler();
        });

        palette_.registerCommand("debug.physics", "Debug Physics Snapshot", "System Debug", [this]() {
            // Demo: step physics and capture contact data.
            if (world_) physInsp_->step(1.0f / 60.0f);
        });
        palette_.registerCommand("debug.select_body", "Select First Body for Debug", "System Debug", [this]() {
            // Demo: select the first body for detail viewing.
            auto bodies = physInsp_->listBodies();
            if (!bodies.empty()) selectBodyForDebug(bodies[0].id);
        });
        palette_.registerCommand("debug.clear_body", "Clear Body Debug Selection", "System Debug", [this]() {
            clearBodyDebug();
        });
        palette_.registerCommand("debug.memory.reset", "Reset Memory Tracker", "System Debug", [this]() {
            resetMemoryDebug();
        });
        palette_.registerCommand("debug.audio.play", "Play Test Audio", "System Debug", [this]() {
            // Demo: create and play a test audio source.
            if (audioEngine_) {
                AudioSource* src = audioEngine_->createSource();
                if (src) src->play();
            }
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
    std::unique_ptr<AssetBrowser> assetBrowser_;

    Viewport viewport_;

    EditorState editorState_;
    PanelLayout layout_;
    CommandPalette palette_;
    SelectionManager selection_;
    WorkspacePresetManager presetManager_;
    SessionActions actions_;
    RuntimeDebug runtimeDebug_;
    Profiler profiler_;
    SystemDebug systemDebug_;
    std::unique_ptr<NullAudioBackend> audioEngine_;
};

} // namespace fm
