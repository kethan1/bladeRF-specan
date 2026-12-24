#pragma once

#include <algorithm>
#include <numeric>

namespace specan {

// A range of frequencies in hertz.
struct Span {
    double start = 0.0;
    double stop = 0.0;

    static constexpr Span around(double center, double width) {
        return {center - width / 2.0, center + width / 2.0};
    }

    [[nodiscard]] constexpr double center() const {
        return std::midpoint(start, stop);
    }
    [[nodiscard]] constexpr double width() const {
        return stop - start;
    }
    [[nodiscard]] constexpr bool contains(double hz) const {
        return start <= hz && hz <= stop;
    }

    // Shifts and, if necessary, shrinks the span to fit inside `bounds`.
    [[nodiscard]] constexpr Span fit(const Span& bounds) const {
        const double fitted = std::min(width(), bounds.width());
        const double from = std::clamp(start, bounds.start, bounds.stop - fitted);
        return {from, from + fitted};
    }

    bool operator==(const Span&) const = default;
};

} // namespace specan
