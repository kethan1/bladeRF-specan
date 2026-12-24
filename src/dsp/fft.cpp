#include "dsp/fft.hpp"

#include <fftw3.h>

#include <mutex>
#include <stdexcept>

namespace specan {
namespace {

/// Bounds the search for the fastest algorithm.
constexpr double kPlanningSeconds = 0.05;

/// Only executing plans is thread-safe in FFTW.
std::mutex& planner_mutex() {
    static std::mutex mutex;
    return mutex;
}

fftwf_complex* data(ComplexVector& values) {
    return reinterpret_cast<fftwf_complex*>(values.data());
}

}  // namespace

Fft::Fft(std::size_t size, Direction direction) {
    ComplexVector in(size);
    ComplexVector out(size);
    const int sign = direction == Direction::kForward ? FFTW_FORWARD : FFTW_BACKWARD;

    const std::lock_guard lock(planner_mutex());
    fftwf_set_timelimit(kPlanningSeconds);
    plan_ = fftwf_plan_dft_1d(static_cast<int>(size), data(in), data(out), sign,
                              FFTW_MEASURE | FFTW_DESTROY_INPUT);
    if (plan_ == nullptr) {
        throw std::runtime_error("FFTW could not plan a transform");
    }
}

Fft::~Fft() {
    const std::lock_guard lock(planner_mutex());
    fftwf_destroy_plan(plan_);
}

void Fft::execute(ComplexVector& in, ComplexVector& out) const {
    fftwf_execute_dft(plan_, data(in), data(out));
}

}  // namespace specan
