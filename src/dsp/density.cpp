#include "dsp/density.hpp"

#include <cassert>
#include <functional>
#include <limits>

#include "dsp/kernels.hpp"

namespace specan {
namespace {

constexpr std::size_t kRowPadding = 16;

}  // namespace

DensityCounter::DensityCounter(std::size_t bins)
    : columns_(Density::columns_for(bins)),
      bins_per_column_(bins / columns_),
      stride_(columns_ + kRowPadding),
      recent_(stride_ * Density::kLevels),
      levels_(bins) {}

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
    // The spectrum begins with the positive frequencies, the upper half of the
    // columns.
    const std::size_t half = columns_ / 2;
    count(levels_.data(), half, columns_);
    count(levels_.data() + levels_.size() / 2, 0, half);
}

void DensityCounter::count(const std::uint8_t* level, std::size_t first, std::size_t last) {
    for (std::uint16_t* column = &recent_[first]; column != &recent_[last]; ++column) {
        for (std::size_t bin = 0; bin < bins_per_column_; ++bin) {
            ++column[*level++ * stride_];
        }
    }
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
    for (std::size_t level = 0; level < Density::kLevels; ++level) {
        kernels::move_counts(std::span(recent_).subspan(level * stride_, columns_),
                             std::span(density.counts_).subspan(level * columns_, columns_));
    }
    highest_ = 0;
}

}  // namespace specan
