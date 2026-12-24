#pragma once

#include <chrono>
#include <vector>

#include "radio/wire.hpp"
#include "specan/core/dsp/segment_power.hpp"
#include "specan/core/dsp/window.hpp"
#include "specan/core/spectrum/frequency_range.hpp"

namespace specan {

// What to measure. The plan decides how.
struct SweepConfig {
    std::vector<FrequencyRange> ranges{{88'000'000, 108'000'000}};
    // The bins never get wider than this.
    double bin_width_hz = 25'000;
    // Signal time that goes into each result. Zero is as short as possible.
    std::chrono::microseconds dwell{0};
    WindowType window = WindowType::hann;
    Detector detector = Detector::average;
    SampleFormat format = SampleFormat::sc16_q11;
    // Whether to use a SpurFilter. Every other sweep moves the oscillator either way.
    bool reject_spurs = false;

    friend bool operator==(const SweepConfig&, const SweepConfig&) = default;
};

} // namespace specan
