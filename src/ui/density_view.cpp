#include "ui/density_view.hpp"

#include <tuple>

#include "specan_assets.hpp"

namespace specan {
namespace {

/// Contribution of a new spectrum relative to what is already shown.
constexpr float kWeight = 0.05F;

constexpr std::size_t kShareTexture = 0;
constexpr std::size_t kColorTexture = 1;

}  // namespace

DensityView::DensityView()
    : raster_(specan_assets::density_frag,
              {{"shares", GL_R32F, GL_RED, GL_FLOAT, Density::kMaxColumns, Density::kLevels},
               {"colors", GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kColorTableSize, 1}}) {}

void DensityView::update(const DensityMap& map) {
    const auto counts = map.density.counts();
    if (std::tie(start_, width_) != std::tie(map.start, map.width) ||
        shares_.size() != counts.size()) {
        shares_.assign(counts.size(), 0.0F);
        start_ = map.start;
        width_ = map.width;
    }
    const float scale = kWeight / static_cast<float>(map.samples_per_column);
    for (std::size_t n = 0; n < shares_.size(); ++n) {
        shares_[n] = shares_[n] * (1.0F - kWeight) + static_cast<float>(counts[n]) * scale;
    }
}

void DensityView::draw(ImDrawList& list, ImVec2 min, ImVec2 max, const Span& span,
                       const Levels& levels, Colormap colors) {
    if (shares_.empty()) {
        return;
    }
    const std::size_t columns = shares_.size() / Density::kLevels;
    const auto column = [&](double hz) {
        return static_cast<float>((hz - start_) / width_ * static_cast<double>(columns));
    };
    raster_.upload(kShareTexture, 0, static_cast<int>(columns), Density::kLevels, shares_.data());
    raster_.upload(kColorTexture, 0, kColorTableSize, 1, color_table(colors).data());
    raster_.draw(list, min, max,
                 {{"left", column(span.start)},
                  {"right", column(span.stop)},
                  {"columns", static_cast<float>(columns)},
                  {"bottom", levels.bottom()},
                  {"top", levels.top},
                  {"levelsPerOctave", static_cast<float>(Density::kLevelsPerOctave)}});
}

}  // namespace specan
