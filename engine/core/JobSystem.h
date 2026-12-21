#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

// FM Engine JobSystem — worker thread pool for parallel task execution.
//
// Provides:
//   - Thread-safe job submission via submit() / enqueue()
//   - waitAll() to block until all queued jobs complete
//   - Future support via submitFuture() (returns std::future)
//   - parallelFor(begin, end, func) for data-parallel work
//   - Clean shutdown in the destructor (no deadlock, no leak)
//
// The pool is fixed-size; jobs are executed FIFO. The destructor signals
// all workers to stop, waits for them to exit, then drains any remaining
// queued jobs (they will never execute).

namespace fm {

class JobSystem {
public:
    explicit JobSystem(unsigned numThreads = 0) {
        if (numThreads == 0) {
            numThreads = std::max(2u,
                static_cast<unsigned>(std::thread::hardware_concurrency()));
        }
        workers_.reserve(numThreads);
        for (unsigned i = 0; i < numThreads; ++i) {
            workers_.emplace_back([this] { workerLoop(); });
        }
    }

    // ---- Rule: clean shutdown, no deadlock, no leak ----
    ~JobSystem() {
        // Signal all workers to stop.
        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            shuttingDown_ = true;
        }
        queueCond_.notify_all();

        // Wait for all workers to exit.
        for (auto& t : workers_) {
            if (t.joinable()) t.join();
        }
        workers_.clear();

        // Jobs that were queued but never ran are dropped here.
        // Their futures (if any) will have their promises abandoned,
        // which is acceptable — the user should call waitAll() before
        // shutdown if they need results.
    }

    // Non-copyable, non-movable.
    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;
    JobSystem(JobSystem&&) = delete;
    JobSystem& operator=(JobSystem&&) = delete;

    // ---- Thread-safe job submission ----
    // Enqueues a job and returns immediately. The job is a callable
    // with no arguments and no return value.
    void submit(std::function<void()> job) {
        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            if (shuttingDown_) return;
            jobs_.emplace_back(std::move(job));
        }
        queueCond_.notify_one();
    }

    // Alias for submit().
    void enqueue(std::function<void()> job) {
        submit(std::move(job));
    }

    // Submit a job and return a future for its result.
    template <typename T>
    std::future<T> submitFuture(std::function<T()> job) {
        auto promise = std::make_shared<std::promise<T>>();
        std::future<T> fut = promise->get_future();
        submit([promise, job = std::move(job)]() mutable {
            try {
                T result = job();
                promise->set_value(std::move(result));
            } catch (...) {
                promise->set_exception(std::current_exception());
            }
        });
        return fut;
    }

    // Block until all currently queued jobs have finished executing.
    // Does NOT wait for jobs submitted after waitAll() begins.
    void waitAll() {
        std::unique_lock<std::mutex> lock(queueMutex_);
        idleCond_.wait(lock, [this] {
            return inFlight_ == 0 && jobs_.empty();
        });
    }

    // Number of worker threads in the pool.
    unsigned threadCount() const {
        return static_cast<unsigned>(workers_.size());
    }

    // Current number of jobs waiting in the queue (not yet picked up).
    size_t pendingJobs() const {
        std::lock_guard<std::mutex> lock(queueMutex_);
        return jobs_.size();
    }

    // Current number of jobs being executed.
    size_t inFlightCount() const {
        std::lock_guard<std::mutex> lock(queueMutex_);
        return inFlight_;
    }

    // ---- Data-parallel helper: parallelFor ----
    // Divides [begin, end) into chunks and executes func(i) for each
    // index across the worker pool. Blocks until all chunks complete.
    template <typename Fn>
    void parallelFor(size_t begin, size_t end, Fn&& func) {
        size_t total = end - begin;
        if (total == 0) return;

        unsigned nThreads = threadCount();
        size_t chunk = (total + nThreads - 1) / nThreads;

        std::atomic<size_t> next{begin};
        std::atomic<size_t> remaining{static_cast<size_t>(nThreads)};

        auto runChunk = [&]() {
            size_t start = next.fetch_add(chunk);
            if (start >= end) {
                remaining.fetch_sub(1);
                return;
            }
            size_t stop = std::min(start + chunk, end);
            for (size_t i = start; i < stop; ++i) {
                func(i);
            }
            remaining.fetch_sub(1);
        };

        // If we have enough threads, submit one chunk per thread.
        // Otherwise, submit all chunks and let the pool distribute.
        if (static_cast<size_t>(nThreads) >= (total + chunk - 1) / chunk) {
            // Fewer chunks than threads — run directly on submitted jobs.
            for (unsigned i = 0; i < nThreads; ++i) {
                submit(runChunk);
            }
        } else {
            // More chunks than threads — submit all chunks.
            size_t numChunks = (total + chunk - 1) / chunk;
            for (size_t i = 0; i < numChunks; ++i) {
                submit(runChunk);
            }
        }

        waitAll();
    }

private:
    void workerLoop() {
        while (true) {
            std::function<void()> job;
            {
                std::unique_lock<std::mutex> lock(queueMutex_);
                queueCond_.wait(lock, [this] {
                    return shuttingDown_ || !jobs_.empty();
                });

                if (shuttingDown_ && jobs_.empty()) {
                    return; // Exit cleanly.
                }

                job = std::move(jobs_.front());
                jobs_.pop_front();
                ++inFlight_;
            }

            try {
                job();
            } catch (...) {
                // Job exceptions are swallowed. Use submitFuture() if
                // you need exception propagation.
            }

            {
                std::lock_guard<std::mutex> lock(queueMutex_);
                --inFlight_;
            }
            idleCond_.notify_all();
        }
    }

    std::vector<std::thread> workers_;
    std::deque<std::function<void()>> jobs_;
    mutable std::mutex queueMutex_;
    std::condition_variable queueCond_;
    std::condition_variable idleCond_;
    std::atomic<bool> shuttingDown_{false};
    size_t inFlight_ = 0;
};

} // namespace fm
