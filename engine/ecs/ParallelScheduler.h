#pragma once
// FM Engine — Parallel task scheduler.
//
// Mirrors Bevy's schedule system (bevyengine/bevy, Apache-2.0 — "data
// focused, data-oriented ECS paradigm" with parallel, dependency-ordered
// execution of systems).
//
// FM Engine adaptation:
//   - A dependency-graph task scheduler: tasks declare the tasks they
//     depend on, the scheduler validates the graph (cycle detection) and
//     executes ready tasks in parallel batches, respecting dependencies.
//   - Native builds execute ready tasks on std::thread. The Wasm build is
//     single-threaded, so it executes tasks synchronously (the same
//     dependency semantics, no parallelism).

#include <atomic>
#include <functional>
#include <map>
#include <string>
#include <vector>

#if defined(__EMSCRIPTEN__)
#include <core/WasmCompat.h>
#define FM_SCHED_MUTEX fm::NoOpMutex
#define FM_SCHED_LOCK fm::NoOpLockGuard
#else
#include <mutex>
#include <thread>
#define FM_SCHED_MUTEX std::mutex
#define FM_SCHED_LOCK std::lock_guard
#endif

namespace fm {

class ParallelScheduler {
public:
    using Task = std::function<void()>;

    // Adds a named task with optional dependencies (task names that must
    // complete before this task runs). Dependencies may reference tasks
    // added later (forward references); validate() reports unknown
    // dependencies. Returns false on duplicate name.
    bool addTask(const std::string& p_name, Task p_task,
                 const std::vector<std::string>& p_dependencies = {}) {
        if (tasks_.find(p_name) != tasks_.end()) {
            return false;
        }
        Node node;
        node.task = std::move(p_task);
        node.dependencies = p_dependencies;
        for (const std::string& dep : p_dependencies) {
            dependents_[dep].push_back(p_name);
        }
        tasks_.emplace(p_name, std::move(node));
        return true;
    }

    bool hasTask(const std::string& p_name) const {
        return tasks_.find(p_name) != tasks_.end();
    }

    // Validates the dependency graph: no cycles and no unknown
    // dependencies. Returns false and fills p_cycleWith / p_unknownDep
    // when invalid.
    bool validate(std::string* p_cycleWith = nullptr,
                  std::string* p_unknownDep = nullptr) const {
        for (const auto& [name, node] : tasks_) {
            for (const std::string& dep : node.dependencies) {
                if (tasks_.find(dep) == tasks_.end()) {
                    if (p_unknownDep) *p_unknownDep = dep;
                    return false;
                }
            }
        }
        std::map<std::string, int> state; // 0 unvisited, 1 visiting, 2 done
        for (const auto& [name, node] : tasks_) {
            if (state[name] == 0) {
                if (!visit(name, state, p_cycleWith)) {
                    return false;
                }
            }
        }
        return true;
    }

    // Executes all tasks in dependency order. Ready tasks run in parallel
    // batches on native builds; sequentially on Wasm.
    void run() {
        std::map<std::string, bool> completed;
        for (const auto& [name, node] : tasks_) {
            completed[name] = false;
        }

        while (true) {
            std::vector<std::string> ready;
            for (const auto& [name, node] : tasks_) {
                if (completed[name]) continue;
                bool allDepsDone = true;
                for (const std::string& dep : node.dependencies) {
                    if (!completed[dep]) {
                        allDepsDone = false;
                        break;
                    }
                }
                if (allDepsDone) ready.push_back(name);
            }
            if (ready.empty()) break;

            executeBatch(ready, completed);
        }
    }

    size_t taskCount() const { return tasks_.size(); }

private:
    struct Node {
        Task task;
        std::vector<std::string> dependencies;
    };

    bool visit(const std::string& p_name,
               std::map<std::string, int>& p_state,
               std::string* p_cycleWith) const {
        p_state[p_name] = 1; // visiting
        auto it = tasks_.find(p_name);
        if (it != tasks_.end()) {
            for (const std::string& dep : it->second.dependencies) {
                int depState = p_state[dep];
                if (depState == 1) {
                    if (p_cycleWith) *p_cycleWith = p_name + " <-> " + dep;
                    return false;
                }
                if (depState == 0 && !visit(dep, p_state, p_cycleWith)) {
                    return false;
                }
            }
        }
        p_state[p_name] = 2; // done
        return true;
    }

    void executeBatch(const std::vector<std::string>& p_ready,
                      std::map<std::string, bool>& p_completed) {
#if defined(__EMSCRIPTEN__)
        // Single-threaded Wasm: run sequentially.
        for (const std::string& name : p_ready) {
            tasks_.at(name).task();
            p_completed[name] = true;
        }
#else
        std::vector<std::thread> threads;
        for (const std::string& name : p_ready) {
            threads.emplace_back([this, name, &p_completed]() {
                tasks_.at(name).task();
                p_completed[name] = true;
            });
        }
        for (std::thread& t : threads) {
            t.join();
        }
#endif
    }

    std::map<std::string, Node> tasks_;
    std::map<std::string, std::vector<std::string>> dependents_;
};

} // namespace fm
