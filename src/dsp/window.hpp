#pragma once

#include <array>
#include <cstddef>
#include <string_view>

#include "dsp/aligned.hpp"

namespace specan {

enum class Window { kRectangular, kHann, kBlackmanHarris, kFlatTop };

inline constexpr std::array kWindows = {Window::kRectangular, Window::kHann,
                                        Window::kBlackmanHarris, Window::kFlatTop};

std::string_view name(Window window);

/// Equivalent noise bandwidth in bins.
double noise_bandwidth(Window window);

/// Bins from the centre of a tone to its first spectral null.
std::size_t main_lobe_half_width(Window window);

/// Periodic window that sums to one.
AlignedVector<float> window_coefficients(Window window, std::size_t size);

}  // namespace specan
