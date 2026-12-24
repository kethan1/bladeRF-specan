#include "radio/radio.hpp"

#include <algorithm>
#include <bit>

namespace specan {

std::uint32_t Capabilities::max_sample_rate(SampleFormat format) const {
    return format == SampleFormat::kSc8Q7 ? narrow_sample_rate.value_or(wide_sample_rate)
                                          : wide_sample_rate;
}

double Capabilities::usable_bandwidth(std::uint32_t sample_rate) const {
    const double rate = sample_rate;
    return sample_rate > native_sample_rate ? 0.8 * rate : std::min(0.9 * rate, bandwidth);
}

std::size_t RxConfig::samples_per_block() const {
    constexpr std::size_t kBlocksPerSecond = 2000;
    return std::clamp<std::size_t>(std::bit_ceil(sample_rate / kBlocksPerSecond), 1024, 65536);
}

}  // namespace specan
