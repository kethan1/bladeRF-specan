#include "ui/traces.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "dsp/decibel.hpp"

namespace specan {
namespace {

/// Weight of a new spectrum in the average trace.
constexpr float kAverageWeight = 1.0F / 16.0F;

}  // namespace

std::string_view name(TraceKind kind) {
    switch (kind) {
        case TraceKind::kLive:
            return "Live";
        case TraceKind::kAverage:
            return "Average";
        case TraceKind::kMaxHold:
            return "Max hold";
        case TraceKind::kMinHold:
            return "Min hold";
    }
    std::unreachable();
}

std::optional<std::size_t> Grid::nearest(double hz) const {
    const double bin = std::round((hz - start) / bin_width);
    if (bin < 0.0 || bin >= static_cast<double>(bins)) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(bin);
}

std::pair<std::size_t, std::size_t> Grid::bins_between(double from, double to) const {
    const auto bin_after = [this](double hz) {
        const double bin = std::ceil((hz - start) / bin_width);
        return static_cast<std::size_t>(std::clamp(bin, 0.0, static_cast<double>(bins)));
    };
    const std::size_t last = bin_after(to);
    return {std::min(bin_after(from), last), last};
}

void Traces::update(const Spectrum& spectrum) {
    const Grid grid{spectrum.start, spectrum.bin_width, spectrum.mean.size()};
    if (grid != grid_) {
        grid_ = grid;
        clear();
    }
    const auto& source = detector_ == TraceDetector::kAverage ? spectrum.mean : spectrum.peak;
    auto& [live, average, max_hold, min_hold] = levels_;
    live = source;
    // Unlike std::max, fmax and fmin prefer numbers over NaN.
    std::ranges::transform(max_hold, source, max_hold.begin(),
                           [](float held, float level) { return std::fmax(held, level); });
    std::ranges::transform(min_hold, source, min_hold.begin(),
                           [](float held, float level) { return std::fmin(held, level); });
    if (spectrum.complete) {
        average_power(source, kAverageWeight, average_);
        average = average_;
        to_decibels(average);
    }
}

void Traces::clear() {
    constexpr float kNoLevel = std::numeric_limits<float>::quiet_NaN();
    for (auto& levels : levels_) {
        levels.assign(grid_.bins, kNoLevel);
    }
    average_.assign(grid_.bins, kNoLevel);
}

void Traces::set_detector(TraceDetector detector) {
    if (std::exchange(detector_, detector) != detector) {
        clear();
    }
}

std::span<const float> Traces::primary() const {
    const auto kind = std::ranges::find_if(kTraceKinds, [this](TraceKind k) { return visible(k); });
    return levels(kind == kTraceKinds.end() ? TraceKind::kLive : *kind);
}

std::optional<float> Traces::level_at(double hz) const {
    const auto bin = grid_.nearest(hz);
    if (!bin || std::isnan(primary()[*bin])) {
        return std::nullopt;
    }
    return primary()[*bin];
}

}  // namespace specan
