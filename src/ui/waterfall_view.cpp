#include "ui/waterfall_view.hpp"

#include <algorithm>
#include <cmath>

#include "specan_assets.hpp"

namespace specan {
namespace {

constexpr std::size_t MAX_BINS = 4096;
constexpr std::size_t CAPACITY = 2048;

constexpr std::size_t LEVEL_TEXTURE = 0;
constexpr std::size_t EXTENT_TEXTURE = 1;
constexpr std::size_t COLOR_TEXTURE = 2;

} // namespace

WaterfallView::WaterfallView()
    : raster_(specan_assets::waterfall_frag,
              {{"levels", GL_R32F, GL_RED, GL_FLOAT, MAX_BINS, CAPACITY},
               {"extents", GL_RGBA32F, GL_RGBA, GL_FLOAT, 1, CAPACITY},
               {"colors", GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, COLOR_TABLE_SIZE, 1}}),
      lines_(CAPACITY) {}

void WaterfallView::push(const Spectrum& spectrum) {
    const std::size_t group = (spectrum.peak.size() + MAX_BINS - 1) / MAX_BINS;
    std::vector<float> levels;
    levels.reserve(MAX_BINS);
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
    newest_ = (newest_ + 1) % CAPACITY;
    lines_[newest_] = {{start, start + width}, levels.size()};
    raster_.upload(LEVEL_TEXTURE, static_cast<int>(newest_), static_cast<int>(levels.size()), 1,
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
    std::vector<std::array<float, 4>> extents(CAPACITY);
    std::ranges::transform(lines_, extents.begin(), [&](const Line& line) {
        return std::array{position(line.span.start), position(line.span.stop),
                          static_cast<float>(line.bins), 0.0F};
    });
    raster_.upload(EXTENT_TEXTURE, 0, 1, CAPACITY, extents.data());
    raster_.upload(COLOR_TEXTURE, 0, COLOR_TABLE_SIZE, 1, color_table(colors).data());

    const float lines = (max.y - min.y) * ImGui::GetIO().DisplayFramebufferScale.y;
    raster_.draw(list, min, max,
                 {{"bottom", levels.bottom()},
                  {"top", levels.top},
                  {"lines", lines},
                  {"newest", static_cast<float>(newest_)}});
}

} // namespace specan
