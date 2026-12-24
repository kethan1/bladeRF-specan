#include "dsp/detector.hpp"

#include <algorithm>
#include <cassert>

#include "dsp/kernels.hpp"

namespace specan {

void Detector::add(std::span<const float> power) {
    assert(power.size() == sum_.size());
    kernels::accumulate(power, power, sum_, peak_);
    ++frames_;
}

void Detector::merge(const Detector& other) {
    assert(other.sum_.size() == sum_.size());
    kernels::accumulate(other.sum_, other.peak_, sum_, peak_);
    frames_ += other.frames_;
}

void Detector::reset() {
    std::ranges::fill(sum_, 0.0F);
    std::ranges::fill(peak_, 0.0F);
    frames_ = 0;
}

void Detector::read(std::span<float> mean, std::span<float> peak) const {
    assert(mean.size() == sum_.size() && peak.size() == peak_.size());
    const auto half = static_cast<std::ptrdiff_t>(sum_.size() / 2);
    std::ranges::rotate_copy(sum_, sum_.begin() + half, mean.begin());
    std::ranges::rotate_copy(peak_, peak_.begin() + half, peak.begin());

    const float scale = 1.0F / static_cast<float>(std::max(frames_, 1U));
    for (float& value : mean) {
        value *= scale;
    }
}

}  // namespace specan
