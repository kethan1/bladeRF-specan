#pragma once

#include <optional>
#include <string>
#include <string_view>

/// Reading and writing frequencies the way people do.
namespace specan::units {

struct Unit {
    double hertz;
    std::string_view name;
};

/// Largest unit that does not make `hz` a fraction.
Unit unit_for(double hz);

/// Decimals needed to tell values `resolution` hertz apart when written in `unit`.
int decimals(const Unit& unit, double resolution);

/// Parses `2.4G`, `433.92 MHz` or `10k`. Bare numbers are megahertz.
std::optional<double> parse_frequency(std::string_view text);

/// Formats `hz` with as many decimals as `resolution` calls for.
std::string format_frequency(double hz, double resolution);

/// Formats a bandwidth or rate to three significant digits.
std::string format_bandwidth(double hz);

}  // namespace specan::units
