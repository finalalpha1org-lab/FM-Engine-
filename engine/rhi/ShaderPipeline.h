// ============================================================================
// FM Engine — Shader Compilation Pipeline
// ----------------------------------------------------------------------------
// The engine-side shader compilation pipeline, mirroring Godot's
// shader_preprocessor → shader_compiler → rendering_shader_container flow.
//
// Before this module, shaders were hardcoded per-backend as default
// source strings (WebGPUBackend::defaultShaderSource, etc.). There was
// no way to compile custom shaders, no preprocessor (#include / #define),
// no caching, and no unified multi-stage shader program abstraction.
//
// This module provides:
//
//   ShaderStage           — which stage a shader source belongs to
//                           (Vertex, Fragment, Compute).
//   ShaderSource          — a single shader stage: source text + stage +
//                           entry point + optional defines.
//   ShaderProgram         — a multi-stage shader (vertex + fragment, or
//                           compute), the unit the backend compiles.
//   ShaderLibrary         — a registry of named shader source fragments
//                           for #include resolution (like Godot's
//                           built-in shader includes).
//   ShaderPreprocessor    — resolves #include directives against the
//                           library and expands #define macros, producing
//                           final source text.
//   ShaderCache           — hash-keyed cache of preprocessed shader
//                           programs, so re-compiled shaders skip
//                           preprocessing (mirrors Godot's
//                           rendering_shader_container cache).
//   ShaderCompiler        — the top-level API: preprocess → cache →
//                           produce a CompiledShader ready for a backend.
//   CompiledShader        — the output: final source per stage + a
//                           content hash, which a backend turns into a
//                           GPU shader module.
//
// The pipeline is backend-agnostic: it produces source text + hash. Each
// backend (Null, OpenGL, Vulkan, WebGPU) consumes the compiled source and
// creates its GPU shader module. This keeps the shader language and
// preprocessing engine-side while the actual GPU compilation stays in the
// backend — exactly the Godot/Unreal split.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// Shader stage
// ============================================================================

enum class ShaderStage {
    Vertex = 0,
    Fragment = 1,
    Compute = 2,
};

// ============================================================================
// Shader source — one stage of a shader program
// ============================================================================

struct ShaderSource {
    ShaderStage stage = ShaderStage::Vertex;
    std::string source;          // raw source text (before preprocessing)
    std::string entryPoint;      // entry function name (default: "main")
    std::vector<std::string> defines;  // #define names (preprocessor macros)
};

// ============================================================================
// Shader program — a multi-stage shader (vertex+fragment or compute)
// ============================================================================

struct ShaderProgram {
    std::vector<ShaderSource> stages;

    ShaderProgram() = default;

    // Adds a stage and returns a reference to it for chaining.
    ShaderSource& addStage(ShaderStage stage, std::string source,
                           std::string entry = "main") {
        stages.push_back(ShaderSource{stage, std::move(source),
                                      std::move(entry), {}});
        return stages.back();
    }

    bool hasStage(ShaderStage stage) const {
        for (const auto& s : stages)
            if (s.stage == stage) return true;
        return false;
    }

    const ShaderSource* stage(ShaderStage stage) const {
        for (const auto& s : stages)
            if (s.stage == stage) return &s;
        return nullptr;
    }
};

// ============================================================================
// Shader library — named source fragments for #include resolution
// ============================================================================

// A registry of named shader source fragments, keyed by include path
// (e.g. "common/lighting.wsl"). The preprocessor resolves #include
// "path" directives by looking up the library, mirroring Godot's
// built-in shader include system.
class ShaderLibrary {
public:
    // Registers a named fragment. Overwrites any existing fragment with
    // the same name.
    void registerFragment(const std::string& name, std::string source) {
        fragments_[name] = std::move(source);
    }

    // Looks up a fragment. Returns nullptr if not found.
    const std::string* lookup(const std::string& name) const {
        auto it = fragments_.find(name);
        if (it == fragments_.end()) return nullptr;
        return &it->second;
    }

    bool has(const std::string& name) const {
        return fragments_.find(name) != fragments_.end();
    }

    std::size_t size() const { return fragments_.size(); }

private:
    std::unordered_map<std::string, std::string> fragments_;
};

// ============================================================================
// Shader preprocessor — #include resolution + #define expansion
// ============================================================================

// Preprocesses shader source: resolves #include "path" directives against
// the library and applies #define macros from the shader source + the
// program's defines. Returns the final source text with includes resolved
// and macros expanded.
//
//   #include "common/lighting.wsl"   →   contents of that fragment
//   #define MAX_BONES 64             →   subsequent occurrences replaced
//
// Unknown includes are left as-is (with a comment) so a missing fragment
// doesn't break compilation of the rest of the shader.
class ShaderPreprocessor {
public:
    explicit ShaderPreprocessor(ShaderLibrary library)
        : library_(std::move(library)) {}

    // Preprocesses a single shader source. `defines` from the source's
    // own #define lines are collected and applied.
    std::string preprocess(const ShaderSource& source) {
        // First pass: collect #define macros from the source itself.
        std::unordered_map<std::string, std::string> macros =
            collectDefines(source.source);
        // Also apply the program-level defines (define = "1").
        for (const auto& d : source.defines) {
            macros[d] = "1";
        }

        // Second pass: resolve #include directives, expanding macros
        // as we emit the final text.
        return resolveIncludes(source.source, macros, 0);
    }

    // Preprocesses all stages of a program.
    std::vector<std::string> preprocessProgram(const ShaderProgram& program) {
        std::vector<std::string> result;
        result.reserve(program.stages.size());
        for (const auto& s : program.stages)
            result.push_back(preprocess(s));
        return result;
    }

private:
    // Collects #define NAME value lines from source text.
    std::unordered_map<std::string, std::string> collectDefines(
        const std::string& source) const {
        std::unordered_map<std::string, std::string> macros;
        std::size_t pos = 0;
        while (pos < source.size()) {
            std::size_t nl = source.find('\n', pos);
            if (nl == std::string::npos) nl = source.size();
            std::string line = source.substr(pos, nl - pos);
            // Trim leading whitespace.
            std::size_t start = line.find_first_not_of(" \t");
            if (start != std::string::npos &&
                line.compare(start, 7, "#define") == 0) {
                std::size_t nameStart = start + 7;
                while (nameStart < line.size() &&
                       (line[nameStart] == ' ' || line[nameStart] == '\t'))
                    ++nameStart;
                std::size_t nameEnd = nameStart;
                while (nameEnd < line.size() &&
                       line[nameEnd] != ' ' && line[nameEnd] != '\t')
                    ++nameEnd;
                std::string name = line.substr(nameStart, nameEnd - nameStart);
                std::size_t valStart = nameEnd;
                while (valStart < line.size() &&
                       (line[valStart] == ' ' || line[valStart] == '\t'))
                    ++valStart;
                std::string value = line.substr(valStart);
                if (!name.empty())
                    macros[name] = value;
            }
            pos = nl + 1;
        }
        return macros;
    }

    // Resolves #include "path" directives and strips #define lines
    // recursively, expanding macros in the remaining text.
    std::string resolveIncludes(const std::string& source,
                                const std::unordered_map<std::string, std::string>& macros,
                                int depth) {
        if (depth > 16)  // guard against include cycles
            return source;

        std::string result;
        std::size_t pos = 0;
        while (pos < source.size()) {
            // Find the next directive: #include or #define.
            std::size_t inc = source.find("#include", pos);
            std::size_t def = source.find("#define", pos);
            std::size_t directive = std::string::npos;
            bool isInclude = false;
            if (inc != std::string::npos && def != std::string::npos) {
                directive = std::min(inc, def);
                isInclude = (inc <= def);
            } else if (inc != std::string::npos) {
                directive = inc;
                isInclude = true;
            } else if (def != std::string::npos) {
                directive = def;
                isInclude = false;
            }

            if (directive == std::string::npos) {
                result += expandMacros(source.substr(pos), macros);
                break;
            }

            // Emit text before the directive (macro-expanded).
            result += expandMacros(source.substr(pos, directive - pos), macros);

            // Find the end of the directive line.
            std::size_t nl = source.find('\n', directive);
            if (nl == std::string::npos) nl = source.size();
            std::string line = source.substr(directive, nl - directive);

            if (isInclude) {
                // Extract the include path: "path" or <path>.
                std::string path;
                std::size_t q1 = line.find('"');
                if (q1 != std::string::npos) {
                    std::size_t q2 = line.find('"', q1 + 1);
                    if (q2 != std::string::npos)
                        path = line.substr(q1 + 1, q2 - q1 - 1);
                }
                if (path.empty()) {
                    result += line;
                    result += "\n";
                    pos = nl + 1;
                    continue;
                }

                const std::string* fragment = library_.lookup(path);
                if (fragment) {
                    result += resolveIncludes(*fragment, macros, depth + 1);
                } else {
                    result += "// [unresolved include: " + path + "]\n";
                }
            }
            // #define lines are consumed (collected in first pass) and
            // not emitted into the final source.
            pos = nl + 1;
        }
        return result;
    }

    // Expands #define macros in text. Replaces whole-word occurrences of
    // defined macro names with their values.
    std::string expandMacros(const std::string& text,
                             const std::unordered_map<std::string, std::string>& macros) const {
        if (macros.empty()) return text;
        std::string result;
        std::size_t pos = 0;
        while (pos < text.size()) {
            bool matched = false;
            for (const auto& [name, value] : macros) {
                if (name.empty()) continue;
                if (text.compare(pos, name.size(), name) == 0) {
                    bool wordBoundaryBefore =
                        pos == 0 || !isIdentChar(text[pos - 1]);
                    std::size_t after = pos + name.size();
                    bool wordBoundaryAfter =
                        after >= text.size() || !isIdentChar(text[after]);
                    if (wordBoundaryBefore && wordBoundaryAfter) {
                        result += value;
                        pos = after;
                        matched = true;
                        break;
                    }
                }
            }
            if (!matched) {
                result += text[pos];
                ++pos;
            }
        }
        return result;
    }

    static bool isIdentChar(char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_';
    }

    ShaderLibrary library_;
};

// ============================================================================
// Shader cache — hash-keyed cache of preprocessed programs
// ============================================================================

// Caches preprocessed shader programs by a content hash, mirroring
// Godot's rendering_shader_container (binary cache so re-used shaders
// skip recompilation).
class ShaderCache {
public:
    // Computes a content hash from a shader program (stages + sources).
    // Uses a simple FNV-1a hash over the concatenated stage sources.
    static std::uint64_t hashProgram(const ShaderProgram& program) {
        std::uint64_t hash = 1469598103934665603ULL;  // FNV-1a offset
        for (const auto& stage : program.stages) {
            hash = fnv1a(hash, stage.stage);
            hash = fnv1a(hash, stage.entryPoint);
            for (const auto& d : stage.defines)
                hash = fnv1a(hash, d);
            hash = fnv1a(hash, stage.source);
        }
        return hash;
    }

    // Looks up a cached program by hash. Returns nullptr if not cached.
    const std::vector<std::string>* lookup(std::uint64_t hash) const {
        auto it = cache_.find(hash);
        if (it == cache_.end()) return nullptr;
        return &it->second;
    }

    // Stores a preprocessed program in the cache.
    void store(std::uint64_t hash, std::vector<std::string> preprocessed) {
        cache_[hash] = std::move(preprocessed);
    }

    std::size_t size() const { return cache_.size(); }
    void clear() { cache_.clear(); }

private:
    static std::uint64_t fnv1a(std::uint64_t hash, char c) {
        hash ^= static_cast<std::uint64_t>(static_cast<unsigned char>(c));
        hash *= 1099511628211ULL;
        return hash;
    }
    static std::uint64_t fnv1a(std::uint64_t hash, ShaderStage stage) {
        for (int i = 0; i < 4; ++i)
            hash = fnv1a(hash, static_cast<char>((static_cast<int>(stage) >> (i * 8)) & 0xFF));
        return hash;
    }
    static std::uint64_t fnv1a(std::uint64_t hash, const std::string& s) {
        for (char c : s) hash = fnv1a(hash, c);
        return hash;
    }

    std::unordered_map<std::uint64_t, std::vector<std::string>> cache_;
};

// ============================================================================
// Compiled shader — output of the compiler
// ============================================================================

// The result of compiling a shader program: the preprocessed source
// text for each stage + the content hash. A backend consumes this to
// create its GPU shader module.
struct CompiledShader {
    std::uint64_t hash = 0;
    std::vector<std::string> sources;   // preprocessed, one per stage
    bool fromCache = false;             // true if served from the cache

    bool isValid() const { return !sources.empty(); }
};

// ============================================================================
// Shader compiler — the top-level pipeline API
// ============================================================================

// The shader compilation pipeline: preprocess → cache → compile.
// Mirrors Godot's ShaderCompiler + RenderingShaderContainer.
class ShaderCompiler {
public:
    ShaderCompiler() = default;

    // Sets the shader library used for #include resolution.
    void setLibrary(ShaderLibrary library) {
        library_ = std::move(library);
        preprocessor_ = ShaderPreprocessor(library_);
    }

    // Sets the cache (optional — if not set, compilation always
    // preprocesses; caching is opt-in).
    void setCache(ShaderCache* cache) { cache_ = cache; }

    // Compiles a shader program: preprocesses each stage, checks the
    // cache, and returns a CompiledShader. If the program is already
    // cached, preprocessing is skipped and fromCache is set.
    CompiledShader compile(const ShaderProgram& program) {
        CompiledShader result;
        result.hash = ShaderCache::hashProgram(program);

        if (cache_) {
            if (const auto* cached = cache_->lookup(result.hash)) {
                result.sources = *cached;
                result.fromCache = true;
                return result;
            }
        }

        result.sources = preprocessor_.preprocessProgram(program);
        result.fromCache = false;

        if (cache_)
            cache_->store(result.hash, result.sources);

        return result;
    }

    // Compiles and returns just the source for a single stage (convenience).
    std::string compileStage(const ShaderSource& source) {
        ShaderProgram program;
        program.stages.push_back(source);
        return compile(program).sources.front();
    }

private:
    ShaderLibrary library_;
    ShaderPreprocessor preprocessor_{ShaderLibrary{}};
    ShaderCache* cache_ = nullptr;
};

} // namespace fm
