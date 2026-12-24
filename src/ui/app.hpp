#pragma once

#include <optional>

#include "engine/engine.hpp"
#include "engine/settings.hpp"
#include "ui/colormap.hpp"
#include "ui/controls.hpp"
#include "ui/density_view.hpp"
#include "ui/markers.hpp"
#include "ui/scale.hpp"
#include "ui/spectrum_plot.hpp"
#include "ui/traces.hpp"
#include "ui/waterfall_view.hpp"

namespace specan {

class App {
public:
    /// Requires a current OpenGL context.
    App(const Settings& settings, Engine::Connect connect, Notify notify);

    /// Draws one frame. `scale` is the size of a pixel at the usual density.
    void draw(float scale);

private:
    void receive_spectra();
    void handle_shortcuts();
    void draw_plots(const Rect& area, float scale);
    void draw_status_bar(const Status& status) const;

    /// Drag to move the span, scroll to zoom, click to place a marker. Returns the
    /// position of the pointer while it is over the area.
    std::optional<float> navigate(const char* id, const Rect& area);
    /// Lets the labels between the plots be dragged to resize them.
    void drag_split(const Rect& handle, float height);
    void clear();

    Settings settings_;
    /// Settings the engine knows about.
    Settings applied_;
    /// Frequencies the radio can be tuned to.
    Span bounds_;
    bool paused_ = false;
    Controls controls_;
    Traces traces_;
    Markers markers_;
    DensityView density_;
    WaterfallView waterfall_;
    Levels levels_;
    /// Whether to fit the levels to the next complete spectrum.
    bool fit_levels_ = true;
    Colormap colors_ = Colormap::kInferno;
    /// Share of the height given to the spectrum.
    float split_ = 0.5F;
    /// Span at the beginning of a drag.
    Span dragged_;
    Engine engine_;
};

}  // namespace specan
