#pragma once

#include <optional>
#include <string>

#include "engine/output.hpp"
#include "engine/settings.hpp"
#include "ui/colormap.hpp"
#include "ui/markers.hpp"
#include "ui/scale.hpp"
#include "ui/traces.hpp"

namespace specan {

/// Narrowest span worth displaying.
inline constexpr double kMinSpan = 1e3;

/// What the panel can change apart from the settings of the engine.
struct DisplayState {
    Traces& traces;
    Markers& markers;
    Levels& levels;
    Colormap& colors;
};

struct ControlActions {
    bool clear = false;
    bool fit_levels = false;
};

/// The side panel.
class Controls {
public:
    ControlActions draw(Settings& settings, const Status& status, const Span& bounds,
                        DisplayState display);

private:
    void draw_frequency(Settings& settings, const Span& bounds);
    void draw_receiver(Settings& settings, const std::optional<Capabilities>& radio);
    void draw_resolution(Settings& settings, const std::optional<Plan>& plan);

    /// A frequency that can be typed, such as `2.4G`.
    bool frequency_input(const char* label, double& hz);

    /// Text of the frequency being typed.
    std::string text_;
    std::string edited_;
};

}  // namespace specan
