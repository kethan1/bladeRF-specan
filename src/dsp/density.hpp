#pragma once

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace specan {

/// Counts of how often each power level occurred at each frequency.
///
/// Levels descend from 0 dBFS in steps of about 0.75 dB. They are read straight
/// off the exponent and top mantissa bits of the power, which is cheap enough to
/// do for every bin of every spectrum.
class Density {
public:
    static constexpr std::size_t kLevels = 256;
    static constexpr int kLevelsPerOctave = 4;
    static constexpr std::size_t kMaxColumns = 1024;

    explicit Density(std::size_t bins) : counts_(columns_for(bins) * kLevels) {}

    static std::size_t columns_for(std::size_t bins) { return std::min(bins, kMaxColumns); }

    static constexpr std::uint8_t level(float power) {
        constexpr int kDiscardedBits = 23 - std::countr_zero(unsigned{kLevelsPerOctave});
        constexpr auto kFullScale = std::bit_cast<std::int32_t>(1.0F);
        const std::int32_t below = std::max(kFullScale - std::bit_cast<std::int32_t>(power), 0);
        return static_cast<std::uint8_t>(
            std::min(below >> kDiscardedBits, std::int32_t{kLevels - 1}));
    }

    std::size_t columns() const { return counts_.size() / kLevels; }

    /// Counts for each column in ascending frequency, `kLevels` apiece.
    std::span<const std::uint32_t> counts() const { return counts_; }

    void clear() { std::ranges::fill(counts_, 0U); }

private:
    friend class DensityCounter;

    std::vector<std::uint32_t> counts_;
};

/// Collects the counts for a `Density`.
///
/// Its narrow counters keep the cells in use within the processor's cache.
class DensityCounter {
public:
    explicit DensityCounter(std::size_t bins);

    /// Counts a power spectrum in FFT order.
    void add(std::span<const float> power);

    /// Adds all counts to `density` and starts over.
    void move_into(Density& density);

private:
    void move_recent(Density& density);

    std::vector<std::uint16_t> recent_;
    std::vector<std::uint8_t> levels_;
    std::size_t bins_per_column_;
    /// Upper limit of any recent counter.
    std::size_t highest_ = 0;
    /// Counts moved out of the way before a recent counter could overflow.
    std::optional<Density> spilled_;
};

}  // namespace specan
