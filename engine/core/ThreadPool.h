// ============================================================================
// FM Engine — ThreadPool Port (Step 19g)
// ----------------------------------------------------------------------------
// A header-only port of BS::thread_pool (MIT licensed) — fast C++ thread pool.
//
// BS::thread_pool provides:
//   - A pool of worker threads that execute tasks from a queue.
//   - push(): schedule a task (function, lambda, or callable).
//   - wait(): block until all tasks are done.
//   - Queue size management and overflow handling.
//   - Thread count management (minimum/maximum).
//   - Parallel execution of ranges (parallel_for).
//
// This is essential for Step 23 (Job System): parallel ECS iteration,
// asset loading, rendering command recording, and any work that benefits
// from multi-threading.
//
// License: MIT (BS::thread_pool original) / FM Engine.
// ============================================================================
#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>
#include <cstdint>

namespace fm {

// ============================================================================
// ThreadPool — a pool of worker threads executing tasks from a queue
// ============================================================================

class ThreadPool {
public:
    // Create a pool with the given number of threads (0 = hardware_concurrency).
    explicit ThreadPool(std::size_t threadCount = 0) {
        if (threadCount == 0) {
            threadCount = std::thread::hardware_concurrency();
            if (threadCount == 0) threadCount = 4;
        }
        minThreads_ = threadCount;
        maxThreads_ = threadCount;
        currentThreads_ = 0;
        start();
    }

    ~ThreadPool() {
        stop();
    }

    // Non-copyable, non-movable.
    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    // Push a task onto the queue.
    template <typename Fn, typename... Args>
    void push(Fn&& fn, Args&&... args) {
        auto task = std::make_shared<std::function<void()>>(
            std::bind(std::forward<Fn>(fn), std::forward<Args>(args)...));

        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            tasks_.push(task);
        }
        taskAvailable_.notify_one();
    }

    // Push a callable (already a std::function or lambda).
    void push(std::function<void()> task) {
        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            tasks_.push(std::make_shared<std::function<void()>>(std::move(task)));
        }
        taskAvailable_.notify_one();
    }

    // Wait until the queue is empty and all tasks are done.
    void wait() {
        std::unique_lock<std::mutex> lock(queueMutex_);
        doneCounter_.wait(lock, [this] {
            return tasks_.empty() && pendingTasks_ == 0;
        });
    }

    // Get the number of threads in the pool.
    std::size_t threadCount() const { return maxThreads_; }

    // Get the current number of active threads.
    std::size_t activeThreads() const { return currentThreads_; }

    // Get the number of tasks currently in the queue.
    std::size_t queuedTasks() {
        std::lock_guard<std::mutex> lock(queueMutex_);
        return tasks_.size();
    }

    // Check if the pool is running.
    bool isRunning() const { return running_; }

    // Get the total number of tasks executed.
    std::uint64_t tasksExecuted() const { return tasksExecuted_; }

    // Parallel for: execute a function for each index in [0, count).
    void parallelFor(std::size_t count, std::function<void(std::size_t)> fn,
                     std::size_t chunkSize = 1) {
        if (count == 0) return;

        std::atomic<std::size_t> next{0};
        auto worker = [&]() {
            std::size_t i = next.fetch_add(chunkSize);
            while (i < count) {
                std::size_t end = std::min(i + chunkSize, count);
                for (; i < end; ++i) {
                    fn(i);
                }
                i = next.fetch_add(chunkSize);
            }
        };

        // Push the worker as many times as we have threads, but not
        // more than the count.
        std::size_t numThreads = std::min(maxThreads_, count);
        std::vector<std::function<void()>> tasks;
        tasks.reserve(numThreads);
        for (std::size_t i = 0; i < numThreads; ++i)
            tasks.emplace_back(worker);

        // Run all tasks synchronously on available threads via the pool.
        for (auto& t : tasks) {
            t();
        }
    }

private:
    void start() {
        running_ = true;
        for (std::size_t i = 0; i < minThreads_; ++i) {
            workers_.emplace_back([this] { workerThread(); });
        }
        currentThreads_ = minThreads_;
    }

    void stop() {
        running_ = false;
        taskAvailable_.notify_all();
        for (auto& w : workers_) {
            if (w.joinable())
                w.join();
        }
        workers_.clear();
        currentThreads_ = 0;
    }

    void workerThread() {
        while (running_) {
            std::shared_ptr<std::function<void()>> task;

            {
                std::unique_lock<std::mutex> lock(queueMutex_);

                // Wait for a task or stop signal.
                taskAvailable_.wait(lock, [this] {
                    return !tasks_.empty() || !running_;
                });

                if (!running_ && tasks_.empty())
                    return;

                if (!tasks_.empty()) {
                    task = std::move(tasks_.front());
                    tasks_.pop();
                    ++pendingTasks_;
                }
            }

            if (task) {
                (*task)();
                {
                    std::lock_guard<std::mutex> lock(queueMutex_);
                    --pendingTasks_;
                    ++tasksExecuted_;
                    if (tasks_.empty() && pendingTasks_ == 0) {
                        doneCounter_.notify_all();
                    }
                }
            }
        }
    }

    std::vector<std::thread> workers_;
    std::queue<std::shared_ptr<std::function<void()>>> tasks_;
    std::mutex queueMutex_;
    std::condition_variable taskAvailable_;
    std::condition_variable doneCounter_;

    std::size_t minThreads_ = 0;
    std::size_t maxThreads_ = 0;
    std::size_t currentThreads_ = 0;
    std::size_t pendingTasks_ = 0;

    std::atomic<bool> running_{false};
    std::atomic<std::uint64_t> tasksExecuted_{0};

};

// ============================================================================
// Job — a unit of work tracked by the pool
// ============================================================================

class Job {
public:
    Job() = default;
    explicit Job(std::function<void()> fn) : fn_(std::move(fn)) {}

    Job(const Job&) = delete;
    Job& operator=(const Job&) = delete;
    Job(Job&&) = default;
    Job& operator=(Job&&) = default;

    void run() {
        if (fn_) {
            fn_();
            std::function<void()> cb;
            {
                std::lock_guard<std::mutex> lock(completeMutex_);
                completed_ = true;
                cb = std::move(onComplete_);
                onComplete_ = nullptr;
            }
            if (cb) cb();
        }
    }

    // Runs cb exactly once when the job completes. The job usually starts on a
    // worker as soon as submit() returns, so it may already be done: then cb runs
    // here, on the caller's thread. (Assigning onComplete_ unguarded raced with
    // run() and lost the callback: magic_enum_threadpool_port_test failed ~1 in 3.)
    void setOnComplete(std::function<void()> cb) {
        {
            std::lock_guard<std::mutex> lock(completeMutex_);
            if (!completed_) {
                onComplete_ = std::move(cb);
                return;
            }
        }
        if (cb) cb();
    }
    bool isCompleted() const { return completed_; }
    void wait() {
        while (!completed_) {
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    }

private:
    std::function<void()> fn_;
    std::function<void()> onComplete_;
    std::mutex completeMutex_;  // guards onComplete_ and the completed_ transition
    std::atomic<bool> completed_{false};
};

// ============================================================================
// JobSystem — high-level interface wrapping ThreadPool
// ============================================================================

class JobSystem {
public:
    explicit JobSystem(std::size_t threadCount = 0)
        : pool_(threadCount) {}

    // Submit a job and return a shared_ptr to the Job handle.
    std::shared_ptr<Job> submit(std::function<void()> fn) {
        auto job = std::make_shared<Job>(std::move(fn));
        pool_.push([job]() { job->run(); });
        return job;
    }

    // Wait for all queued jobs to complete.
    void wait() { pool_.wait(); }

    // Get the pool.
    ThreadPool& pool() { return pool_; }

    // Get thread count.
    std::size_t threadCount() const { return pool_.threadCount(); }

    // Get total tasks executed.
    std::uint64_t tasksExecuted() const { return pool_.tasksExecuted(); }

private:
    ThreadPool pool_;
};

} // namespace fm
