#pragma once

#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace specan {

// Hands out objects that return to it once their last user lets go of them.
template <typename T> class Recycler {
  public:
    // An object that is not in use, or null.
    std::unique_ptr<T> take() {
        const std::lock_guard lock(shelf_->mutex);
        if (shelf_->unused.empty()) {
            return nullptr;
        }
        auto object = std::move(shelf_->unused.back());
        shelf_->unused.pop_back();
        return object;
    }

    // Shares an object that will be available again afterwards.
    std::shared_ptr<T> lend(std::unique_ptr<T> object) {
        return {object.release(),
                [shelf = shelf_](T* returned) { shelf->put(std::unique_ptr<T>(returned)); }};
    }

    void add(std::unique_ptr<T> object) {
        shelf_->put(std::move(object));
    }

  private:
    struct Shelf {
        void put(std::unique_ptr<T> object) {
            const std::lock_guard lock(mutex);
            unused.push_back(std::move(object));
        }

        std::mutex mutex;
        std::vector<std::unique_ptr<T>> unused;
    };

    std::shared_ptr<Shelf> shelf_ = std::make_shared<Shelf>();
};

} // namespace specan
