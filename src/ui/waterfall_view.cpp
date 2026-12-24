#include "ui/waterfall_view.hpp"

#include <algorithm>
#include <cmath>

#include "specan_assets.hpp"

namespace specan {
namespace {

constexpr std::size_t kMaxBins = 4096;
constexpr std::size_t kCapacity = 2048;

constexpr std::size_t kLevelTexture = 0;
constexpr std::size_t kExtentTexture = 1;
constexpr std::size_t kColorTexture = 2;

}  // namespace

WaterfallView::WaterfallView()
    : raster_(specan_assets::waterfall_frag,
              {{"levels", GL_R32F, GL_RED, GL_FLOAT, kMaxBins, kCapacity},
               {"extents", GL_RGBA32F, GL_RGBA, GL_FLOAT, 1, kCapacity},
               {"colors", GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kColorTableSize, 1}}),
      lines_(kCapacity) {}

void WaterfallView::push(const Spectrum& spectrum) {
    const std::size_t group = (spectrum.peak.size() + kMaxBins - 1) / kMaxBins;
    std::vector<float> levels;
    levels.reserve(kMaxBins);
    for (std::size_t first = 0; first < spectrum.peak.size(); first += group) {
        const std::size_t end = std::min(first + group, spectrum.peak.size());
        float strongest = std::numeric_limits<float>::lowest();
        for (std::size_t bin = first; bin < end; ++bin) {
            strongest = std::fmax(strongest, spectrum.peak[bin]);
        }
        levels.push_back(strongest);
    }

    const double start = spectrum.start - spectrum.bin_width / 2.0;
    const double width = static_cast<double>(levels.size() * group) * spectrum.bin_width;
    newest_ = (newest_ + 1) % kCapacity;
    lines_[newest_] = {{start, start + width}, levels.size()};
    raster_.upload(kLevelTexture, static_cast<int>(newest_), static_cast<int>(levels.size()), 1,
                   levels.data());
}

void WaterfallView::clear() {
    std::ranges::fill(lines_, Line{});
}

void WaterfallView::draw(ImDrawList& list, ImVec2 min, ImVec2 max, const Span& span,
                         const Levels& levels, Colormap colors) {
    const auto position = [&](double hz) {
        return static_cast<float>((hz - span.start) / span.width());
    };
    std::vector<std::array<float, 4>> extents(kCapacity);
    std::ranges::transform(lines_, extents.begin(), [&](const Line& line) {
        return std::array{position(line.span.start), position(line.span.stop),
                          static_cast<float>(line.bins), 0.0F};
    });
    raster_.upload(kExtentTexture, 0, 1, kCapacity, extents.data());
    raster_.upload(kColorTexture, 0, kColorTableSize, 1, color_table(colors).data());

    const float lines = (max.y - min.y) * ImGui::GetIO().DisplayFramebufferScale.y;
    raster_.draw(list, min, max,
                 {{"bottom", levels.bottom()},
                  {"top", levels.top},
                  {"lines", lines},
                  {"newest", static_cast<float>(newest_)}});
}

}  // namespace specan
