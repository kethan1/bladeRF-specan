#include "ui/app.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#include "ui/theme.hpp"
#include "ui/units.hpp"

namespace specan {
namespace {

constexpr float kPanelWidth = 290.0F;
constexpr float kStatusHeight = 28.0F;
/// Room for the level labels to the left of both plots.
constexpr float kGutter = 48.0F;
/// Height of the frequency labels between the plots.
constexpr float kAxisHeight = 24.0F;
constexpr float kMargin = 10.0F;
/// Movement that turns a click into a drag.
constexpr float kDragThreshold = 3.0F;
/// Distance within which a click finds a signal.
constexpr float kSnapDistance = 6.0F;

constexpr ImGuiWindowFlags kFixedWindow = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                          ImGuiWindowFlags_NoSavedSettings |
                                          ImGuiWindowFlags_NoBringToFrontOnFocus;

/// Frequencies the radio can be tuned to, assuming a common one until known.
Span tunable(const Status& status) {
    return status.radio ? status.radio->frequency : Span{70e6, 6e9};
}

void status_text(ImU32 color, const std::string& text) {
    ImGui::SameLine(0.0F, 1.2F * ImGui::GetFontSize());
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopStyleColor();
}

std::pair<ImU32, std::string> describe(const Status& status, bool paused) {
    if (const auto* failed = std::get_if<Status::Failed>(&status.state)) {
        return {theme::kCritical, failed->reason};
    }
    if (const auto* preparing = std::get_if<Status::Preparing>(&status.state)) {
        return {theme::kWarning,
                std::format("Calibrating hop {} of {}", preparing->done, preparing->total)};
    }
    if (std::holds_alternative<Status::Connecting>(status.state)) {
        return {theme::kWarning, "Connecting"};
    }
    return paused ? std::pair{theme::kWarning, std::string("Paused, space to resume")}
                  : std::pair{theme::kGood, std::string("Running")};
}

std::string describe(const Plan& plan) {
    std::string rate = units::format_bandwidth(rx_config(plan).sample_rate);
    rate.replace(rate.size() - 2, 2, "S/s");
    if (const auto* sweep = std::get_if<SweepPlan>(&plan)) {
        const std::chrono::duration<double, std::milli> duration = sweep->duration();
        return std::format("Sweeping {} hops in {:.0f} ms at {}", sweep->hops_per_sweep,
                           duration.count(), rate);
    }
    return std::format("Real time at {}", rate);
}

}  // namespace

App::App(const Settings& settings, Engine::Connect connect, Notify notify)
    : settings_(settings),
      applied_(settings),
      engine_(settings, std::move(connect), std::move(notify)) {}

void App::draw(float scale) {
    receive_spectra();
    handle_shortcuts();
    const Status status = engine_.status();
    if (const Span bounds = tunable(status); bounds != bounds_) {
        bounds_ = bounds;
        settings_.span = settings_.span.fit(bounds);
    }

    const ImVec2 size = ImGui::GetIO().DisplaySize;
    const float panel = kPanelWidth * scale;
    const float bar = kStatusHeight * scale;
    ImGui::SetNextWindowPos({0.0F, 0.0F});
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0F, 0.0F});
    ImGui::Begin("main", nullptr, kFixedWindow);
    ImGui::PopStyleVar();

    const Rect plots{{kGutter * scale, kMargin * scale},
                     {size.x - panel - kMargin * scale, size.y - bar - kMargin * scale}};
    if (plots.width() > 1.0F && plots.height() > 1.0F) {
        draw_plots(plots, scale);
    }

    ImGui::SetCursorPos({size.x - panel, 0.0F});
    ImGui::BeginChild("controls", {panel, size.y - bar}, ImGuiChildFlags_AlwaysUseWindowPadding);
    const auto actions =
        controls_.draw(settings_, status, bounds_, {traces_, markers_, levels_, colors_});
    ImGui::EndChild();
    if (actions.clear) {
        clear();
    }
    fit_levels_ |= actions.fit_levels;

    ImGui::SetCursorPos({0.0F, size.y - bar});
    ImGui::BeginChild("status", {size.x, bar}, ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar);
    draw_status_bar(status);
    ImGui::EndChild();
    ImGui::End();

    if (settings_ != applied_) {
        engine_.apply(settings_);
        applied_ = settings_;
    }
}

void App::receive_spectra() {
    while (const auto spectrum = engine_.next_spectrum()) {
        if (paused_) {
            continue;
        }
        traces_.update(*spectrum);
        if (spectrum->density) {
            density_.update(*spectrum->density);
        } else {
            density_.clear();
        }
        if (!spectrum->complete) {
            continue;
        }
        waterfall_.push(*spectrum);
        if (fit_levels_) {
            if (const auto levels = Levels::fitting(spectrum->peak)) {
                levels_ = *levels;
                fit_levels_ = false;
            }
        }
    }
}

void App::handle_shortcuts() {
    if (ImGui::GetIO().WantTextInput) {
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
        paused_ = !paused_;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_P, false)) {
        markers_.place_on_peak(traces_, settings_.span.start, settings_.span.stop);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_C, false)) {
        clear();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F, false)) {
        fit_levels_ = true;
    }
}

void App::clear() {
    traces_.clear();
    density_.clear();
    waterfall_.clear();
}

void App::draw_plots(const Rect& area, float scale) {
    const float axis = kAxisHeight * scale;
    const float height = area.height() - axis;
    const float middle = std::round(area.min.y + height * split_);
    const Rect spectrum_area{area.min, {area.max.x, middle}};
    const Rect waterfall_area{{area.min.x, middle + axis}, area.max};

    drag_split({{area.min.x, middle}, {area.max.x, middle + axis}}, height);
    auto pointer = navigate("spectrum", spectrum_area);
    if (const auto below = navigate("waterfall", waterfall_area)) {
        pointer = below;
    }

    ImDrawList& list = *ImGui::GetWindowDrawList();
    const Span& span = settings_.span;
    SpectrumPlot plot(list, spectrum_area, span, levels_, scale);
    plot.draw_grid();
    density_.draw(list, spectrum_area.min, spectrum_area.max, span, levels_, colors_);
    plot.draw_traces(traces_);
    plot.draw_markers(markers_, traces_);

    waterfall_.draw(list, waterfall_area.min, waterfall_area.max, span, levels_, colors_);
    draw_color_key(list, waterfall_area, levels_, colors_, scale);
    if (pointer) {
        plot.draw_crosshair(*pointer, waterfall_area.max.y, traces_);
    }
}

void App::drag_split(const Rect& handle, float height) {
    ImGui::SetCursorScreenPos(handle.min);
    ImGui::InvisibleButton("split", {handle.width(), handle.height()});
    if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    }
    if (ImGui::IsItemActive()) {
        split_ = std::clamp(split_ + ImGui::GetIO().MouseDelta.y / height, 0.15F, 0.85F);
    }
}

std::optional<float> App::navigate(const char* id, const Rect& area) {
    ImGui::SetCursorScreenPos(area.min);
    ImGui::InvisibleButton(id, {area.width(), area.height()});
    const bool hovered = ImGui::IsItemHovered();
    const float pointer = ImGui::GetMousePos().x;
    const Span span = settings_.span;
    const Scale scale(span.start, span.stop, area.min.x, area.max.x);

    if (ImGui::IsItemActivated()) {
        dragged_ = span;
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, kDragThreshold)) {
        const float distance = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0F).x;
        const double shift = -static_cast<double>(distance) * scale.per_pixel();
        settings_.span = Span{dragged_.start + shift, dragged_.stop + shift}.fit(bounds_);
    } else if (const float wheel = ImGui::GetIO().MouseWheel; hovered && wheel != 0.0F) {
        constexpr double kZoomPerStep = 1.25;
        const double width =
            std::clamp(span.width() * std::pow(kZoomPerStep, -wheel), kMinSpan, bounds_.width());
        const double anchor = scale.value(pointer);
        const double start = anchor - (anchor - span.start) * width / span.width();
        settings_.span = Span{start, start + width}.fit(bounds_);
    }

    const float moved = std::sqrt(ImGui::GetIO().MouseDragMaxDistanceSqr[ImGuiMouseButton_Left]);
    if (ImGui::IsItemDeactivated() && moved < kDragThreshold) {
        const double reach = static_cast<double>(kSnapDistance) * scale.per_pixel();
        const double clicked = scale.value(pointer);
        markers_.place(clicked);
        markers_.place_on_peak(traces_, clicked - reach, clicked + reach);
    }
    return hovered ? std::optional(pointer) : std::nullopt;
}

void App::draw_status_bar(const Status& status) const {
    const auto [color, text] = describe(status, paused_);
    const float size = ImGui::GetFontSize();
    const ImVec2 corner = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddCircleFilled({corner.x + 0.3F * size, corner.y + 0.55F * size},
                                                0.27F * size, color);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 0.9F * size);
    ImGui::TextUnformatted(text.c_str());
    if (!std::holds_alternative<Status::Running>(status.state) || !status.radio || !status.plan) {
        return;
    }

    status_text(theme::kMuted, status.radio->model);
    ImGui::SetItemTooltip("%s", status.radio->serial.c_str());
    status_text(theme::kLabel, describe(*status.plan));
    const double resolution = resolution_bandwidth(*status.plan, settings_.window);
    status_text(theme::kLabel, "RBW " + units::format_bandwidth(resolution));
    if (!status.performance) {
        return;
    }
    const auto& [coverage, load, spectra_per_second] = *status.performance;
    status_text(theme::kLabel, std::format("{:.0f} spectra/s", spectra_per_second));
    status_text(coverage > 0.9995 ? theme::kMuted : theme::kWarning,
                std::format("{:.1f}% of signal seen", coverage * 100.0));
    status_text(theme::kMuted, std::format("{:.0f}% load", load * 100.0));
}

}  // namespace specan
