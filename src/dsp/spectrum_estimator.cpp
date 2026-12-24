#include "dsp/spectrum_estimator.hpp"

#include <cassert>
#include <utility>

#include "dsp/kernels.hpp"

namespace specan {

SpectrumEstimator::SpectrumEstimator(std::size_t size, Window window, float full_scale)
    : fft_(std::make_shared<const Fft>(size)), frame_(size), spectrum_(size), power_(size) {
    auto coefficients = window_coefficients(window, size);
    for (float& coefficient : coefficients) {
        coefficient /= full_scale;
    }
    window_ = std::make_shared<const AlignedVector<float>>(std::move(coefficients));
}

template <typename T>
void SpectrumEstimator::load(std::size_t position, std::span<const Iq<T>> samples) {
    assert(position + samples.size() <= size());
    const auto window = std::span(*window_).subspan(position, samples.size());
    kernels::apply_window(samples, window, std::span(frame_).subspan(position, samples.size()));
}

template void SpectrumEstimator::load(std::size_t, std::span<const Iq<std::int8_t>>);
template void SpectrumEstimator::load(std::size_t, std::span<const Iq<std::int16_t>>);

std::span<const float> SpectrumEstimator::estimate() {
    fft_->execute(frame_, spectrum_);
    kernels::squared_magnitude(spectrum_, power_);
    return power_;
}

}  // namespace specan
