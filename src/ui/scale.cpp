#include "ui/scale.hpp"

#include <algorithm>
#include <cmath>

namespace specan {
namespace {

/// Smallest of 1, 2 and 5 times a power of ten that is at least `minimum`.
double round_step(double minimum) {
    const double magnitude = std::pow(10.0, std::floor(std::log10(minimum)));
    for (const double factor : {1.0, 2.0, 5.0}) {
        if (factor * magnitude >= minimum) {
            return factor * magnitude;
        }
    }
    return 10.0 * magnitude;
}

}  // namespace

std::optional<Levels> Levels::fitting(std::span<const float> levels) {
    if (levels.empty() || std::ranges::any_of(levels, [](float l) { return std::isnan(l); })) {
        return std::nullopt;
    }
    std::vector<float> sorted(levels.begin(), levels.end());
    const auto median = sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2);
    std::ranges::nth_element(sorted, median);

    const float bottom = std::floor((*median - 10.0F) / 10.0F) * 10.0F;
    const float top = std::ceil((std::ranges::max(levels) + 5.0F) / 10.0F) * 10.0F;
    return Levels{top, std::max(top - bottom, 40.0F)};
}

Scale::Ticks Scale::ticks(float spacing) const {
    const double step = round_step(std::abs(per_pixel()) * static_cast<double>(spacing));
    const auto [low, high] = std::minmax(from_, to_);
    Ticks ticks{step, {}};
    for (double index = std::ceil(low / step); index <= std::floor(high / step); ++index) {
        ticks.values.push_back(index * step);
    }
    return ticks;
}

}  // namespace specan
