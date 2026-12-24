#pragma once

#include <imgui.h>

#include <array>

#include "ui/traces.hpp"

namespace specan::theme {

inline constexpr ImU32 kSurface = IM_COL32(0x0e, 0x0f, 0x11, 0xff);
inline constexpr ImU32 kPanel = IM_COL32(0x17, 0x18, 0x1b, 0xff);
inline constexpr ImU32 kGrid = IM_COL32(0x26, 0x28, 0x2c, 0xff);
inline constexpr ImU32 kInk = IM_COL32(0xef, 0xef, 0xef, 0xff);
inline constexpr ImU32 kLabel = IM_COL32(0xc4, 0xc4, 0xc4, 0xff);
inline constexpr ImU32 kMuted = IM_COL32(0x9c, 0x9c, 0x9c, 0xff);

inline constexpr ImU32 kGood = IM_COL32(0x0a, 0xac, 0x23, 0xff);
inline constexpr ImU32 kWarning = IM_COL32(0xfb, 0xb3, 0x15, 0xff);
inline constexpr ImU32 kCritical = IM_COL32(0xdc, 0x3c, 0x3d, 0xff);

/// Apart from the neutral live trace, hues that remain distinguishable with colour
/// vision deficiencies.
constexpr ImU32 trace_color(TraceKind kind) {
    constexpr std::array kColors = {kInk, IM_COL32(0x33, 0x8c, 0xed, 0xff),
                                    IM_COL32(0xe7, 0x66, 0x24, 0xff),
                                    IM_COL32(0x00, 0xa8, 0x88, 0xff)};
    return kColors[static_cast<std::size_t>(kind)];
}

/// Sets colours, spacing and font for a display with the given pixel density.
void apply(float scale);

}  // namespace specan::theme
