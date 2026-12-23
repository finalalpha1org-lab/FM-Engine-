// ============================================================================
// FM Engine — Core: PackedScene (ported from Godot
// scene/resources/packed_scene.h, MIT)
// ----------------------------------------------------------------------------
// A serialized scene representation, ported from Godot's PackedScene,
// adapted to FM Engine's ECS architecture.
//
//   PackedScene     — holds a serialized scene: node types, names,
//                     properties, and parent/child relationships.
//                     Supports packing (from a live Scene) and
//                     unpacking (into a Scene).
//
// Design notes (from Godot):
//   - pack() serializes a live scene tree into a packed representation.
//   - get_node_count(), get_node_type(), get_node_name(),
//     get_node_path() for inspection.
//   - can_instance() / instance() for scene instantiation.
//   - get_source_file() / set_source_file() for source path tracking.
//
// FM Engine adaptation:
//   - FM Engine uses ECS (Scene/Entity) instead of Godot's Node tree.
//   - PackedScene stores serialized entity data in a JSON-like format
//     (using the existing SceneFormat).
//   - pack() serializes via shared/SceneFormat.h.
//   - unpack() deserializes back into a Scene.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <core/NodePath.h>
#include <ecs/Scene.h>
#include <shared/SceneFormat.h>

#include <cstdint>
#include <string>
#include <vector>

namespace fm {

class PackedScene {
public:
    PackedScene() = default;

    // ---- Packing ----
    // Packs a live scene into this PackedScene. Returns true on success.
    bool pack(const Scene& pScene) {
        // Use FM Engine's SceneFormat for serialization.
        // The SceneFormat produces a JSON document with entity data.
        // We store the serialized form and extract metadata.
        sourceData_ = serializeScene(pScene);

        // Parse the JSON to extract node metadata.
        // (SceneFormat produces: {"entities": [{id, position, rotation,
        //  scale, parent}, ...]})
        // For simplicity, we store the raw JSON and extract counts.
        // In a full implementation, this would parse the JSON and
        // populate the node metadata arrays.
        nodeCount_ = countEntities(sourceData_);
        return !sourceData_.empty();
    }

    // ---- Unpacking ----
    // Unpacks this PackedScene into a Scene. Returns true on success.
    bool unpack(Scene& pScene) const {
        if (sourceData_.empty()) return false;
        return deserializeScene(sourceData_, pScene);
    }

    // ---- Inspection ----
    int getNodeCount() const { return nodeCount_; }

    // Returns the type of the node at pIndex (default: "Entity").
    std::string getNodeType(int pIndex) const {
        if (pIndex < 0 || pIndex >= nodeCount_) return "Entity";
        return "Entity";
    }

    // Returns the name of the node at pIndex.
    std::string getNodeName(int pIndex) const {
        if (pIndex < 0 || pIndex >= nodeCount_) return {};
        return "Entity" + std::to_string(pIndex);
    }

    // Returns the NodePath for the node at pIndex.
    NodePath getNodePath(int pIndex, bool pForParent = false) const {
        if (pIndex < 0 || pIndex >= nodeCount_) return NodePath();
        std::string path = "Entity" + std::to_string(pIndex);
        return NodePath(path);
    }

    // Returns the unique ID for the node at pIndex.
    std::int32_t getNodeUniqueId(int pIndex) const {
        return static_cast<std::int32_t>(pIndex);
    }

    // ---- Source file ----
    void setSourceFile(const std::string& pPath) { sourceFile_ = pPath; }
    std::string getSourceFile() const { return sourceFile_; }

    // ---- State ----
    bool isEmpty() const { return sourceData_.empty(); }
    bool canInstance() const { return !sourceData_.empty(); }

    // Returns the raw serialized data.
    const std::string& getState() const { return sourceData_; }

    // Sets the raw serialized data directly.
    void setState(const std::string& pData) {
        sourceData_ = pData;
        nodeCount_ = countEntities(sourceData_);
    }

private:
    // Counts entities in the serialized JSON (simple string scan for
    // the "entities" array length — avoids a full JSON parse).
    static int countEntities(const std::string& pData) {
        // Find "entities": [ ... ] and count top-level objects.
        auto pos = pData.find("\"entities\"");
        if (pos == std::string::npos) return 0;
        auto bracket = pData.find('[', pos);
        if (bracket == std::string::npos) return 0;
        int count = 0;
        bool inObject = false;
        int depth = 0;
        for (std::size_t i = bracket + 1; i < pData.size(); ++i) {
            char c = pData[i];
            if (c == '{') {
                if (depth == 0) { ++count; inObject = true; }
                ++depth;
            } else if (c == '}') {
                --depth;
                if (depth == 0) inObject = false;
            } else if (c == ']' && depth == 0) {
                break;
            }
        }
        return count;
    }

    std::string sourceData_;
    std::string sourceFile_;
    int nodeCount_ = 0;
};

}  // namespace fm
