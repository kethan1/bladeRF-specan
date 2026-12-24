#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace specan {

// Threads that help the caller get through a batch of tasks.
//
// The caller works as well, instead of waiting for idle threads to wake up. On a busy machine that
// would take longer than many batches.
class TaskPool {
  public:
    using Task = std::function<void(std::size_t worker, std::size_t index)>;

    // `workers` includes the caller, who is worker 0.
    explicit TaskPool(std::size_t workers);
    ~TaskPool();

    TaskPool(const TaskPool&) = delete;
    TaskPool& operator=(const TaskPool&) = delete;

    [[nodiscard]] std::size_t workers() const {
        return helpers_.size() + 1;
    }

    // Runs `task` for every index below `count`. Not reentrant.
    void run(std::size_t count, const Task& task);

  private:
    struct Batch {
        const Task& task;
        std::size_t count;
        std::atomic<std::size_t> next{0};

        void work(std::size_t worker);
    };

    void help(std::size_t worker, const std::stop_token& stop);

    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::condition_variable idle_;
    Batch* batch_ = nullptr;
    // Helpers currently working on the batch.
    std::size_t active_ = 0;
    std::vector<std::jthread> helpers_;
};

} // namespace specan
