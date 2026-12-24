#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include "ui/traces.hpp"

namespace specan {

// Frequencies the user takes an interest in. The first one is the reference the others are compared
// to.
class Markers {
  public:
    enum class Direction { lower, higher };

    static constexpr std::size_t MAX = 6;

    [[nodiscard]] std::span<const double> frequencies() const {
        return frequencies_;
    }
    [[nodiscard]] std::size_t active() const {
        return active_;
    }
    void activate(std::size_t index) {
        active_ = index;
    }
    void clear();

    // Adds a marker and makes it the active one.
    void add(double hz);

    // Moves the active marker, adding one if there is none.
    void place(double hz);

    // Places the active marker on the strongest signal in a frequency range.
    void place_on_peak(const Traces& traces, double from, double to);

    // Moves the active marker to the neighbouring signal.
    void step(const Traces& traces, Direction direction);

  private:
    std::vector<double> frequencies_;
    std::size_t active_ = 0;
};

} // namespace specan
