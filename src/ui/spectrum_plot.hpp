#pragma once

#include <imgui.h>

#include <optional>
#include <string>
#include <vector>

#include "radio/span.hpp"
#include "ui/colormap.hpp"
#include "ui/markers.hpp"
#include "ui/scale.hpp"
#include "ui/traces.hpp"

namespace specan {

struct Rect {
    ImVec2 min;
    ImVec2 max;

    [[nodiscard]] float width() const {
        return max.x - min.x;
    }
    [[nodiscard]] float height() const {
        return max.y - min.y;
    }
};

// Draws levels over frequency.
class SpectrumPlot {
  public:
    // `scale` is the size of a pixel at the usual display density.
    SpectrumPlot(ImDrawList& list, const Rect& area, const Span& span, const Levels& levels,
                 float scale);

    void draw_grid();
    void draw_traces(const Traces& traces);
    void draw_markers(const Markers& markers, const Traces& traces);

    // Reads out the trace at a position with a line that extends to `bottom`.
    void draw_crosshair(float x, float bottom, const Traces& traces);

  private:
    using Reduce = float (*)(float, float);

    // One point per bin, or per pixel where several bins share one.
    std::vector<ImVec2> outline(const Grid& grid, std::span<const float> levels,
                                Reduce reduce) const;

    // Draws text aligned to a point by the given fractions of its size.
    void draw_label(ImVec2 position, ImVec2 alignment, const std::string& text, ImU32 color);

    ImDrawList& list_;
    Rect area_;
    float scale_;
    Scale x_;
    Scale y_;
};

// Draws a key to the colors of the waterfall to the left of it.
void draw_color_key(ImDrawList& list, const Rect& area, const Levels& levels, Colormap colors,
                    float scale);

} // namespace specan
