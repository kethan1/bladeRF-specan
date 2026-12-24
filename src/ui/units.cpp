#include "ui/units.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <format>
#include <utility>

namespace specan::units {
namespace {

constexpr std::array kUnits = {Unit{1e9, "GHz"}, Unit{1e6, "MHz"}, Unit{1e3, "kHz"},
                               Unit{1.0, "Hz"}};

constexpr std::array<std::pair<char, double>, 3> kPrefixes = {{{'g', 1e9}, {'m', 1e6}, {'k', 1e3}}};

std::string_view trim(std::string_view text) {
    const auto is_space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    while (!text.empty() && is_space(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && is_space(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

}  // namespace

Unit unit_for(double hz) {
    const auto fits = [&](const Unit& unit) { return std::abs(hz) >= unit.hertz; };
    const auto unit = std::ranges::find_if(kUnits, fits);
    return unit == kUnits.end() ? kUnits.back() : *unit;
}

int decimals(const Unit& unit, double resolution) {
    const double steps = unit.hertz / std::max(resolution, 1.0);
    return static_cast<int>(std::max(std::ceil(std::log10(steps)), 0.0));
}

std::optional<double> parse_frequency(std::string_view text) {
    std::string lowered(trim(text));
    std::ranges::transform(lowered, lowered.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::string_view number = lowered;

    double unit = 1e6;
    if (number.ends_with("hz")) {
        number.remove_suffix(2);
        unit = 1.0;
    }
    for (const auto& [letter, factor] : kPrefixes) {
        if (number.ends_with(letter)) {
            number.remove_suffix(1);
            unit = factor;
            break;
        }
    }
    number = trim(number);

    double value = 0.0;
    const char* end = number.data() + number.size();
    const auto [rest, error] = std::from_chars(number.data(), end, value);
    if (error != std::errc() || rest != end || !std::isfinite(value) || value < 0.0) {
        return std::nullopt;
    }
    return value * unit;
}

std::string format_frequency(double hz, double resolution) {
    const Unit unit = unit_for(hz);
    return std::format("{:.{}f} {}", hz / unit.hertz, decimals(unit, resolution), unit.name);
}

std::string format_bandwidth(double hz) {
    const auto exponent = [](double value) {
        return std::floor(std::log10(std::max(std::abs(value), 1.0)));
    };
    const double magnitude = std::pow(10.0, exponent(hz) - 2.0);
    const double rounded = std::round(hz / magnitude) * magnitude;

    // Rounding can carry over into the next larger unit.
    const Unit unit = unit_for(rounded);
    const double value = rounded / unit.hertz;
    const int digits = unit.hertz > 1.0 ? static_cast<int>(2.0 - exponent(value)) : 0;
    return std::format("{:.{}f} {}", value, digits, unit.name);
}

}  // namespace specan::units
