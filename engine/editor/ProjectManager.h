// ============================================================================
// FM Engine — Editor: PC & Web Project Manager (Godot/Unreal/Unity-style)
// ----------------------------------------------------------------------------
// Manages the engine's project hub on both Desktop PC (persisted via local
// JSON catalog `projects.json`) and Web/Wasm (synced with IndexedDB).
//
// Features:
//   * Built-in starter templates: Empty 3D, 3D Action Starter, 2D Game Starter,
//     UI App / Menu Showcase
//   * Project registry: create, open (updates lastOpened timestamp), duplicate,
//     rename, delete, star/pin, backend selection (renderer + physics), search,
//     category filter, and sorting (recent / name / starred)
//   * Exact JSON round-trip via shared/Json.h
// ============================================================================
#pragma once

#include "../../shared/Json.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fm {

struct ProjectTemplateInfo {
    std::string id;
    std::string name;
    std::string category;        // "3D" | "2D" | "UI"
    std::string description;
    std::string defaultRenderer; // "three" | "babylon" | "fm-rhi"
    std::string defaultPhysics;  // "jolt" | "rapier" | "fm-ref"
    std::string rootNodeType;    // "Node3D" | "Node2D" | "Control"
    std::string recommendedMode; // "3d" | "2d"
};

struct ProjectEntry {
    std::string id;
    std::string name = "New Project";
    std::string path;            // local PC path or virtual id
    std::string templateId = "empty_3d";
    std::string renderer = "three";
    std::string physics = "jolt";
    std::string engineVersion = "4.8";
    std::uint64_t createdEpoch = 0;
    std::uint64_t lastOpenedEpoch = 0;
    std::uint64_t sizeBytes = 0;
    bool starred = false;
    std::vector<std::string> tags;
};

class ProjectManager {
public:
    ProjectManager() = default;

    static std::uint64_t currentEpochMs() {
        using namespace std::chrono;
        return static_cast<std::uint64_t>(
            duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
    }

    static std::vector<ProjectTemplateInfo> builtInTemplates() {
        return {
            {
                "empty_3d",
                "Empty 3D Scene",
                "3D",
                "Clean 3D workspace with Main root, SunLight, and MainCamera ready to build from scratch.",
                "three",
                "jolt",
                "Node3D",
                "3d",
            },
            {
                "starter_3d",
                "3D Action Starter",
                "3D",
                "Starter 3D stage with WorldEnvironment atmospheric sky + bloom, ground collider, player capsule, and physics prop.",
                "three",
                "jolt",
                "Node3D",
                "3d",
            },
            {
                "platformer_2d",
                "2D Game Starter",
                "2D",
                "2D workspace setup with Camera2D, player CharacterBody2D, floor collider, and collectible Area2D.",
                "three",
                "jolt",
                "Node2D",
                "2d",
            },
            {
                "ui_showcase",
                "UI App / Menu",
                "UI",
                "Responsive Control UI canvas with Panel, Title Label, Start Button, Volume Slider, and Health/Progress bar.",
                "three",
                "jolt",
                "Control",
                "2d",
            },
        };
    }

    static const ProjectTemplateInfo* findTemplate(const std::string& templateId) {
        static const std::vector<ProjectTemplateInfo> catalog = builtInTemplates();
        for (const auto& t : catalog) {
            if (t.id == templateId) return &t;
        }
        return nullptr;
    }

    std::size_t count() const { return entries_.size(); }
    const std::vector<ProjectEntry>& entries() const { return entries_; }

    const ProjectEntry* find(const std::string& id) const {
        for (const auto& e : entries_) {
            if (e.id == id) return &e;
        }
        return nullptr;
    }

    ProjectEntry* findMutable(const std::string& id) {
        for (auto& e : entries_) {
            if (e.id == id) return &e;
        }
        return nullptr;
    }

    bool createProject(const std::string& name,
                       const std::string& templateId = "empty_3d",
                       const std::string& path = "",
                       const std::string& renderer = "",
                       const std::string& physics = "",
                       ProjectEntry* outEntry = nullptr) {
        std::string trimmed = trim(name);
        if (trimmed.empty()) return false;
        const ProjectTemplateInfo* tpl = findTemplate(templateId);
        std::string useTpl = tpl ? tpl->id : std::string("empty_3d");
        std::uint64_t now = currentEpochMs();
        ProjectEntry e;
        e.id = generateId();
        e.name = trimmed;
        e.templateId = useTpl;
        e.renderer = !renderer.empty() ? renderer : (tpl ? tpl->defaultRenderer : std::string("three"));
        e.physics = !physics.empty() ? physics : (tpl ? tpl->defaultPhysics : std::string("jolt"));
        e.path = !path.empty() ? path : defaultPathFor(trimmed);
        e.engineVersion = "4.8";
        e.createdEpoch = now;
        e.lastOpenedEpoch = now;
        if (tpl) e.tags.push_back(tpl->category);
        entries_.push_back(e);
        if (outEntry) *outEntry = e;
        return true;
    }

    bool upsertEntry(const ProjectEntry& entry) {
        if (entry.id.empty()) return false;
        if (ProjectEntry* existing = findMutable(entry.id)) {
            *existing = entry;
            return true;
        }
        entries_.push_back(entry);
        return true;
    }

    bool openProject(const std::string& id, std::uint64_t nowEpoch = 0) {
        ProjectEntry* e = findMutable(id);
        if (!e) return false;
        e->lastOpenedEpoch = nowEpoch > 0 ? nowEpoch : currentEpochMs();
        return true;
    }

    bool duplicateProject(const std::string& id, const std::string& newName = "", ProjectEntry* outEntry = nullptr) {
        const ProjectEntry* src = find(id);
        if (!src) return false;
        ProjectEntry copy = *src;
        copy.id = generateId();
        copy.name = trim(newName).empty() ? (src->name + " Copy") : trim(newName);
        copy.path = defaultPathFor(copy.name);
        std::uint64_t now = currentEpochMs();
        copy.createdEpoch = now;
        copy.lastOpenedEpoch = now;
        copy.starred = false;
        entries_.push_back(copy);
        if (outEntry) *outEntry = copy;
        return true;
    }

    bool renameProject(const std::string& id, const std::string& newName) {
        std::string trimmed = trim(newName);
        if (trimmed.empty()) return false;
        ProjectEntry* e = findMutable(id);
        if (!e) return false;
        e->name = trimmed;
        e->lastOpenedEpoch = currentEpochMs();
        return true;
    }

    bool deleteProject(const std::string& id) {
        for (auto it = entries_.begin(); it != entries_.end(); ++it) {
            if (it->id == id) {
                entries_.erase(it);
                return true;
            }
        }
        return false;
    }

    bool toggleStar(const std::string& id) {
        ProjectEntry* e = findMutable(id);
        if (!e) return false;
        e->starred = !e->starred;
        return true;
    }

    bool setBackends(const std::string& id, const std::string& renderer, const std::string& physics) {
        ProjectEntry* e = findMutable(id);
        if (!e) return false;
        if (!renderer.empty()) e->renderer = renderer;
        if (!physics.empty()) e->physics = physics;
        return true;
    }

    bool setSizeBytes(const std::string& id, std::uint64_t bytes) {
        ProjectEntry* e = findMutable(id);
        if (!e) return false;
        e->sizeBytes = bytes;
        return true;
    }

    void clear() { entries_.clear(); }

    // Filter + sort matching both Desktop UI and Web Project Manager.
    std::vector<ProjectEntry> query(const std::string& search = "",
                                    const std::string& filterCategory = "all",
                                    const std::string& sortMode = "recent") const {
        std::string q = toLower(trim(search));
        std::string cat = toLower(trim(filterCategory));
        std::vector<ProjectEntry> out;
        for (const auto& e : entries_) {
            if (cat == "starred" && !e.starred) continue;
            if (cat == "3d") {
                const auto* tpl = findTemplate(e.templateId);
                if (tpl && tpl->category != "3D") continue;
            }
            if (cat == "2d") {
                const auto* tpl = findTemplate(e.templateId);
                if (tpl && tpl->category != "2D" && tpl->category != "UI") continue;
            }
            if (!q.empty()) {
                std::string hay = toLower(e.name + " " + e.templateId + " " + e.renderer + " " + e.physics);
                if (hay.find(q) == std::string::npos) continue;
            }
            out.push_back(e);
        }

        std::sort(out.begin(), out.end(), [&](const ProjectEntry& a, const ProjectEntry& b) {
            if (sortMode == "name") {
                return toLower(a.name) < toLower(b.name);
            }
            if (sortMode == "starred") {
                if (a.starred != b.starred) return a.starred && !b.starred;
            }
            if (a.lastOpenedEpoch != b.lastOpenedEpoch) return a.lastOpenedEpoch > b.lastOpenedEpoch;
            return a.name < b.name;
        });
        return out;
    }

    std::string serializeRegistryJson() const {
        std::vector<JsonValue> arr;
        arr.reserve(entries_.size());
        for (const auto& e : entries_) {
            std::vector<JsonValue> tagsArr;
            tagsArr.reserve(e.tags.size());
            for (const auto& t : e.tags) tagsArr.push_back(JsonValue::makeString(t));

            std::vector<std::pair<std::string, JsonValue>> obj;
            obj.emplace_back("id", JsonValue::makeString(e.id));
            obj.emplace_back("name", JsonValue::makeString(e.name));
            obj.emplace_back("path", JsonValue::makeString(e.path));
            obj.emplace_back("templateId", JsonValue::makeString(e.templateId));
            obj.emplace_back("renderer", JsonValue::makeString(e.renderer));
            obj.emplace_back("physics", JsonValue::makeString(e.physics));
            obj.emplace_back("engineVersion", JsonValue::makeString(e.engineVersion));
            obj.emplace_back("createdEpoch", JsonValue::makeNumber(static_cast<double>(e.createdEpoch)));
            obj.emplace_back("lastOpenedEpoch", JsonValue::makeNumber(static_cast<double>(e.lastOpenedEpoch)));
            obj.emplace_back("sizeBytes", JsonValue::makeNumber(static_cast<double>(e.sizeBytes)));
            obj.emplace_back("starred", JsonValue::makeBool(e.starred));
            obj.emplace_back("tags", JsonValue::makeArray(std::move(tagsArr)));
            arr.push_back(JsonValue::makeObject(std::move(obj)));
        }
        std::vector<std::pair<std::string, JsonValue>> root;
        root.emplace_back("format", JsonValue::makeString("fm-project-registry"));
        root.emplace_back("version", JsonValue::makeNumber(1));
        root.emplace_back("projects", JsonValue::makeArray(std::move(arr)));
        return serializeJson(JsonValue::makeObject(std::move(root)));
    }

    bool deserializeRegistryJson(const std::string& json) {
        JsonValue root;
        if (!parseJson(json, root) || root.type() != JsonValue::Type::Object) return false;
        const JsonValue* list = root.find("projects");
        if (!list || list->type() != JsonValue::Type::Array) return false;

        std::vector<ProjectEntry> parsed;
        for (const auto& item : list->asArray()) {
            if (item.type() != JsonValue::Type::Object) continue;
            ProjectEntry e;
            auto getStr = [&](const char* k, std::string& dst) {
                if (const auto* v = item.find(k); v && v->type() == JsonValue::Type::String) dst = v->asString();
            };
            auto getU64 = [&](const char* k, std::uint64_t& dst) {
                if (const auto* v = item.find(k); v && v->type() == JsonValue::Type::Number && v->asNumber() >= 0.0) {
                    dst = static_cast<std::uint64_t>(v->asNumber());
                }
            };
            getStr("id", e.id);
            getStr("name", e.name);
            getStr("path", e.path);
            getStr("templateId", e.templateId);
            getStr("renderer", e.renderer);
            getStr("physics", e.physics);
            getStr("engineVersion", e.engineVersion);
            getU64("createdEpoch", e.createdEpoch);
            getU64("lastOpenedEpoch", e.lastOpenedEpoch);
            getU64("sizeBytes", e.sizeBytes);
            if (const auto* v = item.find("starred"); v && v->type() == JsonValue::Type::Bool) e.starred = v->asBool();
            if (const auto* t = item.find("tags"); t && t->type() == JsonValue::Type::Array) {
                for (const auto& tag : t->asArray()) {
                    if (tag.type() == JsonValue::Type::String) e.tags.push_back(tag.asString());
                }
            }
            if (!e.id.empty() && !e.name.empty()) parsed.push_back(std::move(e));
        }
        entries_ = std::move(parsed);
        return true;
    }

    bool saveRegistry(const std::string& filePath) const {
        std::ofstream out(filePath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;
        out << serializeRegistryJson();
        return out.good();
    }

    bool loadRegistry(const std::string& filePath) {
        std::ifstream in(filePath, std::ios::binary);
        if (!in.is_open()) return false;
        std::ostringstream ss;
        ss << in.rdbuf();
        return deserializeRegistryJson(ss.str());
    }

private:
    std::vector<ProjectEntry> entries_;
    std::uint64_t seq_ = 0;

    std::string generateId() {
        ++seq_;
        return "p" + std::to_string(currentEpochMs()) + "_" + std::to_string(seq_);
    }

    static std::string trim(const std::string& s) {
        std::size_t a = 0;
        while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
        std::size_t b = s.size();
        while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
        return s.substr(a, b - a);
    }

    static std::string toLower(const std::string& s) {
        std::string r = s;
        for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return r;
    }

    static std::string defaultPathFor(const std::string& name) {
        std::string slug;
        for (char c : name) {
            if (std::isalnum(static_cast<unsigned char>(c))) slug += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            else if (c == ' ' || c == '-' || c == '_') slug += '_';
        }
        if (slug.empty()) slug = "project";
        return "projects/" + slug + "/project.fm";
    }
};

} // namespace fm
