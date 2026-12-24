#include "dsp/spectrum_estimator.hpp"

#include <fftw3.h>

#include <cassert>
#include <mutex>
#include <stdexcept>

#include "dsp/kernels.hpp"

namespace specan {

/// A forward FFT that any number of threads can execute at the same time.
class SpectrumEstimator::Transform {
public:
    explicit Transform(std::size_t size) {
        AlignedVector<std::complex<float>> in(size);
        AlignedVector<std::complex<float>> out(size);

        const std::lock_guard lock(planner_mutex());
        fftwf_set_timelimit(kPlanningSeconds);
        plan_ = fftwf_plan_dft_1d(static_cast<int>(size), data(in), data(out), FFTW_FORWARD,
                                  FFTW_MEASURE | FFTW_DESTROY_INPUT);
        if (plan_ == nullptr) {
            throw std::runtime_error("FFTW could not plan a transform");
        }
    }

    ~Transform() {
        const std::lock_guard lock(planner_mutex());
        fftwf_destroy_plan(plan_);
    }

    Transform(const Transform&) = delete;
    Transform& operator=(const Transform&) = delete;

    void execute(AlignedVector<std::complex<float>>& in,
                 AlignedVector<std::complex<float>>& out) const {
        fftwf_execute_dft(plan_, data(in), data(out));
    }

private:
    static constexpr double kPlanningSeconds = 0.05;

    static fftwf_complex* data(AlignedVector<std::complex<float>>& values) {
        return reinterpret_cast<fftwf_complex*>(values.data());
    }

    /// Only executing plans is thread-safe in FFTW.
    static std::mutex& planner_mutex() {
        static std::mutex mutex;
        return mutex;
    }

    fftwf_plan plan_;
};

SpectrumEstimator::SpectrumEstimator(std::size_t size, Window window, float full_scale)
    : transform_(std::make_shared<Transform>(size)), frame_(size), spectrum_(size), power_(size) {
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
    transform_->execute(frame_, spectrum_);
    kernels::squared_magnitude(spectrum_, power_);
    return power_;
}

}  // namespace specan
