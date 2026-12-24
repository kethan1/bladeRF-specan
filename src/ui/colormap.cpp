#include "ui/colormap.hpp"

#include <algorithm>
#include <utility>

namespace specan {
namespace {

using Polynomial = std::array<std::array<float, 3>, 7>;

// Least-squares fits by Matt Zucker, public domain.
constexpr Polynomial INFERNO_FIT = {{
    {0.00021894F, 0.00165100F, -0.01948090F},
    {0.10651342F, 0.56395644F, 3.93271239F},
    {11.60249308F, -3.97285397F, -15.94239411F},
    {-41.70399613F, 17.43639888F, 44.35414520F},
    {77.16293570F, -33.40235894F, -81.80730926F},
    {-71.31942824F, 32.62606426F, 73.20951986F},
    {25.13112622F, -12.24266895F, -23.07032500F},
}};
constexpr Polynomial VIRIDIS_FIT = {{
    {0.27772733F, 0.00540734F, 0.33409981F},
    {0.10509304F, 1.40461353F, 1.38459016F},
    {-0.33086183F, 0.21484756F, 0.09509516F},
    {-4.63423050F, -5.79910097F, -19.33244096F},
    {6.22826994F, 14.17993337F, 56.69055260F},
    {4.77638500F, -13.74514538F, -65.35303263F},
    {-5.43545586F, 4.64585261F, 26.31243525F},
}};

ImU32 evaluate(const Polynomial& polynomial, float value) {
    std::array<float, 3> rgb{};
    for (std::size_t term = polynomial.size(); term-- > 0;) {
        for (std::size_t channel = 0; channel < rgb.size(); ++channel) {
            rgb[channel] = rgb[channel] * value + polynomial[term][channel];
        }
    }
    return ImGui::ColorConvertFloat4ToU32({rgb[0], rgb[1], rgb[2], 1.0F});
}

} // namespace

std::string_view name(Colormap map) {
    switch (map) {
    case Colormap::inferno:
        return "Inferno";
    case Colormap::viridis:
        return "Viridis";
    case Colormap::gray:
        return "Gray";
    }
    std::unreachable();
}

ImU32 color(Colormap map, float value) {
    const float limited = std::clamp(value, 0.0F, 1.0F);
    switch (map) {
    case Colormap::inferno:
        return evaluate(INFERNO_FIT, limited);
    case Colormap::viridis:
        return evaluate(VIRIDIS_FIT, limited);
    case Colormap::gray:
        return ImGui::ColorConvertFloat4ToU32({limited, limited, limited, 1.0F});
    }
    std::unreachable();
}

std::array<ImU32, COLOR_TABLE_SIZE> color_table(Colormap map) {
    std::array<ImU32, COLOR_TABLE_SIZE> table{};
    for (std::size_t n = 0; n < table.size(); ++n) {
        table[n] = color(map, static_cast<float>(n) / static_cast<float>(table.size() - 1));
    }
    return table;
}

} // namespace specan
