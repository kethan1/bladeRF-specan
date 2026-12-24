#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <optional>

#include "dsp/window.hpp"
#include "radio/radio.hpp"

namespace specan {

// How much consecutive spectra share of the signal.
enum class Overlap { none, half, three_quarters };

inline constexpr std::array OVERLAPS = {Overlap::none, Overlap::half, Overlap::three_quarters};

constexpr int percent(Overlap overlap) {
    constexpr std::array PERCENT = {0, 50, 75};
    return PERCENT[static_cast<std::size_t>(overlap)];
}

// What to measure. The engine decides how, see `Plan`.
struct Settings {
    Span span = Span::around(100e6, 50e6);
    // Resolution bandwidth in hertz, or fine enough to fill a display.
    std::optional<double> resolution;
    Window window = Window::hann;
    SampleFormat format = SampleFormat::sc16_q11;
    Gain gain = 30;
    bool hide_dc = true;

    // Signal time condensed into one spectrum in real-time mode.
    std::chrono::milliseconds interval{16};
    Overlap overlap = Overlap::half;
    // Also produce a density map in real-time mode.
    bool density = true;

    // Spectra measured per hop in sweep mode.
    int dwell = 1;
    // Time to discard after each retune while the synthesizer settles.
    std::chrono::microseconds settle{300};

    bool operator==(const Settings&) const = default;

    [[nodiscard]] bool differs_only_in_gain_from(Settings other) const {
        other.gain = gain;
        return *this == other;
    }
};

} // namespace specan
