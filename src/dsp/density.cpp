#include "dsp/density.hpp"

#include <cassert>
#include <functional>
#include <limits>

#include "dsp/kernels.hpp"

namespace specan {

DensityCounter::DensityCounter(std::size_t bins)
    : recent_(Density::columns_for(bins) * Density::kLevels),
      levels_(bins),
      bins_per_column_(bins / Density::columns_for(bins)) {}

void DensityCounter::add(std::span<const float> power) {
    assert(power.size() == levels_.size());
    if (highest_ + bins_per_column_ > std::numeric_limits<std::uint16_t>::max()) {
        if (!spilled_) {
            spilled_.emplace(levels_.size());
        }
        move_recent(*spilled_);
    }
    highest_ += bins_per_column_;

    kernels::find_density_levels(power, levels_);
    const std::size_t half = levels_.size() / 2;
    std::uint16_t* column = recent_.data();
    const auto count = [&](std::span<const std::uint8_t> levels) {
        for (std::size_t first = 0; first < levels.size(); first += bins_per_column_) {
            for (std::size_t bin = first; bin < first + bins_per_column_; ++bin) {
                ++column[levels[bin]];
            }
            column += Density::kLevels;
        }
    };
    const std::span<const std::uint8_t> levels = levels_;
    count(levels.subspan(half));
    count(levels.first(half));
}

void DensityCounter::move_into(Density& density) {
    move_recent(density);
    if (spilled_) {
        std::ranges::transform(density.counts_, spilled_->counts_, density.counts_.begin(),
                               std::plus{});
        spilled_.reset();
    }
}

void DensityCounter::move_recent(Density& density) {
    kernels::move_counts(recent_, density.counts_);
    highest_ = 0;
}

}  // namespace specan
