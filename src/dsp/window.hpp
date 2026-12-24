#pragma once

#include <array>
#include <cstddef>
#include <string_view>

#include "dsp/aligned.hpp"

namespace specan {

enum class Window { rectangular, hann, blackman_harris, flat_top };

inline constexpr std::array WINDOWS = {Window::rectangular, Window::hann, Window::blackman_harris,
                                       Window::flat_top};

std::string_view name(Window window);

// Equivalent noise bandwidth in bins.
double noise_bandwidth(Window window);

// Bins from the center of a tone to its first spectral null.
std::size_t main_lobe_half_width(Window window);

// Periodic window that sums to one.
AlignedVector<float> window_coefficients(Window window, std::size_t size);

} // namespace specan
