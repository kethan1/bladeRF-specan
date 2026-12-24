#include "ui/traces.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "dsp/decibel.hpp"

namespace specan {
namespace {

// Weight of a new spectrum in the average trace.
constexpr float AVERAGE_WEIGHT = 1.0F / 16.0F;

} // namespace

std::string_view name(TraceKind kind) {
    switch (kind) {
    case TraceKind::live:
        return "Live";
    case TraceKind::average:
        return "Average";
    case TraceKind::max_hold:
        return "Max hold";
    case TraceKind::min_hold:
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
    const auto& source = detector_ == TraceDetector::average ? spectrum.mean : spectrum.peak;
    auto& [live, average, max_hold, min_hold] = levels_;
    live = source;
    // Unlike std::max, fmax and fmin prefer numbers over NaN.
    std::ranges::transform(max_hold, source, max_hold.begin(),
                           [](float held, float level) { return std::fmax(held, level); });
    std::ranges::transform(min_hold, source, min_hold.begin(),
                           [](float held, float level) { return std::fmin(held, level); });
    if (spectrum.complete) {
        average_power(source, AVERAGE_WEIGHT, average_);
        average = average_;
        to_decibels(average);
    }
}

void Traces::clear() {
    constexpr float NO_LEVEL = std::numeric_limits<float>::quiet_NaN();
    for (auto& levels : levels_) {
        levels.assign(grid_.bins, NO_LEVEL);
    }
    average_.assign(grid_.bins, NO_LEVEL);
}

void Traces::set_detector(TraceDetector detector) {
    if (std::exchange(detector_, detector) != detector) {
        clear();
    }
}

std::span<const float> Traces::primary() const {
    const auto kind = std::ranges::find_if(TRACE_KINDS, [this](TraceKind k) { return visible(k); });
    return levels(kind == TRACE_KINDS.end() ? TraceKind::live : *kind);
}

std::optional<float> Traces::level_at(double hz) const {
    const auto bin = grid_.nearest(hz);
    if (!bin || std::isnan(primary()[*bin])) {
        return std::nullopt;
    }
    return primary()[*bin];
}

} // namespace specan
