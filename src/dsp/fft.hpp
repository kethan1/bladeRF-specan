#pragma once

#include <complex>
#include <cstddef>

#include "dsp/aligned.hpp"

struct fftwf_plan_s;

namespace specan {

using ComplexVector = AlignedVector<std::complex<float>>;

/// An FFT of a fixed size that any number of threads can execute at once.
class Fft {
public:
    enum class Direction { kForward, kBackward };

    /// Tries out algorithms for up to a second when a size is used for the first
    /// time, so this should not happen while samples are waiting.
    explicit Fft(std::size_t size, Direction direction = Direction::kForward);
    ~Fft();

    Fft(const Fft&) = delete;
    Fft& operator=(const Fft&) = delete;

    /// Overwrites `in` with scratch data.
    void execute(ComplexVector& in, ComplexVector& out) const;

private:
    fftwf_plan_s* plan_;
};

}  // namespace specan
