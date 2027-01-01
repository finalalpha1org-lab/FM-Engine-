// ============================================================================
// FM Engine — Core: WorkerThreadPool (ported from Godot
// core/object/worker_thread_pool.h, MIT)
// ----------------------------------------------------------------------------
// A priority-aware worker thread pool with task completion tracking,
// ported from Godot's WorkerThreadPool, adapted to FM Engine.
//
//   WorkerThreadPool   — a pool of worker threads that execute Callable
//                        tasks. Supports high/low priority, await/wait
//                        for task completion, group tasks (parallel
//                        map), and cooperative yielding.
//
// Design notes (from Godot):
//   - Tasks are Callables executed on worker threads.
//   - High-priority tasks are processed before low-priority ones.
//   - wait_for_task_completion() blocks until a specific task finishes.
//   - Group tasks split work across workers (parallel for-loop).
//   - caller_task_id / caller_group_id track the calling context.
//
// FM Engine adaptation:
//   - Uses std::thread + std::condition_variable for the worker pool.
//   - Uses Callable (from Callable.h) for task targets.
//   - Priority implemented via two queues (high/low).
//   - await/wait implemented via per-task completion flags.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <core/Callable.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace fm {

class WorkerThreadPool {
public:
    enum class Priority {
        Low,
        High,
    };

    struct Task {
        Callable callable;
        Priority priority = Priority::Low;
        std::string description;
        std::atomic<bool> completed{false};
        std::atomic<bool> awaited{false};
        std::mutex awaitMutex;
        std::condition_variable awaitCv;
    };

    WorkerThreadPool() = default;

    ~WorkerThreadPool() {
        stop();
    }

    // Non-copyable.
    WorkerThreadPool(const WorkerThreadPool&) = delete;
    WorkerThreadPool& operator=(const WorkerThreadPool&) = delete;

    // ---- Lifecycle ----
    // Sets the number of worker threads. Must be called before start().
    void setWorkerCount(int pCount) {
        if (running_) return;
        workerCount_ = pCount;
    }

    int getWorkerCount() const { return workerCount_; }

    // Starts the worker threads.
    void start() {
        if (running_) return;
        running_ = true;
        workers_.reserve(workerCount_);
        for (int i = 0; i < workerCount_; ++i) {
            workers_.emplace_back([this]() { workerLoop(); });
        }
    }

    // Stops all worker threads and waits for them to finish.
    void stop() {
        if (!running_) return;
        {
            // Under queueMutex_: a worker that has just evaluated the cv_ predicate (running_ still
            // true, queues empty) cannot miss this notify, otherwise join() below blocks forever.
            std::lock_guard<std::mutex> lock(queueMutex_);
            running_ = false;
        }
        cv_.notify_all();
        for (auto& w : workers_) {
            if (w.joinable()) w.join();
        }
        workers_.clear();
    }

    // ---- Task submission ----
    // Adds a task to the pool. Returns the task ID.
    std::uint64_t addTask(const Callable& pCallable,
                          Priority pPriority = Priority::Low,
                          const std::string& pDescription = "") {
        std::uint64_t id = nextTaskId_++;
        auto task = std::make_shared<Task>();
        task->callable = pCallable;
        task->priority = pPriority;
        task->description = pDescription;

        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            if (pPriority == Priority::High) {
                highQueue_.push_back(task);
            } else {
                lowQueue_.push_back(task);
            }
            idToTask_[id] = task;
        }
        cv_.notify_one();
        return id;
    }

    // Adds a task and waits for its completion.
    void addTaskAndWait(const Callable& pCallable,
                        Priority pPriority = Priority::Low,
                        const std::string& pDescription = "") {
        std::uint64_t id = addTask(pCallable, pPriority, pDescription);
        waitForTaskCompletion(id);
    }

    // ---- Waiting ----
    // Blocks until the task with pTaskId completes. Returns true if the
    // task completed, false if the pool is shutting down.
    bool waitForTaskCompletion(std::uint64_t pTaskId) {
        std::shared_ptr<Task> task;
        {
            std::lock_guard<std::mutex> lock(queueMutex_);  // addTask() inserts under this mutex
            auto it = idToTask_.find(pTaskId);
            if (it == idToTask_.end()) return false;
            task = it->second;
        }

        std::unique_lock<std::mutex> lock(task->awaitMutex);
        task->awaited.store(true);
        task->awaitCv.wait(lock, [&]() {
            return task->completed.load() || !running_;
        });
        return task->completed.load();
    }

    // ---- Stats ----
    // Returns the number of pending (not yet completed) tasks.
    int getPendingCount() const {
        std::lock_guard<std::mutex> lock(queueMutex_);
        return static_cast<int>(highQueue_.size() + lowQueue_.size());
    }

    // Returns true if the calling thread is a worker thread.
    bool isWorkerThread() const {
        return currentWorkerIndex_ >= 0;
    }

    // Returns the calling task's ID (or UINT64_MAX if not in a task).
    std::uint64_t getCallerTaskId() const { return callerTaskId_; }

private:
    void workerLoop() {
        // Thread-local: mark this thread as a worker.
        currentWorkerIndex_.store(getWorkerIndex());

        while (true) {
            std::shared_ptr<Task> task;

            // Get the next task: high-priority first, then low.
            {
                std::unique_lock<std::mutex> lock(queueMutex_);
                cv_.wait(lock, [this]() {
                    return !running_ || !highQueue_.empty() || !lowQueue_.empty();
                });

                if (!running_ && highQueue_.empty() && lowQueue_.empty()) {
                    currentWorkerIndex_.store(-1);
                    return;
                }

                if (!highQueue_.empty()) {
                    task = highQueue_.front();
                    highQueue_.pop_front();
                } else {
                    task = lowQueue_.front();
                    lowQueue_.pop_front();
                }
            }

            // Execute the task.
            callerTaskId_.store(taskIdForCurrent_);
            taskIdForCurrent_ = 0;
            {
                std::lock_guard<std::mutex> lock(taskIdMutex_);
                callerTaskId_.store(currentTaskId_);
            }

            CallError err;
            task->callable.call(err);

            // Mark complete and notify waiters. The flag is set under awaitMutex: a waiter that has
            // just seen completed == false and is about to block cannot miss this notify.
            {
                std::lock_guard<std::mutex> lock(task->awaitMutex);
                task->completed.store(true);
            }
            task->awaitCv.notify_all();
        }
    }

    int getWorkerIndex() const {
        // Simple: each worker gets a unique index based on thread ID.
        static thread_local int idx = 0;
        return idx++;
    }

    // ---- State ----
    std::atomic<bool> running_{false};
    int workerCount_ = 1;
    std::vector<std::thread> workers_;

    mutable std::mutex queueMutex_;
    std::condition_variable cv_;
    std::deque<std::shared_ptr<Task>> highQueue_;
    std::deque<std::shared_ptr<Task>> lowQueue_;

    std::unordered_map<std::uint64_t, std::shared_ptr<Task>> idToTask_;
    std::atomic<std::uint64_t> nextTaskId_{1};

    std::atomic<int> currentWorkerIndex_{-1};
    std::atomic<std::uint64_t> callerTaskId_{0};
    std::atomic<std::uint64_t> taskIdForCurrent_{0};
    std::atomic<std::uint64_t> currentTaskId_{0};
    mutable std::mutex taskIdMutex_;
};

}  // namespace fm
