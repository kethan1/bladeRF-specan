#pragma once

#include <cstdint>
#include <stdexcept>
#include <vector>

#include "engine/sweep_config.hpp"
#include "radio/radio.hpp"
#include "specan/core/spectrum/bin_map.hpp"
#include "specan/core/spectrum/spectrum_layout.hpp"

namespace specan {

struct Tuning {
    std::uint64_t center_hz = 0;
    std::vector<BinSlice> slices;
    // Bins that this position of the oscillator spoils. The next sweep has a clear view of them.
    std::vector<BinSlice> obscured;
    // Whether every band has been covered once more after this tuning.
    bool completes_sweep = false;
};

class PlanError : public std::invalid_argument {
  public:
    using std::invalid_argument::invalid_argument;
};

// Everything needed to receive a spectrum and to give each FFT bin a fixed index in it.
struct SweepPlan : SpectrumLayout {
    RxConfig rx;
    std::uint32_t fft_size = 0;
    WindowType window = WindowType::hann;
    Detector detector = Detector::average;

    // One or two consecutive sweeps, or a single tuning to listen to without gaps.
    std::vector<Tuning> tunings;
    // Samples to skip after each retune.
    std::uint64_t settle_samples = 0;
    // Samples to use from each tuning, or for each result in real time.
    std::uint64_t dwell_samples = 0;

    [[nodiscard]] bool is_realtime() const noexcept {
        return tunings.size() == 1;
    }
    [[nodiscard]] std::uint32_t segment_step() const noexcept {
        return fft_size / 2;
    }
    [[nodiscard]] std::uint64_t samples_per_tuning() const noexcept {
        return settle_samples + dwell_samples;
    }
    [[nodiscard]] std::size_t tunings_per_sweep() const noexcept;
    [[nodiscard]] double sweep_seconds() const noexcept;
};

// Listens in real time if the ranges fit into the bandwidth of the radio, and sweeps otherwise.
[[nodiscard]] SweepPlan make_sweep_plan(const SweepConfig& config, const RadioLimits& radio);

} // namespace specan
