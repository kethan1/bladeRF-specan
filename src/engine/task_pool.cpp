#include "engine/task_pool.hpp"

#include <algorithm>

namespace specan {

TaskPool::TaskPool(std::size_t workers) {
    for (std::size_t worker = 1; worker < std::max<std::size_t>(workers, 1); ++worker) {
        helpers_.emplace_back([this, worker](const std::stop_token& stop) { help(worker, stop); });
    }
}

TaskPool::~TaskPool() {
    helpers_.clear();
}

void TaskPool::run(std::size_t count, const Task& task) {
    Batch batch{task, count};
    if (count > 1) {
        {
            const std::lock_guard lock(mutex_);
            batch_ = &batch;
        }
        wake_.notify_all();
    }
    batch.work(0);

    std::unique_lock lock(mutex_);
    batch_ = nullptr;
    idle_.wait(lock, [this] { return active_ == 0; });
}

void TaskPool::Batch::work(std::size_t worker) {
    for (std::size_t index = next++; index < count; index = next++) {
        task(worker, index);
    }
}

void TaskPool::help(std::size_t worker, const std::stop_token& stop) {
    std::unique_lock lock(mutex_);
    while (wake_.wait(lock, stop,
                      [this] { return batch_ != nullptr && batch_->next < batch_->count; })) {
        Batch& batch = *batch_;
        ++active_;
        lock.unlock();
        batch.work(worker);
        lock.lock();
        if (--active_ == 0) {
            idle_.notify_one();
        }
    }
}

}  // namespace specan
