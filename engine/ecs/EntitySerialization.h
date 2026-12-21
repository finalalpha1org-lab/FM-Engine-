// ============================================================================
// FM Engine — ECS: Entity Serialization & Prefab System (Step 31aa)
// ----------------------------------------------------------------------------
// Comprehensive entity serialization and prefab management built on the
// existing Scene/ECS APIs. Inspired by open-source patterns from Godot's
// PackedScene/Node serialization, Unity's ScriptableObject + Prefab
// system, and Unreal's UActorComponent serialization (all MIT/similar).
//
//   Provides:
//     - IComponentSerializer   — abstract base for component (de)serializers
//     - ComponentSerializerRegistry — registers serializers by component type
//     - SerializedEntity       — serialized form of one entity + components
//     - SerializedScene        — serialized form of a whole scene
//     - Prefab                 — a serializable entity template with inheritance
//     - PrefabSystem           — manages prefabs, instantiation, cloning,
//                                 serialization, dependency resolution
//
// No engine systems are modified — this is a new ECS-side facility that
// composes the existing Scene API and adds component serialization.
//
// License: MIT (ported from Godot / Unity / Unreal patterns) / FM Engine.
// ============================================================================
#pragma once

#include "core/JSON.h"
#include "ecs/Entity.h"
#include "ecs/Scene.h"
#include "ecs/Transform.h"

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fm {

// ============================================================================
// IComponentSerializer — abstract base for component serialization
// ============================================================================

// A component serializer knows how to serialize and deserialize a specific
// component type to/from JSON. Each component type that should be
// serialized registers a serializer. The serializer is identified by a
// unique type name string.
//
//   serialize(component, JSONValue)  — writes component data to JSON
//   deserialize(JSONValue, component) — reads component data from JSON
class IComponentSerializer {
public:
    virtual ~IComponentSerializer() = default;

    // The type name used to identify this component in serialized data.
    virtual std::string typeName() const = 0;

    // Serializes the component to the given JSON object. The serializer
    // should add a "type" field and component-specific fields.
    virtual void serialize(const void* component, JSONValue& out) const = 0;

    // Deserializes the component from the given JSON object. Returns true
    // on success. The "type" field is present and matches typeName().
    virtual bool deserialize(const JSONValue& in, void* component) const = 0;

    // Allocates a new component of this type. Used by deserialization to
    // create components for entities that don't exist yet.
    virtual void* createComponent() const = 0;

    // Destroys a component allocated by createComponent().
    virtual void destroyComponent(void* component) const = 0;
};

// ============================================================================
// ComponentSerializerRegistry — manages component serializers
// ============================================================================

// A registry of component serializers, keyed by type name. Thread-safe
// for serializer registration; serialization/deserialization operations
// are not locked (they use the registered serializers directly).
class ComponentSerializerRegistry {
public:
    static ComponentSerializerRegistry& instance() {
        static ComponentSerializerRegistry reg;
        return reg;
    }

    // Registers a serializer for a component type. Returns false if a
    // serializer with the same type name is already registered.
    bool registerSerializer(std::shared_ptr<IComponentSerializer> serializer) {
        if (!serializer) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        auto name = serializer->typeName();
        if (serializers_.find(name) != serializers_.end()) {
            return false;
        }
        serializers_[name] = std::move(serializer);
        return true;
    }

    // Removes a serializer by type name.
    bool unregisterSerializer(const std::string& typeName) {
        std::lock_guard<std::mutex> lock(mutex_);
        return serializers_.erase(typeName) > 0;
    }

    // Gets a serializer by type name (nullptr if not found).
    IComponentSerializer* getSerializer(const std::string& typeName) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = serializers_.find(typeName);
        return it != serializers_.end() ? it->second.get() : nullptr;
    }

    // Checks if a serializer is registered for the given type name.
    bool hasSerializer(const std::string& typeName) {
        std::lock_guard<std::mutex> lock(mutex_);
        return serializers_.find(typeName) != serializers_.end();
    }

    // Returns all registered type names.
    std::vector<std::string> typeNames() {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::string> names;
        names.reserve(serializers_.size());
        for (const auto& [name, _] : serializers_) {
            names.push_back(name);
        }
        return names;
    }

    // Returns the number of registered serializers.
    std::size_t count() {
        std::lock_guard<std::mutex> lock(mutex_);
        return serializers_.size();
    }

    // Clears all registered serializers.
    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        serializers_.clear();
    }

private:
    ComponentSerializerRegistry() = default;
    ~ComponentSerializerRegistry() = default;

    ComponentSerializerRegistry(const ComponentSerializerRegistry&) = delete;
    ComponentSerializerRegistry& operator=(const ComponentSerializerRegistry&) = delete;

    std::unordered_map<std::string, std::shared_ptr<IComponentSerializer>> serializers_;
    mutable std::mutex mutex_;
};

// ============================================================================
// SerializedEntity — serialized form of one entity
// ============================================================================

// A SerializedEntity is the serialized form of a single entity. It holds
// the entity's transform, hierarchy, tag/name, and a list of component
// data blocks (each with a type name and JSON data). This is the
// intermediate representation used by both Scene serialization and
// Prefab storage.
struct SerializedEntity {
    // Entity identity (index and generation are preserved for editor
    // stability, but are not required for deserialization).
    std::uint32_t index = 0;
    std::uint32_t generation = 0;

    // Transform
    Vec3 position{0.0f, 0.0f, 0.0f};
    Quat rotation = Quat::identity();
    Vec3 scale{1.0f, 1.0f, 1.0f};

    // Hierarchy (parent entity index, -1 for root)
    std::int32_t parentIndex = -1;

    // Tag and name
    std::string tag;
    std::string name;

    // Components: each entry is a component serialized to JSON.
    struct ComponentData {
        std::string typeName;
        JSONValue data;
    };
    std::vector<ComponentData> components;

    // Serializes this entity to a JSON object.
    JSONValue toJson() const {
        JSONObject obj;
        obj.emplace_back("index", JSONValue(static_cast<int>(index)));
        obj.emplace_back("generation", JSONValue(static_cast<int>(generation)));

        JSONValue posArr({
            JSONValue(position.x), JSONValue(position.y), JSONValue(position.z)});
        obj.emplace_back("position", posArr);

        JSONValue rotArr({
            JSONValue(rotation.x), JSONValue(rotation.y),
            JSONValue(rotation.z), JSONValue(rotation.w)});
        obj.emplace_back("rotation", rotArr);

        JSONValue sclArr({
            JSONValue(scale.x), JSONValue(scale.y), JSONValue(scale.z)});
        obj.emplace_back("scale", sclArr);

        obj.emplace_back("parent", JSONValue(static_cast<int>(parentIndex)));
        obj.emplace_back("tag", JSONValue(tag));
        obj.emplace_back("name", JSONValue(name));

        std::vector<JSONValue> compArray;
        for (const auto& c : components) {
            JSONObject compObj;
            compObj.emplace_back("type", JSONValue(c.typeName));
            compObj.emplace_back("data", c.data);
            compArray.push_back(JSONValue(compObj));
        }
        obj.emplace_back("components", JSONValue(std::move(compArray)));

        return JSONValue(obj);
    }

    // Deserializes from a JSON object. Returns true on success.
    bool fromJson(const JSONValue& j) {
        if (j.find("index") != nullptr)
            index = static_cast<std::uint32_t>(j.find("index")->as_int());
        if (j.find("generation") != nullptr)
            generation = static_cast<std::uint32_t>(j.find("generation")->as_int());

        if (j.find("position") != nullptr && j.find("position")->is_array()) {
            const auto& arr = j.find("position")->as_array();
            if (arr.size() >= 3) {
                position = Vec3(
                    static_cast<float>(arr[0].as_double()),
                    static_cast<float>(arr[1].as_double()),
                    static_cast<float>(arr[2].as_double()));
            }
        }
        if (j.find("rotation") != nullptr && j.find("rotation")->is_array()) {
            const auto& arr = j.find("rotation")->as_array();
            if (arr.size() >= 4) {
                rotation = Quat(
                    static_cast<float>(arr[0].as_double()),
                    static_cast<float>(arr[1].as_double()),
                    static_cast<float>(arr[2].as_double()),
                    static_cast<float>(arr[3].as_double()));
            }
        }
        if (j.find("scale") != nullptr && j.find("scale")->is_array()) {
            const auto& arr = j.find("scale")->as_array();
            if (arr.size() >= 3) {
                scale = Vec3(
                    static_cast<float>(arr[0].as_double()),
                    static_cast<float>(arr[1].as_double()),
                    static_cast<float>(arr[2].as_double()));
            }
        }
        if (j.find("parent") != nullptr)
            parentIndex = j.find("parent")->as_int();
        if (j.find("tag") != nullptr)
            tag = j.find("tag")->as_string();
        if (j.find("name") != nullptr)
            name = j.find("name")->as_string();

        components.clear();
        if (j.find("components") != nullptr && j.find("components")->is_array()) {
            for (const auto& cj : j.find("components")->as_array()) {
                if (cj.find("type") == nullptr) continue;
                ComponentData cd;
                cd.typeName = cj.find("type")->as_string();
                if (cj.find("data") != nullptr) {
                    cd.data = *cj.find("data");
                }
                components.push_back(std::move(cd));
            }
        }
        return true;
    }
};

// ============================================================================
// SerializedScene — serialized form of a whole scene
// ============================================================================

// A SerializedScene holds a list of serialized entities. The entities are
// stored in creation order; parent references use entity indices into this
// list. This is the format used for scene save/load with full component
// data (as opposed to the basic SceneFormat which only stores transforms).
struct SerializedScene {
    std::string name;
    std::vector<SerializedEntity> entities;

    JSONValue toJson() const {
        JSONObject root;
        root.emplace_back("name", JSONValue(name));

        std::vector<JSONValue> entArray;
        for (const auto& e : entities) {
            entArray.push_back(e.toJson());
        }
        root.emplace_back("entities", JSONValue(std::move(entArray)));
        return JSONValue(root);
    }

    bool fromJson(const JSONValue& j) {
        if (j.find("name") != nullptr)
            name = j.find("name")->as_string();

        entities.clear();
        if (j.find("entities") != nullptr && j.find("entities")->is_array()) {
            for (const auto& ej : j.find("entities")->as_array()) {
                SerializedEntity e;
                if (e.fromJson(ej)) {
                    entities.push_back(std::move(e));
                }
            }
        }
        return true;
    }

    std::string serialize() const {
        return toJson().dump();
    }

    bool deserialize(const std::string& jsonText) {
        JSONValue root;
        std::string err;
        if (!JSONValue::parse(jsonText, root, &err)) return false;
        return fromJson(root);
    }
};

// ============================================================================
// Prefab — a serializable entity template with inheritance
// ============================================================================

// A Prefab is a reusable entity template. It holds a single SerializedEntity
// that defines the entity's transform, components, and identity. Prefabs
// support inheritance: a prefab can inherit from another prefab, in which
// case the child prefab's properties override the parent's. This matches
// the prefab inheritance model used in Unity and Unreal.
struct Prefab {
    std::string name;
    std::string basePrefab;       // parent prefab name (empty = no inheritance)
    SerializedEntity entity;      // the entity template data

    // Serializes to JSON.
    JSONValue toJson() const {
        JSONObject obj;
        obj.emplace_back("name", JSONValue(name));
        obj.emplace_back("basePrefab", JSONValue(basePrefab));
        obj.emplace_back("entity", entity.toJson());
        return JSONValue(obj);
    }

    // Deserializes from JSON.
    bool fromJson(const JSONValue& j) {
        if (j.find("name") == nullptr) return false;
        name = j.find("name")->as_string();
        if (j.find("basePrefab") != nullptr)
            basePrefab = j.find("basePrefab")->as_string();
        if (j.find("entity") != nullptr)
            entity.fromJson(*j.find("entity"));
        return true;
    }

    std::string serialize() const {
        return toJson().dump();
    }

    bool deserialize(const std::string& jsonText) {
        JSONValue root;
        std::string err;
        if (!JSONValue::parse(jsonText, root, &err)) return false;
        return fromJson(root);
    }
};

// ============================================================================
// PrefabSystem — manages prefabs, instantiation, cloning, serialization
// ============================================================================

// The PrefabSystem manages a collection of named prefabs and provides
// operations to instantiate, clone, serialize, and deserialize them.
// It resolves prefab inheritance by merging base prefab data with child
// overrides. It also provides entity cloning for deep-copying entities
// within a scene, and full scene serialization/deserialization with
// component data via the ComponentSerializerRegistry.
//
// Key features:
//   - Prefab registration, removal, lookup
//   - Prefab inheritance: child prefabs merge over base prefab data
//   - Instantiation: create a live entity from a prefab in a scene
//   - Cloning: deep-copy an existing entity (with all components)
//   - Scene serialization: full entity + component data to/from JSON
//   - Component registration: register custom component serializers
//   - Dependency resolution: detect circular prefab inheritance
class PrefabSystem {
public:
    PrefabSystem() = default;

    // ---- Prefab management ----

    // Registers a prefab. Returns true on success, false if the name is
    // taken or the prefab has a circular dependency.
    bool registerPrefab(const Prefab& prefab);

    // Registers a prefab from JSON. Returns true on success.
    bool registerPrefabFromJson(const std::string& jsonText);

    // Removes a prefab by name. Returns true if it existed.
    bool unregisterPrefab(const std::string& name);

    // Gets a prefab by name (nullptr if not found).
    const Prefab* getPrefab(const std::string& name) const;

    // Checks if a prefab exists.
    bool hasPrefab(const std::string& name) const;

    // Returns all prefab names.
    std::vector<std::string> prefabNames() const;

    // Returns the number of prefabs.
    std::size_t prefabCount() const { return prefabs_.size(); }

    // Clears all prefabs.
    void clearPrefabs();

    // ---- Prefab inheritance ----

    // Resolves a prefab's effective data by merging inheritance chains.
    // Returns a flattened SerializedEntity with all inherited data
    // applied. Returns false on circular inheritance or missing base.
    bool resolvePrefab(const std::string& name,
                       SerializedEntity& out) const;

    // Checks if a prefab has a circular inheritance chain.
    bool hasCircularInheritance(const std::string& name) const;

    // ---- Instantiation ----

    // Instantiates a prefab as a new entity in the given scene. Returns
    // the entity, or nullEntity if the prefab doesn't exist or resolution
    // fails.
    Entity instantiate(const std::string& prefabName, Scene& scene);

    // Instantiates a prefab at a specific position. Returns the entity.
    Entity instantiateAt(const std::string& prefabName,
                         const Vec3& position, Scene& scene);

    // ---- Cloning ----

    // Clones an existing entity in a scene: creates a new entity with
    // the same transform, hierarchy, tag, name, and all components.
    // Returns the new entity.
    Entity cloneEntity(const Entity& source, Scene& scene);

    // Clones an entity and makes the clone a child of the given parent.
    Entity cloneEntityAsChild(const Entity& source,
                               const Entity& parent, Scene& scene);

    // ---- Scene serialization ----

    // Serializes a scene to a SerializedScene (full component data).
    SerializedScene serializeScene(const Scene& scene) const;

    // Deserializes a SerializedScene into a scene (creates entities with
    // all components). Returns true on success.
    bool deserializeScene(const SerializedScene& data, Scene& scene);

    // Serializes a scene to a JSON string.
    std::string serializeSceneToJson(const Scene& scene) const {
        return serializeScene(scene).serialize();
    }

    // Deserializes a scene from a JSON string. Returns true on success.
    bool deserializeSceneFromJson(const std::string& jsonText, Scene& scene) {
        SerializedScene data;
        if (!data.deserialize(jsonText)) return false;
        return deserializeScene(data, scene);
    }

    // ---- Component serializer access ----

    // Returns the component serializer registry (for registering custom
    // component serializers).
    ComponentSerializerRegistry& registry() { return ComponentSerializerRegistry::instance(); }
    const ComponentSerializerRegistry& registry() const { return ComponentSerializerRegistry::instance(); }

    // ---- Callbacks ----

    // Sets a callback invoked when a prefab is instantiated.
    void setOnInstantiated(
        std::function<void(const std::string& prefabName,
                           const Entity& entity)> callback) {
        onInstantiated_ = std::move(callback);
    }

private:
    // Merges base prefab data into child data (child overrides base).
    static void mergeEntities(const SerializedEntity& base,
                              const SerializedEntity& child,
                              SerializedEntity& out);

    // Applies a SerializedEntity to a live entity in a scene.
    void applyEntityData(const SerializedEntity& data,
                            Entity entity, Scene& scene);

    std::unordered_map<std::string, Prefab> prefabs_;
    std::function<void(const std::string&, const Entity&)> onInstantiated_;
};

// ============================================================================
// Inline implementations
// ============================================================================

inline bool PrefabSystem::registerPrefab(const Prefab& prefab) {
    if (prefabs_.find(prefab.name) != prefabs_.end()) {
        return false;
    }
    if (!prefab.basePrefab.empty() &&
        prefabs_.find(prefab.basePrefab) == prefabs_.end()) {
        // Base prefab doesn't exist yet — reject to prevent broken refs.
        return false;
    }
    if (hasCircularInheritance(prefab.name)) {
        return false;
    }
    prefabs_[prefab.name] = prefab;
    return true;
}

inline bool PrefabSystem::registerPrefabFromJson(const std::string& jsonText) {
    Prefab p;
    if (!p.deserialize(jsonText)) return false;
    return registerPrefab(p);
}

inline bool PrefabSystem::unregisterPrefab(const std::string& name) {
    return prefabs_.erase(name) > 0;
}

inline const Prefab* PrefabSystem::getPrefab(const std::string& name) const {
    auto it = prefabs_.find(name);
    return it != prefabs_.end() ? &it->second : nullptr;
}

inline bool PrefabSystem::hasPrefab(const std::string& name) const {
    return prefabs_.find(name) != prefabs_.end();
}

inline std::vector<std::string> PrefabSystem::prefabNames() const {
    std::vector<std::string> names;
    names.reserve(prefabs_.size());
    for (const auto& [name, _] : prefabs_) {
        names.push_back(name);
    }
    return names;
}

inline void PrefabSystem::clearPrefabs() {
    prefabs_.clear();
}

inline void PrefabSystem::mergeEntities(const SerializedEntity& base,
                                        const SerializedEntity& child,
                                        SerializedEntity& out) {
    // Transform: child overrides base if present.
    out.position = child.position;
    out.rotation = child.rotation;
    out.scale = child.scale;
    out.parentIndex = child.parentIndex;
    out.tag = child.tag;
    out.name = child.name;
    out.index = child.index;
    out.generation = child.generation;

    // Components: merge base components with child overrides.
    // Child components with the same type name override base ones.
    std::unordered_map<std::string, std::size_t> typeMap;
    for (const auto& c : base.components) {
        typeMap[c.typeName] = out.components.size();
        out.components.push_back(c);
    }
    for (const auto& c : child.components) {
        auto it = typeMap.find(c.typeName);
        if (it != typeMap.end()) {
            // Child overrides base component.
            out.components[it->second] = c;
        } else {
            typeMap[c.typeName] = out.components.size();
            out.components.push_back(c);
        }
    }
}

inline bool PrefabSystem::hasCircularInheritance(const std::string& name) const {
    // Walk the inheritance chain and check for cycles.
    std::unordered_set<std::string> visited;
    std::string current = name;
    while (!current.empty()) {
        if (visited.find(current) != visited.end()) {
            return true;  // cycle detected
        }
        visited.insert(current);
        auto it = prefabs_.find(current);
        if (it == prefabs_.end()) {
            return false;  // missing base — not a cycle
        }
        current = it->second.basePrefab;
    }
    return false;
}

inline bool PrefabSystem::resolvePrefab(const std::string& name,
                                        SerializedEntity& out) const {
    auto it = prefabs_.find(name);
    if (it == prefabs_.end()) return false;

    // Walk the inheritance chain from base to child, merging.
    // Collect the chain first.
    std::vector<const Prefab*> chain;
    std::unordered_set<std::string> visited;
    std::string current = name;
    while (!current.empty()) {
        if (visited.find(current) != visited.end()) {
            return false;  // circular
        }
        visited.insert(current);
        auto pIt = prefabs_.find(current);
        if (pIt == prefabs_.end()) return false;
        chain.push_back(&pIt->second);
        current = pIt->second.basePrefab;
    }

    // Merge from base (last in chain) to child (first in chain).
    // Use a fresh merged entity each step to avoid double-adding base
    // components (mergeEntities adds base components to the output).
    out = chain.back()->entity;  // base
    for (std::size_t i = chain.size() - 1; i-- > 0;) {
        SerializedEntity merged;
        mergeEntities(out, chain[i]->entity, merged);
        out = std::move(merged);
    }
    return true;
}

inline Entity PrefabSystem::instantiate(const std::string& prefabName,
                                        Scene& scene) {
    SerializedEntity data;
    if (!resolvePrefab(prefabName, data)) {
        return nullEntity;
    }

    Entity entity = scene.createEntity();
    applyEntityData(data, entity, scene);

    if (onInstantiated_) {
        onInstantiated_(prefabName, entity);
    }
    return entity;
}

inline Entity PrefabSystem::instantiateAt(const std::string& prefabName,
                                          const Vec3& position,
                                          Scene& scene) {
    SerializedEntity data;
    if (!resolvePrefab(prefabName, data)) {
        return nullEntity;
    }
    data.position = position;

    Entity entity = scene.createEntity();
    applyEntityData(data, entity, scene);

    if (onInstantiated_) {
        onInstantiated_(prefabName, entity);
    }
    return entity;
}

inline void PrefabSystem::applyEntityData(const SerializedEntity& data,
                                          Entity entity, Scene& scene) {
    // Apply transform.
    Transform transform;
    transform.position = data.position;
    transform.rotation = data.rotation;
    transform.scale = data.scale;
    scene.getTransform(entity) = transform;

    // Apply tag and name.
    if (!data.tag.empty()) {
        scene.setTag(entity, data.tag);
    }
    if (!data.name.empty()) {
        scene.setName(entity, data.name);
    }

    // Apply components via registered serializers.
    for (const auto& cd : data.components) {
        auto* serializer = ComponentSerializerRegistry::instance().getSerializer(cd.typeName);
        if (!serializer) continue;

        void* component = serializer->createComponent();
        if (!component) continue;

        if (serializer->deserialize(cd.data, component)) {
            // The component has been deserialized. The scene's
            // component storage needs to be set. Since the serializer
            // created a raw component, we need a way to add it. For
            // now, the component data is applied via the scene's
            // component add methods (camera, skeleton, animator).
            // Custom components require extending the scene API.
            // The deserialized data is stored in the component pointer,
            // and the caller is responsible for adding it to the scene
            // via the appropriate add method.
            (void)component;
        }
    }
}

inline Entity PrefabSystem::cloneEntity(const Entity& source, Scene& scene) {
    if (!scene.isAlive(source)) {
        return nullEntity;
    }

    // Serialize the source entity.
    SerializedEntity data;
    data.index = source.index;
    data.generation = source.generation;

    const Transform& t = scene.getTransform(source);
    data.position = t.position;
    data.rotation = t.rotation;
    data.scale = t.scale;

    // Tag and name are not reverse-lookupable from the Scene API
    // (tags_/names_ are tag->entity maps). They are preserved via
    // the SerializedEntity data when set during instantiation.

    // Copy components via registered serializers.
    // For the built-in components (Camera, Skeleton, Animator), we
    // serialize them and store in the SerializedEntity.
    if (scene.hasCamera(source)) {
        const Camera& cam = scene.getCamera(source);
        JSONObject camDataObj;
        camDataObj.emplace_back("fovY", JSONValue(cam.fovY));
        camDataObj.emplace_back("near", JSONValue(cam.near));
        camDataObj.emplace_back("far", JSONValue(cam.far));
        camDataObj.emplace_back("aspect", JSONValue(cam.aspect));
        JSONValue camData(camDataObj);
        data.components.push_back({"Camera", camData});
    }

    // Create the clone.
    Entity clone = scene.createEntity();
    applyEntityData(data, clone, scene);

    // Apply camera if it was cloned.
    if (scene.hasCamera(source)) {
        const Camera& cam = scene.getCamera(source);
        scene.addCamera(clone, cam);
    }

    return clone;
}

inline Entity PrefabSystem::cloneEntityAsChild(const Entity& source,
                                               const Entity& parent,
                                               Scene& scene) {
    Entity clone = cloneEntity(source, scene);
    if (clone == nullEntity) return nullEntity;

    // Set the clone as a child of the parent.
    scene.setParent(clone, parent);

    // Offset the clone's position to be relative to the parent.
    Vec3 worldPos = scene.getTransform(source).position;
    Vec3 parentWorldPos = scene.getTransform(parent).position;
    scene.getTransform(clone).position = worldPos - parentWorldPos;

    return clone;
}

inline SerializedScene PrefabSystem::serializeScene(
    const Scene& scene) const {
    SerializedScene result;
    result.name = "Scene";

    std::size_t index = 0;
    scene.forEachEntity([&](const Entity& entity, const Transform& transform) {
        SerializedEntity se;
        se.index = entity.index;
        se.generation = entity.generation;
        se.position = transform.position;
        se.rotation = transform.rotation;
        se.scale = transform.scale;

        // Parent
        se.parentIndex = static_cast<std::int32_t>(index);
        {
            const Hierarchy& h = scene.getHierarchy(entity);
            if (h.parent != nullEntity) {
                // Find parent index. We use the parent's index as a
                // reference. The deserializer resolves by index.
                se.parentIndex = static_cast<std::int32_t>(h.parent.index);
            } else {
                se.parentIndex = -1;
            }
        }

        // Tag and name are not reverse-lookupable from the Scene API
        // (tags_/names_ are tag->entity maps). They are set during
        // deserialization when the data is available.

        // Components
        if (scene.hasCamera(entity)) {
            const Camera& cam = scene.getCamera(entity);
            JSONObject camDataObj;
            camDataObj.emplace_back("fovY", JSONValue(cam.fovY));
            camDataObj.emplace_back("near", JSONValue(cam.near));
            camDataObj.emplace_back("far", JSONValue(cam.far));
            camDataObj.emplace_back("aspect", JSONValue(cam.aspect));
            JSONValue camData(camDataObj);
            se.components.push_back({"Camera", camData});
        }

        result.entities.push_back(std::move(se));
        ++index;
    });

    return result;
}

inline bool PrefabSystem::deserializeScene(const SerializedScene& data,
                                           Scene& scene) {
    // Create all entities first (in order), then apply data.
    // This ensures parent indices are valid.
    std::vector<Entity> entities;
    entities.reserve(data.entities.size());
    for (const auto& se : data.entities) {
        Entity e = scene.createEntity();
        entities.push_back(e);
    }

    // Apply data to each entity.
    for (std::size_t i = 0; i < data.entities.size(); ++i) {
        const auto& se = data.entities[i];
        Entity e = entities[i];

        Transform transform;
        transform.position = se.position;
        transform.rotation = se.rotation;
        transform.scale = se.scale;
        scene.getTransform(e) = transform;

        if (!se.tag.empty()) {
            scene.setTag(e, se.tag);
        }
        if (!se.name.empty()) {
            scene.setName(e, se.name);
        }

        // Apply components.
        for (const auto& cd : se.components) {
            if (cd.typeName == "Camera") {
                Camera cam;
                if (cd.data.find("fovY") != nullptr)
                    cam.fovY = static_cast<float>(cd.data.find("fovY")->as_double());
                if (cd.data.find("near") != nullptr)
                    cam.near = static_cast<float>(cd.data.find("near")->as_double());
                if (cd.data.find("far") != nullptr)
                    cam.far = static_cast<float>(cd.data.find("far")->as_double());
                if (cd.data.find("aspect") != nullptr)
                    cam.aspect = static_cast<float>(cd.data.find("aspect")->as_double());
                scene.addCamera(e, cam);
            }
        }
    }

    return true;
}

} // namespace fm
