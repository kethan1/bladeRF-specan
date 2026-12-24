#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include "specan/core/spectrum/spectrum_consumer.hpp"

namespace specan::test {

// Bins that were never measured are infinitely low.
struct Sweep {
    std::shared_ptr<const SpectrumLayout> layout;
    std::vector<double> levels_db;

    [[nodiscard]] double frequency(std::size_t bin) const {
        return layout->frequency_at(static_cast<double>(bin));
    }
    [[nodiscard]] std::size_t strongest_bin() const {
        return static_cast<std::size_t>(std::ranges::max_element(levels_db) - levels_db.begin());
    }
    [[nodiscard]] bool is_complete() const {
        return std::ranges::all_of(levels_db, [](double level) { return std::isfinite(level); });
    }
};

// Hands sweeps over to the thread of a test.
class SweepCollector final : public SpectrumConsumer {
  public:
    void begin(std::shared_ptr<const SpectrumLayout> layout) override {
        power_.assign(layout->bin_count, 0.0F);
        layout_ = std::move(layout);
    }

    void update(std::uint32_t first_bin, std::span<const float> power) override {
        std::ranges::copy(power, power_.begin() + first_bin);
    }

    void end_sweep(TimePoint /*time*/) override {
        Sweep sweep{layout_, {}};
        for (const float power : power_) {
            sweep.levels_db.push_back(10.0 * std::log10(power));
        }
        const std::lock_guard lock(mutex_);
        if (sweeps_.size() < CAPACITY) {
            sweeps_.push_back(std::move(sweep));
            arrived_.notify_one();
        }
    }

    void flush(TimePoint /*time*/) override {
        const std::lock_guard lock(mutex_);
        ++flushes_;
        arrived_.notify_one();
    }

    [[nodiscard]] int flushes() const {
        const std::lock_guard lock(mutex_);
        return flushes_;
    }

    // The next sweep that meets a condition, or nothing if that takes too long.
    [[nodiscard]] std::optional<Sweep> next(const std::function<bool(const Sweep&)>& condition) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        std::unique_lock lock(mutex_);
        while (arrived_.wait_until(lock, deadline, [this] { return !sweeps_.empty(); })) {
            const Sweep sweep = std::move(sweeps_.front());
            sweeps_.pop_front();
            if (condition(sweep)) {
                return sweep;
            }
        }
        return std::nullopt;
    }
    // The next complete sweep that was made with this layout.
    [[nodiscard]] std::optional<Sweep>
    next_of(const std::shared_ptr<const SpectrumLayout>& layout) {
        return next(
            [&](const Sweep& sweep) { return sweep.layout == layout && sweep.is_complete(); });
    }

  private:
    // Keeps sweeps from piling up while a test is busy.
    static constexpr std::size_t CAPACITY = 64;

    std::shared_ptr<const SpectrumLayout> layout_;
    std::vector<float> power_;

    mutable std::mutex mutex_;
    std::condition_variable arrived_;
    std::deque<Sweep> sweeps_;
    int flushes_ = 0;
};

} // namespace specan::test
