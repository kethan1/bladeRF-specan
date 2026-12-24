#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "engine/output.hpp"

namespace specan {

enum class TraceKind { live, average, max_hold, min_hold };

inline constexpr std::array TRACE_KINDS = {TraceKind::live, TraceKind::average, TraceKind::max_hold,
                                           TraceKind::min_hold};

std::string_view name(TraceKind kind);

// Which of the powers seen during a spectrum the traces show.
enum class TraceDetector { average, peak };

// Frequencies of evenly spaced bins.
struct Grid {
    double start = 0.0;
    double bin_width = 1.0;
    std::size_t bins = 0;

    [[nodiscard]] double frequency(std::size_t bin) const {
        return start + static_cast<double>(bin) * bin_width;
    }

    [[nodiscard]] std::optional<std::size_t> nearest(double hz) const;

    // First and last bin centerd at or after `from` and before `to`, half open.
    [[nodiscard]] std::pair<std::size_t, std::size_t> bins_between(double from, double to) const;

    bool operator==(const Grid&) const = default;
};

// Views of the measured spectra that evolve differently over time.
class Traces {
  public:
    void update(const Spectrum& spectrum);

    // Starts averaging and holding afresh.
    void clear();

    [[nodiscard]] TraceDetector detector() const {
        return detector_;
    }
    void set_detector(TraceDetector detector);

    bool& visible(TraceKind kind) {
        return visible_[index(kind)];
    }
    [[nodiscard]] bool visible(TraceKind kind) const {
        return visible_[index(kind)];
    }

    [[nodiscard]] const Grid& grid() const {
        return grid_;
    }
    [[nodiscard]] std::span<const float> levels(TraceKind kind) const {
        return levels_[index(kind)];
    }

    // The trace that markers follow.
    [[nodiscard]] std::span<const float> primary() const;
    [[nodiscard]] std::optional<float> level_at(double hz) const;

  private:
    static constexpr std::size_t index(TraceKind kind) {
        return static_cast<std::size_t>(kind);
    }

    TraceDetector detector_ = TraceDetector::average;
    std::array<bool, TRACE_KINDS.size()> visible_ = {true, false, false, false};
    Grid grid_;
    std::array<std::vector<float>, TRACE_KINDS.size()> levels_;
    // The average trace in linear power.
    std::vector<float> average_;
};

} // namespace specan
