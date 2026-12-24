#pragma once

#include <array>
#include <vector>

#include "engine/output.hpp"
#include "radio/span.hpp"
#include "ui/colormap.hpp"
#include "ui/raster.hpp"
#include "ui/scale.hpp"

namespace specan {

/// Scrolling history of spectra, one line each.
///
/// Every line remembers its own frequencies, so earlier lines stay in place when
/// the span changes.
class WaterfallView {
public:
    WaterfallView();

    void push(const Spectrum& spectrum);
    void clear();
    void draw(ImDrawList& list, ImVec2 min, ImVec2 max, const Span& span, const Levels& levels,
              Colormap colors);

private:
    struct Line {
        Span span;
        std::size_t bins = 0;
    };

    Raster raster_;
    std::vector<Line> lines_;
    std::size_t newest_ = 0;
};

}  // namespace specan
