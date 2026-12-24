#include "dsp/kernels.hpp"

#include <cstddef>

#include "dsp/decibel.hpp"
#include "dsp/density.hpp"

// Sanitizers cannot run the resolvers that select a clone.
#if defined(__x86_64__) && defined(__ELF__) && !defined(__SANITIZE_ADDRESS__) &&                   \
    !defined(__SANITIZE_THREAD__)
#define SPECAN_MULTIVERSION __attribute__((target_clones("default", "arch=x86-64-v3")))
#else
#define SPECAN_MULTIVERSION
#endif

namespace specan::kernels {

namespace {

// Spans may overlap as far as the compiler knows. It only believes otherwise when restricted
// pointers are parameters, hence the separate function.
template <typename T>
[[gnu::always_inline]] inline void multiply(const Iq<T>* __restrict samples,
                                            const float* __restrict window, float* __restrict frame,
                                            std::size_t size) {
    for (std::size_t n = 0; n < size; ++n) {
        frame[2 * n] = static_cast<float>(samples[n].i) * window[n];
        frame[2 * n + 1] = static_cast<float>(samples[n].q) * window[n];
    }
}

} // namespace

SPECAN_MULTIVERSION
void apply_window(std::span<const Iq<std::int8_t>> samples, std::span<const float> window,
                  std::span<std::complex<float>> frame) {
    multiply(samples.data(), window.data(), reinterpret_cast<float*>(frame.data()), samples.size());
}

SPECAN_MULTIVERSION
void apply_window(std::span<const Iq<std::int16_t>> samples, std::span<const float> window,
                  std::span<std::complex<float>> frame) {
    multiply(samples.data(), window.data(), reinterpret_cast<float*>(frame.data()), samples.size());
}

SPECAN_MULTIVERSION
void squared_magnitude(std::span<const std::complex<float>> spectrum, std::span<float> power) {
    const auto* __restrict in = reinterpret_cast<const float*>(spectrum.data());
    float* __restrict out = power.data();
    for (std::size_t n = 0; n < power.size(); ++n) {
        out[n] = in[2 * n] * in[2 * n] + in[2 * n + 1] * in[2 * n + 1];
    }
}

SPECAN_MULTIVERSION
void accumulate(std::span<const float> more, std::span<const float> peaks, std::span<float> sum,
                std::span<float> peak) {
    float* __restrict s = sum.data();
    float* __restrict p = peak.data();
    for (std::size_t n = 0; n < sum.size(); ++n) {
        s[n] += more[n];
        p[n] = peaks[n] > p[n] ? peaks[n] : p[n];
    }
}

SPECAN_MULTIVERSION
void find_density_levels(std::span<const float> power, std::span<std::uint8_t> levels) {
    const float* __restrict in = power.data();
    std::uint8_t* __restrict out = levels.data();
    for (std::size_t n = 0; n < power.size(); ++n) {
        out[n] = Density::level(in[n]);
    }
}

SPECAN_MULTIVERSION
void move_counts(std::span<std::uint16_t> from, std::span<std::uint32_t> to) {
    std::uint16_t* __restrict in = from.data();
    std::uint32_t* __restrict out = to.data();
    for (std::size_t n = 0; n < from.size(); ++n) {
        out[n] += in[n];
        in[n] = 0;
    }
}

SPECAN_MULTIVERSION
void to_decibels(std::span<float> power) {
    for (float& value : power) {
        value = decibels(value);
    }
}

SPECAN_MULTIVERSION
void average_power(std::span<const float> levels, float weight, std::span<float> average) {
    const float* __restrict in = levels.data();
    float* __restrict out = average.data();
    for (std::size_t n = 0; n < average.size(); ++n) {
        const float current = power_ratio(in[n]);
        const float blended = out[n] + (current - out[n]) * weight;
        const float updated = out[n] != out[n] ? current : blended;
        out[n] = in[n] != in[n] ? out[n] : updated;
    }
}

} // namespace specan::kernels
