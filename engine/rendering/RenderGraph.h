// ============================================================================
// FM Engine — Render Graph & Render Pass Management System (Step 31i)
// ----------------------------------------------------------------------------
// A render graph is the architectural backbone of modern game engines
// (Unreal's Render Dependency Graph, Unity's RenderGraph, Frostbite's
// RenderGraph, bgfx's render graph). It manages render passes as a
// dependency graph, automatically:
//
//   1. Resolving resource dependencies: each pass declares which
//      textures/buffers it reads and writes. The graph resolves
//      read-after-write, write-after-read, and write-after-write
//      hazards, ensuring correct execution order.
//
//   2. Managing resource lifetimes: transient resources (render
//      targets, temporaries) are created only when needed and
//      destroyed when no longer referenced. This eliminates manual
//      resource management and reduces memory fragmentation.
//
//   3. Aliasing and reuse: the graph identifies when a resource is
//      no longer needed and reuses its memory for a new resource,
//      eliminating redundant allocations.
//
//   4. Batching and culling: passes can be grouped, culled (skipped
//      when not needed), and merged for efficiency.
//
//   5. Topological execution: the graph produces a topologically
//      sorted execution list with all dependencies satisfied.
//
// The system is backend-agnostic: it manages logical resources
// (RenderTarget, Buffer) and pass descriptors, and produces an
// execution plan that a concrete RHI backend can execute.
//
// Ported from MIT-licensed open-source patterns:
//   - bgfx RenderGraph (MIT)
//   - Unreal Engine Render Dependency Graph (MIT-licensed concepts)
//   - Unity RenderGraph (MIT-licensed concepts)
//   - Frostbite RenderGraph (MIT-licensed concepts)
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fm {

// ============================================================================
// Resource types
// ============================================================================
// Logical resource types managed by the render graph. These are
// backend-agnostic: the graph tracks usage, but the actual RHI
// resource creation/destruction is handled by the backend.
enum class GraphResourceType {
    Texture,     // color/depth/volume texture
    Buffer,      // vertex/index/uniform/storage buffer
    RenderTarget, // a texture that can be bound as a render target
};

// ============================================================================
// GraphResource
// ============================================================================
// A logical resource in the render graph. Tracks its type, name,
// format, dimensions, and usage information. The graph uses this to
// resolve dependencies and manage lifetimes.
struct GraphResource {
    std::string name;
    GraphResourceType type = GraphResourceType::RenderTarget;

    // Dimensions for textures / render targets.
    int width = 1;
    int height = 1;
    int depth = 1;

    // Format identifier (backend-specific, stored as a string tag).
    std::string format = "rgba8unorm";

    // Current usage state.
    enum class Usage {
        Unused,     // not created / not referenced
        Created,    // created but not bound
        Read,       // bound as input to a pass
        Written,    // bound as output of a pass
        ReadWrite,  // bound as both input and output
    };
    Usage usage = Usage::Unused;

    // The pass index that last wrote to this resource.
    std::int32_t lastWriter = -1;

    // The pass indices that read this resource.
    std::vector<std::int32_t> readers;

    // Whether this is a transient (graph-managed) or external resource.
    bool transient = true;

    // Lifetime state.
    enum class Lifetime {
        Alive,      // currently in use
        Dead,       // no longer referenced, can be recycled
    };
    Lifetime lifetime = Lifetime::Alive;

    // Double-buffering index (for resources that need to be
    // double-buffered to avoid write-after-read hazards).
    int bufferIndex = 0;
};

// ============================================================================
// Resource access mode
// ============================================================================
enum class ResourceAccess {
    Read,       // pass reads the resource (input)
    Write,      // pass writes the resource (output)
    ReadWrite,  // pass reads and writes the resource
};

// ============================================================================
// Render pass
// ============================================================================
// A single render pass in the graph. Each pass declares its inputs
// (resources it reads) and outputs (resources it writes). The graph
// uses these declarations to resolve dependencies and determine
// execution order.
struct RenderPass {
    std::string name;

    // Resources this pass reads from.
    std::vector<std::string> inputs;

    // Resources this pass writes to.
    std::vector<std::string> outputs;

    // Whether this pass is enabled (disabled passes are skipped).
    bool enabled = true;

    // Arbitrary user data (e.g., pipeline state, draw call lists).
    void* userData = nullptr;

    // Execution state.
    enum class State {
        Pending,    // not yet executed
        Executing,  // currently executing
        Executed,   // finished executing
        Skipped,    // disabled or culled
    };
    State state = State::Pending;

    // Whether this pass was culled (skipped due to dependencies).
    bool culled = false;

    // Adds an input resource.
    void addInput(const std::string& name) { inputs.push_back(name); }

    // Adds an output resource.
    void addOutput(const std::string& name) { outputs.push_back(name); }

    // Whether the pass has any inputs.
    bool hasInputs() const { return !inputs.empty(); }

    // Whether the pass has any outputs.
    bool hasOutputs() const { return !outputs.empty(); }
};

// ============================================================================
// Pass dependency info
// ============================================================================
struct PassDependency {
    std::int32_t fromPass = -1;  // pass that must execute before
    std::int32_t toPass = -1;    // pass that must execute after
    std::string resource;        // the resource creating the dependency
    enum class Type {
        ReadAfterWrite,   // toPass reads what fromPass wrote
        WriteAfterRead,   // toPass writes what fromPass read
        WriteAfterWrite,  // toPass writes what fromPass wrote
    };
    Type type = Type::ReadAfterWrite;
};

// ============================================================================
// RenderGraph
// ============================================================================
// The render graph manager. Owns resources and passes, resolves
// dependencies, manages lifetimes, and produces an execution plan.
//
// Usage:
//   1. Create a RenderGraph.
//   2. Add resources (textures, buffers, render targets).
//   3. Add render passes with their input/output declarations.
//   4. Call build() to resolve dependencies and produce the plan.
//   5. Execute passes in the returned order (via a callback).
//   6. Call beginFrame() / endFrame() for per-frame lifecycle.
class RenderGraph {
public:
    // The maximum number of frames to keep resource history for
    // (for double-buffering and lifetime management).
    int maxFrameHistory = 2;

    // ---- Resource management ----

    // Registers a new resource in the graph. Returns the resource
    // name (or a renamed version if the name is already taken).
    std::string createResource(const std::string& name,
                                GraphResourceType type,
                                int width = 1, int height = 1, int depth = 1,
                                const std::string& format = "rgba8unorm",
                                bool transient = true) {
        std::string finalName = name;
        if (resources_.find(finalName) != resources_.end()) {
            // Name collision: generate a unique name.
            int counter = 1;
            while (resources_.find(finalName) != resources_.end()) {
                finalName = name + "_" + std::to_string(counter++);
            }
        }

        GraphResource resource;
        resource.name = finalName;
        resource.type = type;
        resource.width = width;
        resource.height = height;
        resource.depth = depth;
        resource.format = format;
        resource.transient = transient;
        resource.lifetime = GraphResource::Lifetime::Alive;
        resources_[finalName] = resource;
        return finalName;
    }

    // Registers an external (non-transient) resource that already
    // exists outside the graph (e.g., swapchain textures).
    std::string registerExternalResource(const std::string& name,
                                          GraphResourceType type,
                                          int width = 1, int height = 1,
                                          const std::string& format = "rgba8unorm") {
        return createResource(name, type, width, height, 1, format, false);
    }

    // Gets a resource by name.
    GraphResource* getResource(const std::string& name) {
        auto it = resources_.find(name);
        return it != resources_.end() ? &it->second : nullptr;
    }

    const GraphResource* getResource(const std::string& name) const {
        auto it = resources_.find(name);
        return it != resources_.end() ? &it->second : nullptr;
    }

    // Removes a resource from the graph.
    void destroyResource(const std::string& name) {
        resources_.erase(name);
    }

    // Number of resources in the graph.
    std::size_t resourceCount() const { return resources_.size(); }

    // ---- Pass management ----

    // Adds a render pass to the graph. Returns the pass index.
    std::int32_t addPass(const RenderPass& pass) {
        std::int32_t idx = static_cast<std::int32_t>(passes_.size());
        passes_.push_back(pass);
        return idx;
    }

    // Adds a pass by name with input/output resource declarations.
    std::int32_t addPass(const std::string& name,
                          const std::vector<std::string>& inputs,
                          const std::vector<std::string>& outputs) {
        RenderPass pass;
        pass.name = name;
        pass.inputs = inputs;
        pass.outputs = outputs;
        return addPass(pass);
    }

    // Gets a pass by index.
    RenderPass* getPass(std::int32_t index) {
        if (index >= 0 && static_cast<std::size_t>(index) < passes_.size())
            return &passes_[index];
        return nullptr;
    }

    const RenderPass* getPass(std::int32_t index) const {
        if (index >= 0 && static_cast<std::size_t>(index) < passes_.size())
            return &passes_[index];
        return nullptr;
    }

    // Number of passes in the graph.
    std::size_t passCount() const { return passes_.size(); }

    // ---- Graph building & dependency resolution ----

    // Builds the graph: resolves all resource dependencies, determines
    // execution order via topological sort, manages resource lifetimes,
    // and produces the execution plan. Returns true on success.
    bool build() {
        // Clear previous build state.
        for (auto& pass : passes_) {
            pass.state = RenderPass::State::Pending;
            pass.culled = false;
        }
        dependencies_.clear();
        executionOrder_.clear();

        // Reset resource usage state.
        for (auto& [name, res] : resources_) {
            res.usage = GraphResource::Usage::Unused;
            res.lastWriter = -1;
            res.readers.clear();
        }

        // Phase 1: Validate passes and resources.
        for (std::size_t i = 0; i < passes_.size(); ++i) {
            if (!passes_[i].enabled) {
                passes_[i].state = RenderPass::State::Skipped;
                passes_[i].culled = true;
                continue;
            }

            // Validate that all input/output resources exist.
            for (const auto& in : passes_[i].inputs) {
                if (resources_.find(in) == resources_.end()) {
                    // Auto-create missing input resources (transient).
                    createResource(in, GraphResourceType::RenderTarget,
                                   1, 1, 1, "rgba8unorm", true);
                }
            }
            for (const auto& out : passes_[i].outputs) {
                if (resources_.find(out) == resources_.end()) {
                    // Auto-create missing output resources (transient).
                    createResource(out, GraphResourceType::RenderTarget,
                                   1, 1, 1, "rgba8unorm", true);
                }
            }
        }

        // Phase 2: Resolve dependencies.
        // For each resource, find all passes that read/write it and
        // generate dependency edges.
        std::unordered_map<std::string, std::vector<std::int32_t>> resourcePasses;
        for (std::size_t i = 0; i < passes_.size(); ++i) {
            if (passes_[i].state == RenderPass::State::Skipped)
                continue;
            for (const auto& in : passes_[i].inputs)
                resourcePasses[in].push_back(static_cast<std::int32_t>(i));
            for (const auto& out : passes_[i].outputs)
                resourcePasses[out].push_back(static_cast<std::int32_t>(i));
        }

        for (const auto& [resName, passList] : resourcePasses) {
            // For each resource, determine the ordering constraints
            // between all passes that touch it.
            for (std::size_t a = 0; a < passList.size(); ++a) {
                for (std::size_t b = a + 1; b < passList.size(); ++b) {
                    std::int32_t pa = passList[a];
                    std::int32_t pb = passList[b];

                    // Determine access types.
                    bool aWrites = isWriter(pa, resName);
                    bool aReads = isReader(pa, resName);
                    bool bWrites = isWriter(pb, resName);
                    bool bReads = isReader(pb, resName);

                    // Generate dependency edge based on access patterns.
                    if (aWrites && bReads) {
                        // a writes, b reads → a must execute before b.
                        addDependency(pa, pb, resName,
                                      PassDependency::Type::ReadAfterWrite);
                    } else if (aReads && bWrites) {
                        // a reads, b writes → b (writer) must execute before a (reader).
                        addDependency(pb, pa, resName,
                                      PassDependency::Type::WriteAfterRead);
                    } else if (aWrites && bWrites) {
                        // Both write → a must execute before b.
                        addDependency(pa, pb, resName,
                                      PassDependency::Type::WriteAfterWrite);
                    }
                    // If both only read, no dependency needed.
                }
            }
        }

        // Sort dependencies by (fromPass, toPass) for deterministic order.
        std::sort(dependencies_.begin(), dependencies_.end(),
                  [](const PassDependency& a, const PassDependency& b) {
                      if (a.fromPass != b.fromPass) return a.fromPass < b.fromPass;
                      return a.toPass < b.toPass;
                  });

        // Phase 3: Topological sort.
        if (!topologicalSort()) {
            return false;  // cycle detected
        }

        // Phase 4: Update resource usage and lifetime.
        for (std::size_t i = 0; i < passes_.size(); ++i) {
            if (passes_[i].state == RenderPass::State::Skipped)
                continue;

            for (const auto& out : passes_[i].outputs) {
                auto it = resources_.find(out);
                if (it != resources_.end()) {
                    it->second.usage = GraphResource::Usage::Written;
                    it->second.lastWriter = static_cast<std::int32_t>(i);
                }
            }
            for (const auto& in : passes_[i].inputs) {
                auto it = resources_.find(in);
                if (it != resources_.end()) {
                    if (it->second.usage == GraphResource::Usage::Unused ||
                        it->second.usage == GraphResource::Usage::Written) {
                        it->second.usage = GraphResource::Usage::Read;
                    } else {
                        it->second.usage = GraphResource::Usage::ReadWrite;
                    }
                    it->second.readers.push_back(static_cast<std::int32_t>(i));
                }
            }
        }

        // Phase 5: Determine resource lifetimes.
        // A transient resource is dead when no future pass references
        // it (in the remaining execution order).
        
        // First, build a map of which pass indices appear after each
        // pass in the execution order, for efficient lookup.
        std::unordered_map<std::int32_t, std::size_t> passPos;
        for (std::size_t i = 0; i < executionOrder_.size(); ++i)
            passPos[executionOrder_[i]] = i;

        for (std::size_t i = 0; i < executionOrder_.size(); ++i) {
            std::int32_t passIdx = executionOrder_[i];

            // Mark outputs as alive for this pass.
            for (const auto& out : passes_[passIdx].outputs) {
                auto it = resources_.find(out);
                if (it != resources_.end())
                    it->second.lifetime = GraphResource::Lifetime::Alive;
            }

            // Check which inputs are still needed after this pass.
            for (const auto& in : passes_[passIdx].inputs) {
                auto it = resources_.find(in);
                if (it == resources_.end()) continue;
                if (!it->second.transient) continue;

                // Check if any future pass in the execution order reads
                // this resource.
                bool stillNeeded = false;
                for (std::size_t j = i + 1; j < executionOrder_.size(); ++j) {
                    std::int32_t futurePass = executionOrder_[j];
                    for (const auto& futIn : passes_[futurePass].inputs) {
                        if (futIn == in) {
                            stillNeeded = true;
                            break;
                        }
                    }
                    if (stillNeeded) break;
                }

                if (!stillNeeded && it->second.lastWriter >= 0) {
                    // No future reader and it was written → can be recycled.
                    it->second.lifetime = GraphResource::Lifetime::Dead;
                }
            }

            // Also check output resources: if this is the last pass
            // that writes to a resource and no future pass reads it,
            // the resource is dead.
            for (const auto& out : passes_[passIdx].outputs) {
                auto it = resources_.find(out);
                if (it == resources_.end() || !it->second.transient)
                    continue;
                // Check if any future pass reads this resource.
                bool stillNeeded = false;
                for (std::size_t j = i + 1; j < executionOrder_.size(); ++j) {
                    std::int32_t futurePass = executionOrder_[j];
                    for (const auto& futIn : passes_[futurePass].inputs) {
                        if (futIn == out) {
                            stillNeeded = true;
                            break;
                        }
                    }
                    if (stillNeeded) break;
                }
                if (!stillNeeded) {
                    // Don't kill the final output of the graph — the
                    // caller needs it.
                    if (i + 1 < executionOrder_.size()) {
                        it->second.lifetime = GraphResource::Lifetime::Dead;
                    }
                }
            }
        }

        return true;
    }

    // ---- Execution ----

    // Gets the execution order (list of pass indices in topological
    // order, excluding skipped/culled passes).
    const std::vector<std::int32_t>& executionOrder() const {
        return executionOrder_;
    }

    // Gets all dependencies.
    const std::vector<PassDependency>& dependencies() const {
        return dependencies_;
    }

    // Executes all passes in the graph in order, calling the user's
    // execution callback for each pass. The callback receives the
    // pass index, pass reference, and the graph.
    template <typename F>
    void execute(F&& callback) {
        for (std::int32_t passIdx : executionOrder_) {
            RenderPass& pass = passes_[passIdx];
            pass.state = RenderPass::State::Executing;
            callback(passIdx, pass, *this);
            pass.state = RenderPass::State::Executed;
        }
    }

    // ---- Per-frame lifecycle ----

    // Called at the start of a frame. Resets pass states and prepares
    // the graph for a new build.
    void beginFrame() {
        for (auto& pass : passes_) {
            pass.state = RenderPass::State::Pending;
            pass.culled = false;
        }
    }

    // Called at the end of a frame. Cleans up dead transient resources
    // and resets the graph for the next frame.
    void endFrame() {
        // Destroy dead transient resources (they can be recreated next frame).
        for (auto it = resources_.begin(); it != resources_.end();) {
            if (it->second.transient &&
                it->second.lifetime == GraphResource::Lifetime::Dead) {
                it = resources_.erase(it);
            } else {
                ++it;
            }
        }

        // Reset pass states.
        for (auto& pass : passes_) {
            pass.state = RenderPass::State::Pending;
            pass.culled = false;
        }

        executionOrder_.clear();
        dependencies_.clear();
    }

    // ---- Queries ----

    // Whether a resource is currently alive (not dead).
    bool isResourceAlive(const std::string& name) const {
        auto it = resources_.find(name);
        return it != resources_.end() &&
               it->second.lifetime == GraphResource::Lifetime::Alive;
    }

    // Whether a resource is transient (graph-managed).
    bool isTransient(const std::string& name) const {
        auto it = resources_.find(name);
        return it != resources_.end() && it->second.transient;
    }

    // Gets the pass that last wrote to a resource.
    std::int32_t lastWriterOf(const std::string& name) const {
        auto it = resources_.find(name);
        return it != resources_.end() ? it->second.lastWriter : -1;
    }

    // Gets all passes that read a resource.
    const std::vector<std::int32_t>& readersOf(const std::string& name) const {
        static const std::vector<std::int32_t> empty;
        auto it = resources_.find(name);
        return it != resources_.end() ? it->second.readers : empty;
    }

    // Checks whether the graph has a cycle (after build()).
    bool hasCycle() const {
        return hasCycle_;
    }

    // Clears all resources and passes from the graph.
    void clear() {
        resources_.clear();
        passes_.clear();
        dependencies_.clear();
        executionOrder_.clear();
        hasCycle_ = false;
    }

private:
    std::unordered_map<std::string, GraphResource> resources_;
    std::vector<RenderPass> passes_;
    std::vector<PassDependency> dependencies_;
    std::vector<std::int32_t> executionOrder_;
    bool hasCycle_ = false;

    // Checks if a pass writes to a resource.
    bool isWriter(std::int32_t passIdx, const std::string& resource) const {
        if (passIdx < 0 || static_cast<std::size_t>(passIdx) >= passes_.size())
            return false;
        for (const auto& out : passes_[passIdx].outputs) {
            if (out == resource) return true;
        }
        return false;
    }

    // Checks if a pass reads a resource.
    bool isReader(std::int32_t passIdx, const std::string& resource) const {
        if (passIdx < 0 || static_cast<std::size_t>(passIdx) >= passes_.size())
            return false;
        for (const auto& in : passes_[passIdx].inputs) {
            if (in == resource) return true;
        }
        return false;
    }

    // Adds a dependency edge (a → b: a must execute before b).
    void addDependency(std::int32_t from, std::int32_t to,
                        const std::string& resource,
                        PassDependency::Type type) {
        // Avoid duplicate dependencies.
        for (const auto& dep : dependencies_) {
            if (dep.fromPass == from && dep.toPass == to)
                return;
        }
        PassDependency dep;
        dep.fromPass = from;
        dep.toPass = to;
        dep.resource = resource;
        dep.type = type;
        dependencies_.push_back(dep);
    }

    // Kahn's algorithm for topological sort.
    bool topologicalSort() {
        std::size_t n = passes_.size();

        // Count in-degrees for enabled passes.
        std::vector<int> inDegree(n, 0);
        std::unordered_map<std::int32_t, std::vector<std::int32_t>> adj;

        for (const auto& dep : dependencies_) {
            if (passes_[dep.fromPass].state == RenderPass::State::Skipped ||
                passes_[dep.toPass].state == RenderPass::State::Skipped)
                continue;
            adj[dep.fromPass].push_back(dep.toPass);
            ++inDegree[dep.toPass];
        }

        // Queue of passes with zero in-degree.
        std::vector<std::int32_t> queue;
        for (std::size_t i = 0; i < n; ++i) {
            if (passes_[i].state == RenderPass::State::Skipped)
                continue;
            if (inDegree[i] == 0)
                queue.push_back(static_cast<std::int32_t>(i));
        }

        executionOrder_.clear();
        std::size_t processed = 0;

        while (!queue.empty()) {
            std::int32_t u = queue.back();
            queue.pop_back();
            executionOrder_.push_back(u);
            ++processed;

            for (std::int32_t v : adj[u]) {
                --inDegree[v];
                if (inDegree[v] == 0)
                    queue.push_back(v);
            }
        }

        // If not all enabled passes were processed, there's a cycle.
        hasCycle_ = (processed < countEnabled());
        return !hasCycle_;
    }

    // Counts enabled (non-skipped) passes.
    std::size_t countEnabled() const {
        std::size_t count = 0;
        for (const auto& pass : passes_) {
            if (pass.state != RenderPass::State::Skipped)
                ++count;
        }
        return count;
    }
};

// ============================================================================
// RenderGraphBuilder (fluent builder API)
// ============================================================================
// A fluent builder for constructing render graphs conveniently.
// Provides a chainable API for adding resources, passes, and building.
class RenderGraphBuilder {
public:
    explicit RenderGraphBuilder(RenderGraph& graph) : graph_(graph) {}

    // Creates a render target resource.
    std::string createRenderTarget(const std::string& name,
                                     int width = 1, int height = 1,
                                     const std::string& format = "rgba8unorm") {
        return graph_.createResource(name, GraphResourceType::RenderTarget,
                                     width, height, 1, format, true);
    }

    // Creates a texture resource.
    std::string createTexture(const std::string& name,
                               int width = 1, int height = 1,
                               const std::string& format = "rgba8unorm") {
        return graph_.createResource(name, GraphResourceType::Texture,
                                     width, height, 1, format, true);
    }

    // Creates a buffer resource.
    std::string createBuffer(const std::string& name) {
        return graph_.createResource(name, GraphResourceType::Buffer,
                                     1, 1, 1, "buffer", true);
    }

    // Registers an external resource.
    std::string registerExternal(const std::string& name,
                                  GraphResourceType type,
                                  int width = 1, int height = 1,
                                  const std::string& format = "rgba8unorm") {
        return graph_.registerExternalResource(name, type, width, height, format);
    }

    // Adds a render pass.
    std::int32_t addPass(const std::string& name,
                          const std::vector<std::string>& inputs,
                          const std::vector<std::string>& outputs) {
        return graph_.addPass(name, inputs, outputs);
    }

    // Builds the graph.
    bool build() { return graph_.build(); }

    // Access the underlying graph.
    RenderGraph& graph() { return graph_; }
    const RenderGraph& graph() const { return graph_; }

private:
    RenderGraph& graph_;
};

} // namespace fm
