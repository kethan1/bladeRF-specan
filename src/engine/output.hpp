#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "dsp/density.hpp"
#include "engine/plan.hpp"
#include "radio/channel.hpp"
#include "radio/radio.hpp"
#include "radio/recycler.hpp"

namespace specan {

// A density and the frequencies it spans, which exceed the visible ones.
struct DensityMap {
    Density density;
    double start = 0.0;
    double width = 0.0;
    // Total count in each column.
    std::uint32_t samples_per_column = 0;
};

// One measurement of the span, in dBFS.
struct Spectrum {
    // Frequency of the first bin.
    double start = 0.0;
    double bin_width = 0.0;
    // Average power. Bins a sweep has yet to reach are NaN.
    std::vector<float> mean;
    // Highest power.
    std::vector<float> peak;
    std::optional<DensityMap> density;
    // False for intermediate results of a slow sweep.
    bool complete = false;

    [[nodiscard]] double frequency(std::size_t bin) const {
        return start + static_cast<double>(bin) * bin_width;
    }
    [[nodiscard]] double stop() const {
        return frequency(mean.empty() ? 0 : mean.size() - 1);
    }
};

struct Performance {
    // Share of the signal that made it into a spectrum.
    double coverage = 0.0;
    // Share of time spent processing. Samples are lost when it reaches one.
    double load = 0.0;
    double spectra_per_second = 0.0;
};

struct Status {
    struct Connecting {};
    // Calibrating the synthesizer for the hops of a sweep.
    struct Preparing {
        std::size_t done;
        std::size_t total;
    };
    struct Running {};
    struct Failed {
        std::string reason;
    };

    std::variant<Connecting, Preparing, Running, Failed> state;
    std::optional<Capabilities> radio;
    std::optional<Plan> plan;
    // Unknown until a measurement has run for a moment.
    std::optional<Performance> performance;
};

using Notify = std::function<void()>;

// Status written by the engine and read by the application.
class StatusBoard {
  public:
    [[nodiscard]] Status read() const {
        const std::lock_guard lock(mutex_);
        return status_;
    }

    void update(const std::function<void(Status&)>& change) {
        const std::lock_guard lock(mutex_);
        change(status_);
    }

  private:
    mutable std::mutex mutex_;
    Status status_;
};

// Delivers spectra to the application, reusing the ones it is done with.
class Publisher {
  public:
    using Spectra = Channel<std::shared_ptr<const Spectrum>>;

    explicit Publisher(Notify notify) : notify_(std::move(notify)) {}

    // Drops the spectrum if the application has not kept up.
    void publish(const std::function<void(Spectrum&)>& write);

    Spectra& spectra() {
        return spectra_;
    }

  private:
    // Covers a display that stalls for a moment.
    static constexpr std::size_t QUEUE = 32;

    Notify notify_;
    Recycler<Spectrum> unused_;
    Spectra spectra_{QUEUE};
};

// Measures performance and reports it twice per second.
class Meter {
  public:
    explicit Meter(StatusBoard& board) : board_(board) {}

    void count_spectrum() {
        ++spectra_;
    }

    // Records how much signal there was, and how much of it was lost.
    void count_signal(std::uint64_t expected, std::uint64_t lost) {
        expected_ += expected;
        lost_ += lost;
    }

    void count_work(std::chrono::steady_clock::time_point started);

  private:
    using Clock = std::chrono::steady_clock;

    StatusBoard& board_;
    Clock::time_point since_ = Clock::now();
    Clock::duration busy_{};
    std::uint64_t spectra_ = 0;
    std::uint64_t expected_ = 0;
    std::uint64_t lost_ = 0;
};

} // namespace specan
