#pragma once

#include <vector>

#include "engine/output.hpp"
#include "radio/span.hpp"
#include "ui/colormap.hpp"
#include "ui/raster.hpp"
#include "ui/scale.hpp"

namespace specan {

// Shows how often each level occurs, fading out over time.
class DensityView {
  public:
    DensityView();

    void update(const DensityMap& map);
    void clear() {
        shares_.clear();
    }
    void draw(ImDrawList& list, ImVec2 min, ImVec2 max, const Span& span, const Levels& levels,
              Colormap colors);

  private:
    Raster raster_;
    // Recent share of time of each column, repeated for every level.
    std::vector<float> shares_;
    double start_ = 0.0;
    double width_ = 0.0;
};

} // namespace specan
