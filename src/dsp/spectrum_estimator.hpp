#pragma once

#include <complex>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "dsp/aligned.hpp"
#include "dsp/iq.hpp"
#include "dsp/window.hpp"

namespace specan {

/// Computes windowed power spectra of a fixed size.
///
/// Power is linear and normalised so that a full-scale tone reads 1.0. Spectra
/// are in FFT order, starting at DC. Copies share the read-only tables, so every
/// thread can have its own.
class SpectrumEstimator {
public:
    /// `full_scale` is the largest magnitude a sample component can take.
    SpectrumEstimator(std::size_t size, Window window, float full_scale);

    std::size_t size() const { return frame_.size(); }

    /// Provides the samples of a frame from `position` on.
    template <typename T>
    void load(std::size_t position, std::span<const Iq<T>> samples);

    /// Power spectrum of the loaded frame, valid until the next call.
    std::span<const float> estimate();

private:
    class Transform;

    std::shared_ptr<const Transform> transform_;
    std::shared_ptr<const AlignedVector<float>> window_;
    AlignedVector<std::complex<float>> frame_;
    AlignedVector<std::complex<float>> spectrum_;
    AlignedVector<float> power_;
};

}  // namespace specan
