#include "dsp/window.hpp"

#include <cmath>
#include <numbers>
#include <span>
#include <utility>

namespace specan {
namespace {

// Coefficients of the alternating cosine sum that defines the window.
std::span<const double> cosine_terms(Window window) {
    static constexpr double rectangular[] = {1.0};
    static constexpr double hann[] = {0.5, 0.5};
    static constexpr double blackman_harris[] = {0.35875, 0.48829, 0.14128, 0.01168};
    static constexpr double flat_top[] = {0.21557895, 0.41663158, 0.277263158, 0.083578947,
                                          0.006947368};
    switch (window) {
    case Window::rectangular:
        return rectangular;
    case Window::hann:
        return hann;
    case Window::blackman_harris:
        return blackman_harris;
    case Window::flat_top:
        return flat_top;
    }
    std::unreachable();
}

} // namespace

std::string_view name(Window window) {
    switch (window) {
    case Window::rectangular:
        return "Rectangular";
    case Window::hann:
        return "Hann";
    case Window::blackman_harris:
        return "Blackman-Harris";
    case Window::flat_top:
        return "Flat top";
    }
    std::unreachable();
}

double noise_bandwidth(Window window) {
    const auto terms = cosine_terms(window);
    double cosine_power = 0.0;
    for (const double term : terms.subspan(1)) {
        cosine_power += term * term;
    }
    return 1.0 + cosine_power / (2.0 * terms[0] * terms[0]);
}

std::size_t main_lobe_half_width(Window window) {
    return cosine_terms(window).size();
}

AlignedVector<float> window_coefficients(Window window, std::size_t size) {
    const auto terms = cosine_terms(window);
    const double gain = terms[0] * static_cast<double>(size);

    AlignedVector<float> coefficients(size);
    for (std::size_t n = 0; n < size; ++n) {
        const double phase =
            2.0 * std::numbers::pi * static_cast<double>(n) / static_cast<double>(size);
        double value = 0.0;
        double sign = 1.0;
        for (std::size_t k = 0; k < terms.size(); ++k) {
            value += sign * terms[k] * std::cos(static_cast<double>(k) * phase);
            sign = -sign;
        }
        coefficients[n] = static_cast<float>(value / gain);
    }
    return coefficients;
}

} // namespace specan
