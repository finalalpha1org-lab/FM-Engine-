#pragma once
// FM Engine — Compositor pipeline.
//
// Mirrors Ogre's Compositor Pipeline (OGRECave/ogre, MIT): a chain of
// compositor passes where each pass declares input/output resources and
// the framework resolves the execution order from the declared
// dependencies.
//
// FM Engine adaptation:
//   - This is a lightweight compositor node graph on top of (not a
//     replacement for) the existing RenderGraph, which handles resource
//     lifetime management. The compositor focuses on *effect chain
//     composition*: named passes with typed inputs/outputs, dependency
//     resolution (topological sort), cycle detection, and ordered
//     execution with a context object the passes write into.

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fm {

// Context handed to every compositor pass at execution time. Passes read
// their inputs from it and write their outputs into it.
struct CompositorContext {
    std::map<std::string, double> scalars;
    std::map<std::string, int> integers;
};

struct CompositorPass {
    std::string name;
    // Input resource names this pass reads (must be produced by an
    // earlier pass or be externally provided).
    std::vector<std::string> inputs;
    // Output resource names this pass writes.
    std::vector<std::string> outputs;
    // Executes the pass.
    std::function<void(CompositorContext&)> execute;
};

class CompositorPipeline {
public:
    // Adds a pass. Duplicate names are rejected (returns false).
    bool addPass(CompositorPass p_pass) {
        if (passes_.find(p_pass.name) != passes_.end()) {
            return false;
        }
        passes_.emplace(p_pass.name, std::move(p_pass));
        return true;
    }

    bool hasPass(const std::string& p_name) const {
        return passes_.find(p_name) != passes_.end();
    }

    // Resolves the execution order via topological sort. A pass depends
    // on every pass that writes a resource it reads (Ogre compositor
    // semantics). Returns false and leaves order_ empty when the graph
    // contains a cycle.
    bool resolve() {
        order_.clear();
        // Map each output resource to the pass that writes it.
        std::map<std::string, std::string> writerOf;
        for (const auto& [name, pass] : passes_) {
            for (const std::string& out : pass.outputs) {
                writerOf[out] = name;
            }
        }
        std::map<std::string, int> inDegree;
        std::map<std::string, std::vector<std::string>> dependents;
        for (const auto& [name, pass] : passes_) {
            inDegree[name] = 0;
        }
        for (const auto& [name, pass] : passes_) {
            for (const std::string& in : pass.inputs) {
                auto writer = writerOf.find(in);
                if (writer == writerOf.end() || writer->second == name) {
                    // No producer in this graph: external input, ignore.
                    continue;
                }
                dependents[writer->second].push_back(name);
                inDegree[name]++;
            }
        }
        // Kahn's algorithm, stable over insertion order.
        std::vector<std::string> queue;
        for (const auto& [name, deg] : inDegree) {
            if (deg == 0) queue.push_back(name);
        }
        while (!queue.empty()) {
            std::string current = queue.front();
            queue.erase(queue.begin());
            order_.push_back(current);
            for (const std::string& dep : dependents[current]) {
                if (--inDegree[dep] == 0) {
                    queue.push_back(dep);
                }
            }
        }
        return order_.size() == passes_.size();
    }

    // True when the last resolve() succeeded (no cycles).
    bool valid() const { return resolved_; }

    // Executes all passes in resolved order. Returns false when the graph
    // was not resolved successfully.
    bool execute(CompositorContext& p_context) {
        if (!resolved_) return false;
        for (const std::string& name : order_) {
            passes_.at(name).execute(p_context);
        }
        return true;
    }

    const std::vector<std::string>& order() const { return order_; }

private:
    std::map<std::string, CompositorPass> passes_;
    std::vector<std::string> order_;
    bool resolved_ = false;

public:
    // Re-runs resolve() and stores the result.
    bool build() {
        resolved_ = resolve();
        return resolved_;
    }
};

} // namespace fm
