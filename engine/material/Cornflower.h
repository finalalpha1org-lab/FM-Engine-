// ============================================================================
// FM Engine — Cornflower Port (Step 19f)
// ----------------------------------------------------------------------------
// A header-only port inspired by Cornflower (MIT licensed), a real-time
// shader and material management system.
//
// Cornflower provides:
//   - Shader: source code, compilation state, uniform/attribute management.
//   - Material: a collection of shader + uniforms + state, abstracted
//     from the underlying GPU backend.
//   - ShaderManager: registry of named shaders, reload-on-change support.
//   - MaterialManager: registry of named materials, bind/unbind lifecycle.
//
// Designed for FM Studio editor (Step 22) where shaders and materials
// need to be edited, hot-reloaded, and managed at runtime.
//
// License: MIT (Cornflower original) / FM Engine.
// ============================================================================
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// Shader — a named GPU program with source and metadata
// ============================================================================

struct ShaderUniform {
    std::string name;
    std::uint32_t type = 0;  // 0 = float, 1 = vec2, 2 = vec3, 3 = vec4,
                             // 4 = mat3, 5 = mat4, 6 = int, 7 = sampler
    std::uint32_t location = 0;
    bool active = false;
};

struct ShaderAttribute {
    std::string name;
    std::uint32_t location = 0;
    std::uint32_t size = 3;  // number of floats per vertex (1-4)
    bool active = false;
};

struct Shader {
    std::string name;
    std::string source;
    std::string vertexSource;
    std::string fragmentSource;

    // Compilation state (backend-agnostic).
    bool compiled = false;
    std::string compileError;
    std::uint64_t lastModified = 0;

    // Uniforms.
    std::vector<ShaderUniform> uniforms;
    std::vector<ShaderAttribute> attributes;

    // Query uniforms/attributes by name.
    ShaderUniform* findUniform(const std::string& name) {
        for (auto& u : uniforms)
            if (u.name == name) return &u;
        return nullptr;
    }
    const ShaderUniform* findUniform(const std::string& name) const {
        for (const auto& u : uniforms)
            if (u.name == name) return &u;
        return nullptr;
    }
    ShaderAttribute* findAttribute(const std::string& name) {
        for (auto& a : attributes)
            if (a.name == name) return &a;
        return nullptr;
    }
    const ShaderAttribute* findAttribute(const std::string& name) const {
        for (const auto& a : attributes)
            if (a.name == name) return &a;
        return nullptr;
    }

    // Add or update a uniform declaration.
    void addUniform(const std::string& name, std::uint32_t type,
                    std::uint32_t location) {
        auto* u = findUniform(name);
        if (u) {
            u->type = type;
            u->location = location;
            u->active = true;
        } else {
            uniforms.push_back({name, type, location, true});
        }
    }

    void addAttribute(const std::string& name, std::uint32_t location,
                      std::uint32_t size) {
        auto* a = findAttribute(name);
        if (a) {
            a->location = location;
            a->size = size;
            a->active = true;
        } else {
            attributes.push_back({name, location, size, true});
        }
    }

    // Mark the shader as needing recompilation.
    void invalidate() {
        compiled = false;
        compileError.clear();
    }

    // Update source and bump modification time.
    void updateSource(const std::string& vert, const std::string& frag) {
        vertexSource = vert;
        fragmentSource = frag;
        source = vert + "\n//---\n" + frag;
        ++lastModified;
        invalidate();
    }

    bool operator==(const Shader& o) const {
        return name == o.name && source == o.source;
    }
    bool operator!=(const Shader& o) const { return !(*this == o); }
};

// ============================================================================
// Material — a shader + uniform values + blend state
// ============================================================================

struct Material {
    std::string name;
    std::string shaderName;

    // Uniform values stored as a flat map (name -> float array).
    // For simplicity, we store up to 4 floats per uniform.
    struct UniformValue {
        float values[4] = {0, 0, 0, 0};
        std::uint32_t count = 1;
    };
    std::unordered_map<std::string, UniformValue> uniforms;

    // Blend state.
    bool blendEnabled = false;
    float srcColor = 1.0f, dstColor = 0.0f;
    float srcAlpha = 1.0f, dstAlpha = 0.0f;

    // Depth state.
    bool depthTest = true;
    bool depthWrite = true;

    // Culling state.
    bool cullEnabled = true;
    int cullFace = 0;  // 0=back, 1=front, 2=off

    // Get/set uniform values.
    void setUniform(const std::string& name, float v) {
        UniformValue& uv = uniforms[name];
        uv.values[0] = v;
        uv.count = 1;
    }
    void setUniform(const std::string& name, const float* vals,
                    std::uint32_t count) {
        UniformValue& uv = uniforms[name];
        for (std::uint32_t i = 0; i < count && i < 4; ++i)
            uv.values[i] = vals[i];
        uv.count = count;
    }
    void setUniformVec3(const std::string& name, float x, float y, float z) {
        setUniform(name, new float[3] {x, y, z}, 3);
    }
    void setUniformVec4(const std::string& name, float x, float y,
                        float z, float w) {
        setUniform(name, new float[4] {x, y, z, w}, 4);
    }

    bool hasUniform(const std::string& name) const {
        return uniforms.find(name) != uniforms.end();
    }
    const UniformValue* getUniform(const std::string& name) const {
        auto it = uniforms.find(name);
        return it != uniforms.end() ? &it->second : nullptr;
    }

    // Set blend mode.
    void setBlend(bool enable, float sc, float dc, float sa, float da) {
        blendEnabled = enable;
        srcColor = sc; dstColor = dc;
        srcAlpha = sa; dstAlpha = da;
    }

    void setDepth(bool test, bool write) {
        depthTest = test;
        depthWrite = write;
    }

    void setCull(bool enable, int face) {
        cullEnabled = enable;
        cullFace = face;
    }

    bool operator==(const Material& o) const {
        return name == o.name && shaderName == o.shaderName;
    }
    bool operator!=(const Material& o) const { return !(*this == o); }
};

// ============================================================================
// ShaderManager — registry of named shaders
// ============================================================================

class ShaderManager {
public:
    // Add a shader. Returns the shader pointer (null if name exists).
    Shader* addShader(const std::string& name) {
        auto it = shaders.find(name);
        if (it != shaders.end()) return nullptr;
        Shader s;
        s.name = name;
        it = shaders.emplace(name, std::move(s)).first;
        return &it->second;
    }

    // Get a shader by name.
    Shader* getShader(const std::string& name) {
        auto it = shaders.find(name);
        return it != shaders.end() ? &it->second : nullptr;
    }
    const Shader* getShader(const std::string& name) const {
        auto it = shaders.find(name);
        return it != shaders.end() ? &it->second : nullptr;
    }

    // Remove a shader.
    bool removeShader(const std::string& name) {
        return shaders.erase(name) > 0;
    }

    // Reload a shader (mark as needing recompilation).
    bool reloadShader(const std::string& name) {
        Shader* s = getShader(name);
        if (!s) return false;
        s->invalidate();
        s->compiled = false;
        return true;
    }

    // Check if any shader needs recompilation.
    bool hasDirtyShaders() const {
        for (const auto& pair : shaders)
            if (!pair.second.compiled) return true;
        return false;
    }

    // Compile all dirty shaders. Returns the number compiled.
    // In a real backend, this would call the GPU driver. Here we
    // simulate: mark them as compiled (no actual GPU context).
    std::uint32_t compileAll() {
        std::uint32_t count = 0;
        for (auto& pair : shaders) {
            if (!pair.second.compiled) {
                pair.second.compiled = true;
                pair.second.compileError.clear();
                ++count;
            }
        }
        return count;
    }

    // Compile a specific shader.
    bool compileShader(const std::string& name) {
        Shader* s = getShader(name);
        if (!s || s->compiled) return false;
        s->compiled = true;
        s->compileError.clear();
        return true;
    }

    // Reload all shaders (invalidate + recompile).
    std::uint32_t reloadAll() {
        std::uint32_t invalidated = 0;
        for (auto& pair : shaders) {
            pair.second.invalidate();
            ++invalidated;
        }
        return compileAll();
    }

    // Iterate all shaders.
    template <typename Fn>
    void forEach(Fn&& fn) {
        for (auto& pair : shaders)
            fn(pair.first, pair.second);
    }

    std::size_t size() const { return shaders.size(); }
    bool empty() const { return shaders.empty(); }

private:
    std::unordered_map<std::string, Shader> shaders;
};

// ============================================================================
// MaterialManager — registry of named materials
// ============================================================================

class MaterialManager {
public:
    // Create a material.
    Material* createMaterial(const std::string& name,
                             const std::string& shaderName = "") {
        auto it = materials.find(name);
        if (it != materials.end()) return nullptr;
        Material m;
        m.name = name;
        m.shaderName = shaderName;
        it = materials.emplace(name, std::move(m)).first;
        return &it->second;
    }

    Material* getMaterial(const std::string& name) {
        auto it = materials.find(name);
        return it != materials.end() ? &it->second : nullptr;
    }
    const Material* getMaterial(const std::string& name) const {
        auto it = materials.find(name);
        return it != materials.end() ? &it->second : nullptr;
    }

    bool removeMaterial(const std::string& name) {
        return materials.erase(name) > 0;
    }

    // Bind a material: activates its shader and sets state.
    // In a real backend, this would call GPU state-setting functions.
    // Here we just record the currently bound material.
    bool bindMaterial(const std::string& name, ShaderManager* shaderMgr = nullptr) {
        Material* m = getMaterial(name);
        if (!m) return false;
        if (shaderMgr && !m->shaderName.empty()) {
            // Verify the shader exists.
            if (!shaderMgr->getShader(m->shaderName)) return false;
        }
        currentMaterial = name;
        return true;
    }

    void unbindMaterial() { currentMaterial.clear(); }

    const std::string& getBoundMaterial() const { return currentMaterial; }

    // Apply a material's uniforms to a shader.
    void applyUniforms(const Material& mat, Shader* shader) {
        if (!shader) return;
        for (const auto& pair : mat.uniforms) {
            ShaderUniform* u = shader->findUniform(pair.first);
            if (u) {
                u->active = true;
            }
        }
    }

    // Copy a material (duplicate with a new name).
    Material* duplicateMaterial(const std::string& srcName,
                                 const std::string& newName) {
        auto it = materials.find(srcName);
        if (it == materials.end()) return nullptr;
        if (materials.find(newName) != materials.end()) return nullptr;
        Material copy = it->second;
        copy.name = newName;
        materials.emplace(newName, std::move(copy));
        return &materials[newName];
    }

    template <typename Fn>
    void forEach(Fn&& fn) {
        for (auto& pair : materials)
            fn(pair.first, pair.second);
    }

    std::size_t size() const { return materials.size(); }
    bool empty() const { return materials.empty(); }

private:
    std::unordered_map<std::string, Material> materials;
    std::string currentMaterial;
};

} // namespace fm
