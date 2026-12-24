#include "ui/controls.hpp"

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cfloat>
#include <format>
#include <utility>

#include "ui/theme.hpp"
#include "ui/units.hpp"

namespace specan {
namespace {

constexpr float kLabelWidth = 6.0F;

void section(const char* title) {
    ImGui::Dummy({0.0F, ImGui::GetStyle().ItemSpacing.y});
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kInk);
    ImGui::TextUnformatted(title);
    ImGui::PopStyleColor();
}

/// Moves to the column of widgets, which all start at the same position.
void indent() {
    ImGui::SetCursorPosX(ImGui::GetStyle().WindowPadding.x + kLabelWidth * ImGui::GetFontSize());
}

/// Puts a label in front of the next widget, which takes up the rest of the row.
void label(const char* text) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(text);
    ImGui::SameLine();
    indent();
    ImGui::SetNextItemWidth(-FLT_MIN);
}

std::string hidden(const char* text) {
    return std::format("##{}", text);
}

template <typename Options, typename Value, typename Describe>
void choice(const char* text, Value& current, const Options& options, const Describe& describe) {
    label(text);
    if (!ImGui::BeginCombo(hidden(text).c_str(), std::string(describe(current)).c_str())) {
        return;
    }
    for (const Value& option : options) {
        if (ImGui::Selectable(std::string(describe(option)).c_str(), option == current)) {
            current = option;
        }
    }
    ImGui::EndCombo();
}

template <typename Duration>
void duration_input(const char* text, Duration& duration, int min, int max, const char* format,
                    const char* hint) {
    auto count = static_cast<int>(duration.count());
    label(text);
    if (ImGui::DragInt(hidden(text).c_str(), &count, 1.0F, min, max, format,
                       ImGuiSliderFlags_AlwaysClamp)) {
        duration = Duration(count);
    }
    ImGui::SetItemTooltip("%s", hint);
}

std::string describe_format(SampleFormat format, const std::optional<Capabilities>& radio) {
    const char* bits = format == SampleFormat::kSc16Q11 ? "12-bit" : "8-bit";
    if (!radio) {
        return bits;
    }
    const double widest = radio->usable_bandwidth(radio->max_sample_rate(format));
    return std::format("{}, {}", bits, units::format_bandwidth(widest));
}

void draw_traces(Traces& traces, ControlActions& actions) {
    section("Traces");
    for (const TraceKind kind : kTraceKinds) {
        ImGui::Checkbox(std::string(name(kind)).c_str(), &traces.visible(kind));
        ImGui::SameLine();
        const ImVec2 corner = ImGui::GetCursorScreenPos();
        const float middle = corner.y + ImGui::GetFrameHeight() / 2.0F;
        const float size = ImGui::GetFontSize();
        ImGui::GetWindowDrawList()->AddLine({corner.x, middle}, {corner.x + 0.8F * size, middle},
                                            theme::trace_color(kind), 2.0F);
        ImGui::Dummy({size, size});
        if (kind == TraceKind::kLive || kind == TraceKind::kMaxHold) {
            ImGui::SameLine(ImGui::GetWindowWidth() / 2.0F);
        }
    }
    TraceDetector detector = traces.detector();
    choice("Detector", detector, std::array{TraceDetector::kAverage, TraceDetector::kPeak},
           [](TraceDetector d) { return d == TraceDetector::kPeak ? "Peak" : "Average"; });
    traces.set_detector(detector);
    indent();
    actions.clear |= ImGui::Button("Clear");
}

void draw_display(Settings& settings, Levels& levels, Colormap& colors, ControlActions& actions) {
    section("Display");
    label("Top");
    ImGui::DragFloat("##Top", &levels.top, 0.5F, -150.0F, 30.0F, "%.0f dBFS");
    label("Range");
    ImGui::DragFloat("##Range", &levels.range, 0.5F, 10.0F, 200.0F, "%.0f dB");
    indent();
    actions.fit_levels |= ImGui::Button("Fit to signal");
    choice("Colors", colors, kColormaps, [](Colormap map) { return name(map); });
    label("Density");
    ImGui::Checkbox("In real time", &settings.density);
    label("DC spike");
    ImGui::Checkbox("Hide", &settings.hide_dc);
}

void draw_marker_table(Markers& markers, const Traces& traces) {
    if (!ImGui::BeginTable("markers", 3)) {
        return;
    }
    ImGui::TableSetupColumn("number", ImGuiTableColumnFlags_WidthFixed,
                            1.5F * ImGui::GetFontSize());
    ImGui::TableSetupColumn("frequency", ImGuiTableColumnFlags_WidthStretch, 1.2F);
    ImGui::TableSetupColumn("level", ImGuiTableColumnFlags_WidthStretch, 1.0F);
    const auto level_text = [](std::optional<float> level, const char* unit) {
        return level ? std::format("{:.1f} {}", *level, unit) : "–";
    };
    const auto frequencies = markers.frequencies();
    const double reference = frequencies.front();
    const auto reference_level = traces.level_at(reference);
    for (std::size_t index = 0; index < frequencies.size(); ++index) {
        const double hz = frequencies[index];
        const auto level = traces.level_at(hz);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        const std::string number = std::format(" {} ", index + 1);
        if (ImGui::Selectable(number.c_str(), index == markers.active())) {
            markers.activate(index);
        }
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(units::format_frequency(hz, traces.grid().bin_width).c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(level_text(level, "dBFS").c_str());
        if (index == 0) {
            continue;
        }
        std::optional<float> difference;
        if (level && reference_level) {
            difference = *level - *reference_level;
        }
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextDisabled("Δ1");
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", units::format_bandwidth(hz - reference).c_str());
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", level_text(difference, "dB").c_str());
    }
    ImGui::EndTable();
}

void draw_markers(Markers& markers, const Traces& traces, const Span& span) {
    section("Markers");
    if (ImGui::Button("Peak")) {
        markers.place_on_peak(traces, span.start, span.stop);
    }
    const bool empty = markers.frequencies().empty();
    ImGui::BeginDisabled(empty);
    for (const auto& [text, direction, hint] :
         {std::tuple{"<", Markers::Direction::kLower, "Next signal below"},
          std::tuple{">", Markers::Direction::kHigher, "Next signal above"}}) {
        ImGui::SameLine();
        if (ImGui::Button(text)) {
            markers.step(traces, direction);
        }
        ImGui::SetItemTooltip("%s", hint);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(markers.frequencies().size() == Markers::kMax);
    if (ImGui::Button("Add")) {
        markers.add(span.center());
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(empty);
    if (ImGui::Button("Clear##markers")) {
        markers.clear();
    }
    ImGui::EndDisabled();

    if (markers.frequencies().empty()) {
        ImGui::TextDisabled("Click a plot to place one.");
    } else {
        draw_marker_table(markers, traces);
    }
}

}  // namespace

ControlActions Controls::draw(Settings& settings, const Status& status, const Span& bounds,
                              DisplayState display) {
    ControlActions actions;
    draw_frequency(settings, bounds);
    draw_receiver(settings, status.radio);
    draw_resolution(settings, status.plan);
    draw_markers(display.markers, display.traces, settings.span);
    draw_traces(display.traces, actions);
    draw_display(settings, display.levels, display.colors, actions);
    return actions;
}

void Controls::draw_frequency(Settings& settings, const Span& bounds) {
    section("Frequency");
    // Every field takes changes made by the ones before it into account.
    Span& span = settings.span;
    if (double center = span.center(); frequency_input("Center", center)) {
        span = Span::around(center, span.width()).fit(bounds);
    }
    if (double width = span.width(); frequency_input("Span", width)) {
        span = Span::around(span.center(), std::max(width, kMinSpan)).fit(bounds);
    }
    if (double start = span.start; frequency_input("Start", start)) {
        span = Span{start, std::max(span.stop, start + kMinSpan)}.fit(bounds);
    }
    if (double stop = span.stop; frequency_input("Stop", stop)) {
        span = Span{std::min(span.start, stop - kMinSpan), stop}.fit(bounds);
    }
    indent();
    if (ImGui::Button("Full range")) {
        span = bounds;
    }
}

bool Controls::frequency_input(const char* text, double& hz) {
    label(text);
    std::string shown = edited_ == text ? text_ : units::format_frequency(hz, 1e3);
    ImGui::InputText(hidden(text).c_str(), &shown, ImGuiInputTextFlags_AutoSelectAll);
    if (ImGui::IsItemActive()) {
        edited_ = text;
        text_ = shown;
    } else if (edited_ == text) {
        edited_.clear();
    }
    if (!ImGui::IsItemDeactivatedAfterEdit()) {
        return false;
    }
    const auto parsed = units::parse_frequency(shown);
    hz = parsed.value_or(hz);
    return parsed.has_value();
}

void Controls::draw_receiver(Settings& settings, const std::optional<Capabilities>& radio) {
    constexpr int kDefaultGain = 30;

    section("Receiver");
    const auto [min, max] = radio ? std::pair(radio->min_gain, radio->max_gain) : std::pair(0, 60);
    bool automatic = !settings.gain;
    label("Gain");
    if (ImGui::Checkbox("Automatic##gain", &automatic)) {
        settings.gain = automatic ? Gain() : std::clamp(kDefaultGain, min, max);
    }
    if (settings.gain) {
        label("");
        ImGui::SliderInt("##Gain level", &*settings.gain, min, max, "%d dB");
    }

    std::vector formats = {SampleFormat::kSc16Q11};
    if (radio && radio->narrow_sample_rate) {
        formats.push_back(SampleFormat::kSc8Q7);
    }
    choice("Samples", settings.format, formats,
           [&](SampleFormat format) { return describe_format(format, radio); });
}

void Controls::draw_resolution(Settings& settings, const std::optional<Plan>& plan) {
    constexpr double kFinest = 1.0;
    constexpr double kCoarsest = 5e6;

    section("Resolution");
    bool automatic = !settings.resolution;
    label("Bandwidth");
    if (ImGui::Checkbox("Automatic##resolution", &automatic)) {
        settings.resolution.reset();
        if (!automatic) {
            settings.resolution = plan ? resolution_bandwidth(*plan, settings.window) : 10e3;
        }
    }
    if (settings.resolution) {
        double hz = *settings.resolution;
        if (frequency_input("At most", hz)) {
            settings.resolution = std::clamp(hz, kFinest, kCoarsest);
        }
    }
    choice("Window", settings.window, kWindows, [](Window window) { return name(window); });

    if (plan && std::holds_alternative<SweepPlan>(*plan)) {
        label("Dwell");
        ImGui::DragInt("##Dwell", &settings.dwell, 0.1F, 1, 256, "%d FFT",
                       ImGuiSliderFlags_AlwaysClamp);
        duration_input("Settling", settings.settle, 0, 10'000, "%d µs",
                       "Signal discarded after each retune");
    } else {
        choice("Overlap", settings.overlap, kOverlaps,
               [](Overlap overlap) { return std::format("{}%", percent(overlap)); });
        duration_input("Interval", settings.interval, 5, 1000, "%d ms",
                       "Signal condensed into one spectrum");
    }
}

}  // namespace specan
