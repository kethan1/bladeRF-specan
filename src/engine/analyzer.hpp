#pragma once

#include <complex>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "engine/history.hpp"
#include "engine/sweep_plan.hpp"
#include "engine/task_pool.hpp"
#include "specan/core/dsp/segment_power.hpp"
#include "specan/core/dsp/windowed_fft.hpp"

namespace specan {

// Some half-overlapped segments of a run.
struct Stretch {
    const History::Run* run;
    std::uint64_t start;
    std::uint64_t segments;
};

struct Estimate {
    SegmentPower power;
    SignalLevel level;
};

// Estimates the spectra of many stretches of signal on several threads.
class Analyzer {
  public:
    // Finding the fastest FFT can take a second.
    Analyzer(const SweepPlan& plan, TaskPool& pool);

    // The most stretches that can be measured at once.
    [[nodiscard]] std::size_t capacity() const noexcept {
        return estimates_.size();
    }

    // Returns one estimate per stretch, valid until the next call. The DC offset is measured for
    // each stretch by itself unless it is given.
    [[nodiscard]] std::span<const Estimate>
    measure(std::span<const Stretch> stretches,
            std::optional<std::complex<float>> dc_offset = std::nullopt);

  private:
    void measure(const Stretch& stretch, std::optional<std::complex<float>> dc_offset,
                 WindowedFft& fft, Estimate& estimate) const;

    std::uint64_t segment_step_;
    TaskPool& pool_;
    // One per worker.
    std::vector<WindowedFft> ffts_;
    std::vector<Estimate> estimates_;
};

} // namespace specan
