#pragma once

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace specan {

// Counts of how often each power level occurred at each frequency.
//
// Levels descend from 0 dBFS in steps of about 0.75 dB. They are read straight off the exponent and
// top mantissa bits of the power, which is cheap enough to do for every bin of every spectrum.
class Density {
  public:
    static constexpr std::size_t LEVELS = 256;
    static constexpr int LEVELS_PER_OCTAVE = 4;
    static constexpr std::size_t MAX_COLUMNS = 1024;

    explicit Density(std::size_t bins) : counts_(columns_for(bins) * LEVELS) {}

    static std::size_t columns_for(std::size_t bins) {
        return std::min(bins, MAX_COLUMNS);
    }

    static constexpr std::uint8_t level(float power) {
        constexpr int DISCARDED_BITS = 23 - std::countr_zero(unsigned{LEVELS_PER_OCTAVE});
        constexpr auto FULL_SCALE = std::bit_cast<std::int32_t>(1.0F);
        const std::int32_t below = std::max(FULL_SCALE - std::bit_cast<std::int32_t>(power), 0);
        return static_cast<std::uint8_t>(
            std::min(below >> DISCARDED_BITS, std::int32_t{LEVELS - 1}));
    }

    [[nodiscard]] std::size_t columns() const {
        return counts_.size() / LEVELS;
    }

    // Counts for all columns in ascending frequency, repeated for every level.
    [[nodiscard]] std::span<const std::uint32_t> counts() const {
        return counts_;
    }

    void clear() {
        std::ranges::fill(counts_, 0U);
    }

  private:
    friend class DensityCounter;

    std::vector<std::uint32_t> counts_;
};

// Collects the counts for a `Density`.
//
// This is the most demanding part of the analysis for the memory. Narrow counters and rows that are
// a little longer than necessary, so that they do not compete for the same lines, keep the cells in
// use within the processor's cache.
class DensityCounter {
  public:
    explicit DensityCounter(std::size_t bins);

    // Counts a power spectrum in FFT order.
    void add(std::span<const float> power);

    // Adds all counts to `density` and starts over.
    void move_into(Density& density);

  private:
    // Counts consecutive bins into the columns from `first` to before `last`.
    void count(const std::uint8_t* level, std::size_t first, std::size_t last);
    void move_recent(Density& density);

    std::size_t columns_;
    std::size_t bins_per_column_;
    std::size_t stride_;
    // Rows of counters for all columns, one for every level.
    std::vector<std::uint16_t> recent_;
    std::vector<std::uint8_t> levels_;
    // Upper limit of any recent counter.
    std::size_t highest_ = 0;
    // Counts moved out of the way before a recent counter could overflow.
    std::optional<Density> spilled_;
};

} // namespace specan
