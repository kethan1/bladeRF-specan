#pragma once

#include <imgui.h>

#include <array>
#include <cstddef>
#include <string_view>

namespace specan {

/// Perceptually uniform colour scales whose lightness rises with the value.
enum class Colormap { kInferno, kViridis, kGray };

inline constexpr std::array kColormaps = {Colormap::kInferno, Colormap::kViridis, Colormap::kGray};
inline constexpr std::size_t kColorTableSize = 256;

std::string_view name(Colormap map);

/// Color for a value between zero and one.
ImU32 color(Colormap map, float value);

std::array<ImU32, kColorTableSize> color_table(Colormap map);

}  // namespace specan
