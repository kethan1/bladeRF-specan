#include "ui/spectrum_plot.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <ranges>

#include "ui/theme.hpp"
#include "ui/units.hpp"

namespace specan {
namespace {

constexpr float kLabelSize = 12.0F;
constexpr float kLevelSpacing = 32.0F;
constexpr float kFrequencySpacing = 90.0F;

ImVec2 text_size(const std::string& text, float scale) {
    return ImGui::GetFont()->CalcTextSizeA(kLabelSize * scale, FLT_MAX, 0.0F, text.c_str());
}

void draw_text(ImDrawList& list, ImVec2 position, const std::string& text, ImU32 color,
               float scale) {
    list.AddText(ImGui::GetFont(), kLabelSize * scale, position, color, text.c_str());
}

}  // namespace

SpectrumPlot::SpectrumPlot(ImDrawList& list, const Rect& area, const Span& span,
                           const Levels& levels, float scale)
    : list_(list),
      area_(area),
      scale_(scale),
      x_(span.start, span.stop, area.min.x, area.max.x),
      y_(levels.top, levels.bottom(), area.min.y, area.max.y) {}

void SpectrumPlot::draw_grid() {
    for (const double level : y_.ticks(kLevelSpacing * scale_).values) {
        const float y = y_.position(level);
        list_.AddLine({area_.min.x, y}, {area_.max.x, y}, theme::kGrid, scale_);
        draw_label({area_.min.x - 6.0F * scale_, y}, {1.0F, 0.5F}, std::format("{:.0f}", level),
                   theme::kMuted);
    }

    // One unit for the whole axis, chosen by its larger end.
    const auto [step, frequencies] = x_.ticks(kFrequencySpacing * scale_);
    const units::Unit unit = units::unit_for(x_.value(area_.max.x));
    const int decimals = units::decimals(unit, step);
    const float labels = area_.max.y + 5.0F * scale_;
    for (const double hz : frequencies) {
        const float x = x_.position(hz);
        list_.AddLine({x, area_.min.y}, {x, area_.max.y}, theme::kGrid, scale_);
        draw_label({x, labels}, {0.5F, 0.0F}, std::format("{:.{}f}", hz / unit.hertz, decimals),
                   theme::kMuted);
    }
    draw_label({area_.min.x - 20.0F * scale_, labels}, {1.0F, 0.0F}, std::string(unit.name),
               theme::kMuted);
}

void SpectrumPlot::draw_traces(const Traces& traces) {
    list_.PushClipRect(area_.min, area_.max, true);
    for (const TraceKind kind : kTraceKinds | std::views::reverse) {
        if (traces.visible(kind)) {
            Reduce reduce = std::fmax;
            if (kind == TraceKind::kMinHold) {
                reduce = std::fmin;
            }
            const auto points = outline(traces.grid(), traces.levels(kind), reduce);
            list_.AddPolyline(points.data(), static_cast<int>(points.size()),
                              theme::trace_color(kind), ImDrawFlags_None, 1.2F * scale_);
        }
    }
    list_.PopClipRect();
}

std::vector<ImVec2> SpectrumPlot::outline(const Grid& grid, std::span<const float> levels,
                                          Reduce reduce) const {
    std::vector<ImVec2> points;
    const auto add = [&](float x, float level) {
        if (!std::isnan(level)) {
            points.push_back({x, y_.position(level)});
        }
    };
    if (x_.per_pixel() <= grid.bin_width) {
        const auto [first, last] = grid.bins_between(x_.value(area_.min.x), x_.value(area_.max.x));
        // Include a neighbour on each side so that lines reach the edges.
        for (std::size_t bin = first - (first > 0 ? 1 : 0); bin < std::min(last + 1, grid.bins);
             ++bin) {
            add(x_.position(grid.frequency(bin)), levels[bin]);
        }
        return points;
    }
    for (float x = area_.min.x; x < area_.max.x; ++x) {
        const auto [first, last] = grid.bins_between(x_.value(x), x_.value(x + 1.0F));
        float level = std::numeric_limits<float>::quiet_NaN();
        for (std::size_t bin = first; bin < last; ++bin) {
            level = reduce(level, levels[bin]);
        }
        add(x + 0.5F, level);
    }
    return points;
}

void SpectrumPlot::draw_markers(const Markers& markers, const Traces& traces) {
    list_.PushClipRect(area_.min, area_.max, true);
    for (std::size_t index = 0; index < markers.frequencies().size(); ++index) {
        const double hz = markers.frequencies()[index];
        const auto level = traces.level_at(hz);
        if (!level) {
            continue;
        }
        const float highest = area_.min.y + 26.0F * scale_;
        const ImVec2 tip(x_.position(hz), std::max(y_.position(*level), highest) - 2.0F * scale_);
        const ImVec2 left(tip.x - 5.0F * scale_, tip.y - 8.0F * scale_);
        const ImVec2 right(tip.x + 5.0F * scale_, tip.y - 8.0F * scale_);
        if (index == markers.active()) {
            list_.AddTriangleFilled(tip, left, right, theme::kInk);
        }
        list_.AddTriangle(tip, left, right, theme::kInk, scale_);

        const std::string number = std::to_string(index + 1);
        const ImVec2 size = text_size(number, scale_);
        const ImVec2 corner(tip.x - size.x / 2.0F, left.y - size.y - 1.0F * scale_);
        list_.AddRectFilled({corner.x - 3.0F * scale_, corner.y},
                            {corner.x + size.x + 3.0F * scale_, corner.y + size.y}, theme::kPanel,
                            2.0F * scale_);
        draw_text(list_, corner, number, theme::kInk, scale_);
    }
    list_.PopClipRect();
}

void SpectrumPlot::draw_crosshair(float x, float bottom, const Traces& traces) {
    constexpr ImU32 kLine = IM_COL32(0x9c, 0x9c, 0x9c, 0x99);
    list_.AddLine({x, area_.min.y}, {x, bottom}, kLine, scale_);

    const double hz = x_.value(x);
    std::string text = units::format_frequency(hz, x_.per_pixel());
    if (const auto level = traces.level_at(hz)) {
        text += std::format("   {:.1f} dBFS", *level);
    }
    const ImVec2 size = text_size(text, scale_);
    const ImVec2 padding(6.0F * scale_, 4.0F * scale_);
    const float width = size.x + 2.0F * padding.x;
    const float distance = 8.0F * scale_;
    const bool fits = x + distance + width <= area_.max.x;
    const ImVec2 corner(fits ? x + distance : x - distance - width, area_.min.y + 6.0F * scale_);
    list_.AddRectFilled(corner, {corner.x + width, corner.y + size.y + 2.0F * padding.y},
                        theme::kPanel, 3.0F * scale_);
    draw_text(list_, {corner.x + padding.x, corner.y + padding.y}, text, theme::kInk, scale_);
}

void SpectrumPlot::draw_label(ImVec2 position, ImVec2 alignment, const std::string& text,
                              ImU32 color) {
    const ImVec2 size = text_size(text, scale_);
    draw_text(list_, {position.x - alignment.x * size.x, position.y - alignment.y * size.y}, text,
              color, scale_);
}

void draw_color_key(ImDrawList& list, const Rect& area, const Levels& levels, Colormap colors,
                    float scale) {
    constexpr int kSteps = 32;
    const float right = area.min.x - 6.0F * scale;
    const float left = right - 8.0F * scale;
    const auto y_at = [&](int step) {
        return area.min.y + area.height() * static_cast<float>(step) / kSteps;
    };
    const auto color_at = [&](int step) {
        return color(colors, 1.0F - static_cast<float>(step) / kSteps);
    };
    for (int step = 0; step < kSteps; ++step) {
        const ImU32 above = color_at(step);
        const ImU32 below = color_at(step + 1);
        list.AddRectFilledMultiColor({left, y_at(step)}, {right, y_at(step + 1)}, above, above,
                                     below, below);
    }
    const std::string top = std::format("{:.0f}", levels.top);
    const std::string bottom = std::format("{:.0f}", levels.bottom());
    const float labels = left - 4.0F * scale;
    draw_text(list, {labels - text_size(top, scale).x, area.min.y}, top, theme::kMuted, scale);
    const ImVec2 size = text_size(bottom, scale);
    draw_text(list, {labels - size.x, area.max.y - size.y}, bottom, theme::kMuted, scale);
}

}  // namespace specan
