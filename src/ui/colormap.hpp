#pragma once

#include <imgui.h>

#include <array>
#include <cstddef>
#include <string_view>

namespace specan {

// Perceptually uniform color scales whose lightness rises with the value.
enum class Colormap { inferno, viridis, gray };

inline constexpr std::array COLORMAPS = {Colormap::inferno, Colormap::viridis, Colormap::gray};
inline constexpr std::size_t COLOR_TABLE_SIZE = 256;

std::string_view name(Colormap map);

// Color for a value between zero and one.
ImU32 color(Colormap map, float value);

std::array<ImU32, COLOR_TABLE_SIZE> color_table(Colormap map);

} // namespace specan
