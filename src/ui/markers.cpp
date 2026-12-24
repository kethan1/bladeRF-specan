#include "ui/markers.hpp"

#include <cmath>
#include <limits>
#include <optional>

namespace specan {
namespace {

/// Drop that separates two peaks, in decibels.
constexpr float kExcursion = 10.0F;

/// Walks away from `bin` to the first peak that rises and falls by the excursion.
std::optional<std::size_t> next_peak(std::span<const float> levels, std::size_t bin,
                                     Markers::Direction direction) {
    float valley = std::numeric_limits<float>::infinity();
    std::optional<std::size_t> peak;
    // Stepping below zero wraps around and ends the loop as well.
    const std::size_t step = direction == Markers::Direction::kHigher ? 1 : -std::size_t{1};
    for (; bin < levels.size(); bin += step) {
        const float level = levels[bin];
        if (!peak) {
            if (level >= valley + kExcursion) {
                peak = bin;
            } else {
                valley = std::fmin(valley, level);
            }
        } else if (level > levels[*peak]) {
            peak = bin;
        } else if (level <= levels[*peak] - kExcursion) {
            break;
        }
    }
    return peak;
}

}  // namespace

void Markers::clear() {
    frequencies_.clear();
    active_ = 0;
}

void Markers::add(double hz) {
    if (frequencies_.size() < kMax) {
        active_ = frequencies_.size();
        frequencies_.push_back(hz);
    }
}

void Markers::place(double hz) {
    if (frequencies_.empty()) {
        add(hz);
    } else {
        frequencies_[active_] = hz;
    }
}

void Markers::place_on_peak(const Traces& traces, double from, double to) {
    const auto levels = traces.primary();
    const auto [first, last] = traces.grid().bins_between(from, to);
    std::optional<std::size_t> strongest;
    for (std::size_t bin = first; bin < last; ++bin) {
        const float highest =
            strongest ? levels[*strongest] : -std::numeric_limits<float>::infinity();
        if (levels[bin] > highest) {
            strongest = bin;
        }
    }
    if (strongest) {
        place(traces.grid().frequency(*strongest));
    }
}

void Markers::step(const Traces& traces, Direction direction) {
    if (frequencies_.empty()) {
        return;
    }
    const auto from = traces.grid().nearest(frequencies_[active_]);
    if (!from) {
        return;
    }
    if (const auto peak = next_peak(traces.primary(), *from, direction)) {
        place(traces.grid().frequency(*peak));
    }
}

}  // namespace specan
