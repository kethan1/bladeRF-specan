#include "dsp/decibel.hpp"

#include <cassert>

#include "dsp/kernels.hpp"

namespace specan {

void to_decibels(std::span<float> power) {
    kernels::to_decibels(power);
}

void average_power(std::span<const float> levels, float weight, std::span<float> average) {
    assert(levels.size() == average.size());
    kernels::average_power(levels, weight, average);
}

void bridge(std::span<float> power, std::size_t center, std::size_t half_width) {
    if (center <= half_width || center + half_width + 1 >= power.size()) {
        return;
    }
    const std::size_t left = center - half_width - 1;
    const std::size_t right = center + half_width + 1;
    const float slope = (power[right] - power[left]) / static_cast<float>(right - left);
    for (std::size_t bin = left + 1; bin < right; ++bin) {
        power[bin] = power[left] + slope * static_cast<float>(bin - left);
    }
}

}  // namespace specan
