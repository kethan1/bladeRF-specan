#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <optional>

#include "dsp/window.hpp"
#include "radio/radio.hpp"

namespace specan {

/// How much consecutive spectra share of the signal.
enum class Overlap { kNone, kHalf, kThreeQuarters };

inline constexpr std::array kOverlaps = {Overlap::kNone, Overlap::kHalf, Overlap::kThreeQuarters};

constexpr int percent(Overlap overlap) {
    constexpr std::array kPercent = {0, 50, 75};
    return kPercent[static_cast<std::size_t>(overlap)];
}

/// What to measure. The engine decides how, see `Plan`.
struct Settings {
    Span span = Span::around(100e6, 50e6);
    /// Resolution bandwidth in hertz, or fine enough to fill a display.
    std::optional<double> resolution;
    Window window = Window::kHann;
    SampleFormat format = SampleFormat::kSc16Q11;
    Gain gain = 30;
    bool hide_dc = true;

    /// Signal time condensed into one spectrum in real-time mode.
    std::chrono::milliseconds interval{16};
    Overlap overlap = Overlap::kHalf;
    /// Also produce a density map in real-time mode.
    bool density = true;

    /// Spectra measured per hop in sweep mode.
    int dwell = 1;
    /// Time to discard after each retune while the synthesiser settles.
    std::chrono::microseconds settle{300};

    bool operator==(const Settings&) const = default;

    bool differs_only_in_gain_from(Settings other) const {
        other.gain = gain;
        return *this == other;
    }
};

}  // namespace specan
