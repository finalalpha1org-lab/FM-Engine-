// ============================================================================
// FM Engine — Material: Material Instance System (Step 31ii)
// ----------------------------------------------------------------------------
// Runtime material instances with parameter overrides, parameter
// collections, and dynamic updates. Composes the existing Material
// struct (rhi/Material.h) with a runtime override system.
//
//   A Material Instance is a runtime copy of a base material that
//   allows overriding individual parameters (scalar, vector, texture)
//   without recompiling shaders. This is the Unreal Engine pattern:
//   a Material Instance inherits all parameters from its base material
//   and selectively overrides them.
//
//   Provides:
//     - MaterialParameter    — a named parameter (type, value, bounds)
//     - ParameterCollection  — shared parameter groups
//     - MaterialInstance     — runtime instance with parameter overrides
//     - MaterialInstanceDynamic — per-frame updateable instance
//     - MaterialInstanceManager — manages instances and collections
//
// Inspired by open-source patterns: Unreal Material Instances,
// Unity MaterialPropertyBlock, Godot ShaderParams (MIT/similar).
//
// License: MIT (ported from Unreal / Unity / Godot patterns) / FM Engine.
// ============================================================================
#pragma once

#include <core/Math.h>
#include <rhi/Material.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// Material Parameter
// ============================================================================

// The type of a material parameter.
enum class MaterialParamType {
    Scalar,    // float
    Vector2,   // Vec2
    Vector3,   // Vec3
    Vector4,   // Vec4
    Texture,   // texture reference (by name/ID)
    Mask,      // mask/boolean (int)
};

// Returns a human-readable string for the parameter type.
inline const char* materialParamTypeName(MaterialParamType t) {
    switch (t) {
        case MaterialParamType::Scalar:  return "Scalar";
        case MaterialParamType::Vector2: return "Vector2";
        case MaterialParamType::Vector3: return "Vector3";
        case MaterialParamType::Vector4: return "Vector4";
        case MaterialParamType::Texture: return "Texture";
        case MaterialParamType::Mask:    return "Mask";
    }
    return "Unknown";
}

// A material parameter: a named, typed value with optional bounds.
struct MaterialParameter {
    std::string name;              // unique parameter name
    MaterialParamType type = MaterialParamType::Scalar;

    // Scalar/vector values.
    float floatValue = 0.0f;
    Vec2 vec2Value{0.0f, 0.0f};
    Vec3 vec3Value{0.0f, 0.0f, 0.0f};
    Vec4 vec4Value{0.0f, 0.0f, 0.0f, 1.0f};

    // Texture parameter: texture name or ID.
    std::string textureName;

    // Mask parameter: integer value.
    int intValue = 0;

    // Parameter bounds (for UI clamping).
    bool hasMin = false;
    bool hasMax = false;
    float minValue = 0.0f;
    float maxValue = 1.0f;

    // Whether this parameter is toggleable (can be enabled/disabled).
    bool isToggled = true;

    MaterialParameter() = default;
    MaterialParameter(std::string n, MaterialParamType t)
        : name(std::move(n)), type(t) {}

    // Returns the parameter value as a string (for serialization/debug).
    std::string valueToString() const {
        std::ostringstream os;
        switch (type) {
            case MaterialParamType::Scalar:
                os << floatValue; break;
            case MaterialParamType::Vector2:
                os << "(" << vec2Value.x << ", " << vec2Value.y << ")";
                break;
            case MaterialParamType::Vector3:
                os << "(" << vec3Value.x << ", " << vec3Value.y
                   << ", " << vec3Value.z << ")";
                break;
            case MaterialParamType::Vector4:
                os << "(" << vec4Value.x << ", " << vec4Value.y
                   << ", " << vec4Value.z << ", " << vec4Value.w << ")";
                break;
            case MaterialParamType::Texture:
                os << textureName; break;
            case MaterialParamType::Mask:
                os << intValue; break;
        }
        return os.str();
    }

    // Sets bounds for scalar parameters.
    void setBounds(float min, float max) {
        hasMin = true;
        hasMax = true;
        minValue = min;
        maxValue = max;
    }
};

// ============================================================================
// Parameter Collection
// ============================================================================

// A parameter collection: a named group of material parameters that
// can be shared across multiple material instances. Useful for
// global parameters (time, sun direction, fog color) that many
// instances reference.
struct ParameterCollection {
    std::string name;
    std::unordered_map<std::string, MaterialParameter> parameters;

    ParameterCollection() = default;
    explicit ParameterCollection(std::string n) : name(std::move(n)) {}

    // Adds a parameter to the collection.
    void addParameter(const MaterialParameter& param) {
        parameters[param.name] = param;
    }

    // Gets a parameter by name, or nullptr if not found.
    const MaterialParameter* getParameter(const std::string& name) const {
        auto it = parameters.find(name);
        return it != parameters.end() ? &it->second : nullptr;
    }

    // Sets a parameter value by name. Returns true if found.
    bool setParameter(const std::string& name, float value) {
        auto it = parameters.find(name);
        if (it == parameters.end()) return false;
        it->second.floatValue = value;
        return true;
    }

    // Returns the number of parameters.
    std::size_t size() const { return parameters.size(); }
};

// ============================================================================
// Material Instance
// ============================================================================

// A material instance: a runtime copy of a base material with
// parameter overrides. Instances inherit all parameters from the
// base material and selectively override specific ones.
class MaterialInstance {
public:
    MaterialInstance() = default;
    explicit MaterialInstance(std::string name) : name_(std::move(name)) {}

    virtual ~MaterialInstance() = default;

    // Returns the instance name.
    const std::string& name() const { return name_; }

    // Sets the instance name.
    void setName(const std::string& name) { name_ = name; }

    // Sets the base material (from which parameters are inherited).
    void setBaseMaterial(const Material& material) { base_ = material; }

    // Returns the base material.
    const Material& baseMaterial() const { return base_; }

    // Adds a parameter override. The override value is applied on
    // top of the base material's value.
    void setOverride(const std::string& paramName,
                     const MaterialParameter& param);

    // Sets a scalar override.
    void setScalarOverride(const std::string& paramName, float value);

    // Sets a vector3 override.
    void setVector3Override(const std::string& paramName, const Vec3& value);

    // Sets a vector4 override.
    void setVector4Override(const std::string& paramName, const Vec4& value);

    // Sets a texture override.
    void setTextureOverride(const std::string& paramName,
                            const std::string& textureName);

    // Removes a parameter override. Returns true if removed.
    bool removeOverride(const std::string& paramName);

    // Returns a parameter override by name, or nullptr if not overridden.
    const MaterialParameter* getOverride(const std::string& paramName) const;

    // Returns true if a parameter is overridden.
    bool hasOverride(const std::string& paramName) const;

    // Returns all override names (sorted).
    std::vector<std::string> overrideNames() const;

    // Returns the number of overrides.
    std::size_t overrideCount() const;

    // Gets the effective parameter value: the override value if
    // present, otherwise the base material's value.
    // Returns true if the parameter has an effective value.
    bool getEffectiveParameter(const std::string& paramName,
                               MaterialParameter& out) const;

    // Computes the effective PBR material by applying all overrides
    // to the base material. Returns the final material.
    Material getEffectiveMaterial() const;

    // Binds a parameter collection. Parameters from the collection
    // override the instance's overrides (highest priority).
    void bindParameterCollection(const ParameterCollection& collection,
                                 const std::string& collectionName);

    // Unbinds a parameter collection.
    bool unbindParameterCollection(const std::string& collectionName);

    // Gets a bound collection by name, or nullptr if not found.
    const ParameterCollection* getBoundCollection(
        const std::string& collectionName) const;

    // Returns the number of bound collections.
    std::size_t collectionCount() const;

    // Clears all overrides and unbinds all collections.
    void clear();

    // Marks the instance as needing GPU update.
    // Virtual — overridden by MaterialInstanceDynamic.
    virtual void markDirty() {}
    virtual void clearDirty() {}

private:
    std::string name_;
    Material base_;

    std::unordered_map<std::string, MaterialParameter> overrides_;
    std::unordered_map<std::string, const ParameterCollection*> collections_;

    // Resolves a parameter from base material, overrides, or collections.
    // Returns true if found.
    bool resolveParameter(const std::string& paramName,
                          MaterialParameter& out) const;
};

// ============================================================================
// Material Instance Dynamic
// ============================================================================

// A dynamic material instance: a MaterialInstance that can be updated
// per-frame with new parameter values. Useful for materials that
// change over time (water, particles, dynamic lighting).
class MaterialInstanceDynamic : public MaterialInstance {
public:
    MaterialInstanceDynamic() = default;
    explicit MaterialInstanceDynamic(std::string name)
        : MaterialInstance(std::move(name)) {}

    // Updates a scalar parameter for this frame.
    void setScalar(const std::string& paramName, float value);

    // Updates a vector3 parameter for this frame.
    void setVector3(const std::string& paramName, const Vec3& value);

    // Updates a vector4 parameter for this frame.
    void setVector4(const std::string& paramName, const Vec4& value);

    // Sets the update flag (whether the instance needs to be
    // re-uploaded to the GPU this frame).
    void setDirty(bool dirty) { dirty_ = dirty; }

    // Returns the dirty flag.
    bool isDirty() const { return dirty_; }

    // Marks the instance as needing update.
    void markDirty() override { dirty_ = true; }

    // Clears the dirty flag (after GPU upload).
    void clearDirty() override { dirty_ = false; }

private:
    bool dirty_ = false;
};

// ============================================================================
// Material Instance Manager
// ============================================================================

// The MaterialInstanceManager: manages all material instances and
// parameter collections. Provides creation, lookup, and management
// of instances and collections.
//
//   - createInstance(): create a new material instance
//   - createDynamicInstance(): create a dynamic instance
//   - createCollection(): create a parameter collection
//   - getInstance()/getCollection(): lookup by name
//   - removeInstance()/removeCollection(): remove
//   - getEffectiveMaterial(): get the resolved material for an instance
//
// Thread-safe via mutex.
class MaterialInstanceManager {
public:
    static MaterialInstanceManager& instance() {
        static MaterialInstanceManager mgr;
        return mgr;
    }

    // ---- Instance management ----

    // Creates a new material instance with the given name and base
    // material. Returns a pointer to the instance (owned by the
    // manager).
    MaterialInstance* createInstance(const std::string& name,
                                     const Material& base);

    // Creates a new dynamic material instance.
    MaterialInstanceDynamic* createDynamicInstance(
        const std::string& name, const Material& base);

    // Gets an instance by name, or nullptr if not found.
    MaterialInstance* getInstance(const std::string& name);

    // Gets an instance by name (const), or nullptr if not found.
    const MaterialInstance* getInstance(const std::string& name) const;

    // Gets a dynamic instance by name, or nullptr if not found
    // (or if it's not a dynamic instance).
    MaterialInstanceDynamic* getDynamicInstance(const std::string& name);

    // Returns true if an instance exists.
    bool hasInstance(const std::string& name) const;

    // Returns all instance names (sorted).
    std::vector<std::string> instanceNames() const;

    // Returns the number of instances.
    std::size_t instanceCount() const;

    // Removes an instance. Returns true if removed.
    bool removeInstance(const std::string& name);

    // ---- Collection management ----

    // Creates a new parameter collection. Returns a pointer to the
    // collection (owned by the manager).
    ParameterCollection* createCollection(const std::string& name);

    // Gets a collection by name, or nullptr if not found.
    ParameterCollection* getCollection(const std::string& name);

    // Gets a collection by name (const), or nullptr if not found.
    const ParameterCollection* getCollection(const std::string& name) const;

    // Returns true if a collection exists.
    bool hasCollection(const std::string& name) const;

    // Returns all collection names (sorted).
    std::vector<std::string> collectionNames() const;

    // Returns the number of collections.
    std::size_t collectionCount() const;

    // Removes a collection. Returns true if removed.
    bool removeCollection(const std::string& name);

    // ---- Bulk operations ----

    // Applies a parameter collection to all instances that have it
    // bound. Returns the number of instances updated.
    std::size_t applyCollectionToAll(const std::string& collectionName);

    // ---- Reset ----

    // Clears all instances and collections.
    void reset();

private:
    MaterialInstanceManager() = default;
    ~MaterialInstanceManager() = default;

    MaterialInstanceManager(const MaterialInstanceManager&) = delete;
    MaterialInstanceManager& operator=(const MaterialInstanceManager&) = delete;

    mutable std::mutex mutex_;
    std::unordered_map<std::string, std::unique_ptr<MaterialInstance>> instances_;
    std::unordered_map<std::string, ParameterCollection> collections_;
};

// ============================================================================
// Inline implementations
// ============================================================================

inline void MaterialInstance::setOverride(
    const std::string& paramName, const MaterialParameter& param) {
    MaterialParameter p = param;
    p.name = paramName;
    overrides_[paramName] = p;
}

inline void MaterialInstance::setScalarOverride(
    const std::string& paramName, float value) {
    MaterialParameter p(paramName, MaterialParamType::Scalar);
    p.floatValue = value;
    overrides_[paramName] = p;
}

inline void MaterialInstance::setVector3Override(
    const std::string& paramName, const Vec3& value) {
    MaterialParameter p(paramName, MaterialParamType::Vector3);
    p.vec3Value = value;
    overrides_[paramName] = p;
}

inline void MaterialInstance::setVector4Override(
    const std::string& paramName, const Vec4& value) {
    MaterialParameter p(paramName, MaterialParamType::Vector4);
    p.vec4Value = value;
    overrides_[paramName] = p;
}

inline void MaterialInstance::setTextureOverride(
    const std::string& paramName, const std::string& textureName) {
    MaterialParameter p(paramName, MaterialParamType::Texture);
    p.textureName = textureName;
    overrides_[paramName] = p;
}

inline bool MaterialInstance::removeOverride(
    const std::string& paramName) {
    return overrides_.erase(paramName) > 0;
}

inline const MaterialParameter* MaterialInstance::getOverride(
    const std::string& paramName) const {
    auto it = overrides_.find(paramName);
    return it != overrides_.end() ? &it->second : nullptr;
}

inline bool MaterialInstance::hasOverride(
    const std::string& paramName) const {
    return overrides_.find(paramName) != overrides_.end();
}

inline std::vector<std::string> MaterialInstance::overrideNames() const {
    std::vector<std::string> names;
    names.reserve(overrides_.size());
    for (const auto& [name, _] : overrides_) {
        names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}

inline std::size_t MaterialInstance::overrideCount() const {
    return overrides_.size();
}

inline bool MaterialInstance::resolveParameter(
    const std::string& paramName, MaterialParameter& out) const {
    // 1. Check bound collections (highest priority).
    for (const auto& [_, collection] : collections_) {
        if (collection) {
            auto* param = collection->getParameter(paramName);
            if (param) {
                out = *param;
                return true;
            }
        }
    }

    // 2. Check overrides.
    auto it = overrides_.find(paramName);
    if (it != overrides_.end()) {
        out = it->second;
        return true;
    }

    // 3. Check base material (implicit parameters).
    // The base material's properties map to standard parameter names.
    if (paramName == "baseColor" || paramName == "albedo") {
        out = MaterialParameter(paramName, MaterialParamType::Vector4);
        out.vec4Value = base_.baseColor;
        return true;
    }
    if (paramName == "metallic") {
        out = MaterialParameter(paramName, MaterialParamType::Scalar);
        out.floatValue = base_.metallic;
        return true;
    }
    if (paramName == "roughness") {
        out = MaterialParameter(paramName, MaterialParamType::Scalar);
        out.floatValue = base_.roughness;
        return true;
    }
    if (paramName == "normalScale") {
        out = MaterialParameter(paramName, MaterialParamType::Scalar);
        out.floatValue = base_.normalScale;
        return true;
    }
    if (paramName == "ao") {
        out = MaterialParameter(paramName, MaterialParamType::Scalar);
        out.floatValue = base_.ao;
        return true;
    }

    return false;
}

inline bool MaterialInstance::getEffectiveParameter(
    const std::string& paramName, MaterialParameter& out) const {
    return resolveParameter(paramName, out);
}

inline Material MaterialInstance::getEffectiveMaterial() const {
    Material result = base_;

    // Apply overrides for standard parameters.
    auto applyScalar = [&](const std::string& name,
                           float& target) {
        MaterialParameter p;
        if (resolveParameter(name, p) &&
            p.type == MaterialParamType::Scalar) {
            target = p.floatValue;
        }
    };

    applyScalar("baseColor", result.baseColor.x);
    applyScalar("metallic", result.metallic);
    applyScalar("roughness", result.roughness);
    applyScalar("normalScale", result.normalScale);
    applyScalar("ao", result.ao);

    // Apply vector overrides for baseColor.
    MaterialParameter p;
    if (resolveParameter("baseColor", p)) {
        if (p.type == MaterialParamType::Vector4) {
            result.baseColor = p.vec4Value;
        }
    }

    return result;
}

inline void MaterialInstance::bindParameterCollection(
    const ParameterCollection& collection, const std::string& collectionName) {
    collections_[collectionName] = &collection;
}

inline bool MaterialInstance::unbindParameterCollection(
    const std::string& collectionName) {
    return collections_.erase(collectionName) > 0;
}

inline const ParameterCollection* MaterialInstance::getBoundCollection(
    const std::string& collectionName) const {
    auto it = collections_.find(collectionName);
    return it != collections_.end() ? it->second : nullptr;
}

inline std::size_t MaterialInstance::collectionCount() const {
    return collections_.size();
}

inline void MaterialInstance::clear() {
    overrides_.clear();
    collections_.clear();
}

// ============================================================================
// MaterialInstanceDynamic inline implementations
// ============================================================================

inline void MaterialInstanceDynamic::setScalar(
    const std::string& paramName, float value) {
    setScalarOverride(paramName, value);
    markDirty();
}

inline void MaterialInstanceDynamic::setVector3(
    const std::string& paramName, const Vec3& value) {
    setVector3Override(paramName, value);
    markDirty();
}

inline void MaterialInstanceDynamic::setVector4(
    const std::string& paramName, const Vec4& value) {
    setVector4Override(paramName, value);
    markDirty();
}

// ============================================================================
// MaterialInstanceManager inline implementations
// ============================================================================

inline MaterialInstance* MaterialInstanceManager::createInstance(
    const std::string& name, const Material& base) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(name);
    if (it != instances_.end()) {
        return it->second.get();
    }
    auto instance = std::make_unique<MaterialInstance>(name);
    instance->setBaseMaterial(base);
    instances_[name] = std::move(instance);
    return instances_[name].get();
}

inline MaterialInstanceDynamic* MaterialInstanceManager::createDynamicInstance(
    const std::string& name, const Material& base) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(name);
    if (it != instances_.end()) {
        return dynamic_cast<MaterialInstanceDynamic*>(it->second.get());
    }
    auto instance = std::make_unique<MaterialInstanceDynamic>(name);
    instance->setBaseMaterial(base);
    instances_[name] = std::move(instance);
    return static_cast<MaterialInstanceDynamic*>(instances_[name].get());
}

inline MaterialInstance* MaterialInstanceManager::getInstance(
    const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(name);
    return it != instances_.end() ? it->second.get() : nullptr;
}

inline const MaterialInstance* MaterialInstanceManager::getInstance(
    const std::string& name) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(name);
    return it != instances_.end() ? it->second.get() : nullptr;
}

inline MaterialInstanceDynamic* MaterialInstanceManager::getDynamicInstance(
    const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = instances_.find(name);
    if (it == instances_.end()) return nullptr;
    return dynamic_cast<MaterialInstanceDynamic*>(it->second.get());
}

inline bool MaterialInstanceManager::hasInstance(
    const std::string& name) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return instances_.find(name) != instances_.end();
}

inline std::vector<std::string> MaterialInstanceManager::instanceNames() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> names;
    names.reserve(instances_.size());
    for (const auto& [name, _] : instances_) {
        names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}

inline std::size_t MaterialInstanceManager::instanceCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return instances_.size();
}

inline bool MaterialInstanceManager::removeInstance(
    const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    return instances_.erase(name) > 0;
}

inline ParameterCollection* MaterialInstanceManager::createCollection(
    const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = collections_.find(name);
    if (it != collections_.end()) {
        return &it->second;
    }
    auto& coll = collections_[name];
    coll.name = name;
    return &coll;
}

inline ParameterCollection* MaterialInstanceManager::getCollection(
    const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = collections_.find(name);
    return it != collections_.end() ? &it->second : nullptr;
}

inline const ParameterCollection* MaterialInstanceManager::getCollection(
    const std::string& name) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = collections_.find(name);
    return it != collections_.end() ? &it->second : nullptr;
}

inline bool MaterialInstanceManager::hasCollection(
    const std::string& name) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return collections_.find(name) != collections_.end();
}

inline std::vector<std::string> MaterialInstanceManager::collectionNames() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> names;
    names.reserve(collections_.size());
    for (const auto& [name, _] : collections_) {
        names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}

inline std::size_t MaterialInstanceManager::collectionCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return collections_.size();
}

inline bool MaterialInstanceManager::removeCollection(
    const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (collections_.erase(name) == 0) return false;
    // Unbind from all instances.
    for (auto& [_, instance] : instances_) {
        instance->unbindParameterCollection(name);
    }
    return true;
}

inline std::size_t MaterialInstanceManager::applyCollectionToAll(
    const std::string& collectionName) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto collIt = collections_.find(collectionName);
    if (collIt == collections_.end()) return 0;

    std::size_t count = 0;
    for (auto& [_, instance] : instances_) {
        if (instance->getBoundCollection(collectionName)) {
            instance->markDirty();
            ++count;
        }
    }
    return count;
}

inline void MaterialInstanceManager::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    instances_.clear();
    collections_.clear();
}

} // namespace fm
