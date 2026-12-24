#include <doctest/doctest.h>

#include <cmath>
#include <limits>
#include <span>
#include <vector>

#include "ui/colormap.hpp"
#include "ui/markers.hpp"
#include "ui/scale.hpp"
#include "ui/traces.hpp"
#include "ui/units.hpp"

using namespace specan;

namespace {

constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();

Spectrum spectrum(const std::vector<float>& levels) {
    Spectrum result;
    result.start = 100.0;
    result.bin_width = 10.0;
    result.mean = levels;
    result.peak = levels;
    result.complete = true;
    return result;
}

} // namespace

TEST_CASE("frequencies are parsed the way people write them") {
    CHECK(units::parse_frequency("2.4G") == doctest::Approx(2.4e9));
    CHECK(units::parse_frequency("433.92 MHz") == doctest::Approx(433.92e6));
    CHECK(units::parse_frequency("10k") == doctest::Approx(10e3));
    CHECK(units::parse_frequency("50 hz") == doctest::Approx(50.0));
    CHECK(units::parse_frequency(" 100 ") == doctest::Approx(100e6));
    for (const char* text : {"", "Hz", "abc", "-5M", "inf", "nan", "G", "1.2.3M"}) {
        CAPTURE(text);
        CHECK_FALSE(units::parse_frequency(text));
    }
}

TEST_CASE("frequencies are written with fitting precision") {
    CHECK(units::format_frequency(100.25e6, 1e3) == "100.250 MHz");
    CHECK(units::format_frequency(2.4e9, 1e6) == "2.400 GHz");
    CHECK(units::format_frequency(0.0, 1.0) == "0 Hz");
}

TEST_CASE("bandwidths are written with three digits") {
    CHECK(units::format_bandwidth(22'500.0) == "22.5 HZ");
    CHECK(units::format_bandwidth(61.44e6) == "61.4 MHz");
    CHECK(units::format_bandwidth(999.9) == "1.00 HZ");
    CHECK(units::format_bandwidth(-9e6) == "-9.00 MHz");
    CHECK(units::format_bandwidth(7.0) == "7 Hz");
}

TEST_CASE("scales convert back and forth and have round ticks") {
    const Scale levels(-20.0, -120.0, 50.0F, 450.0F);
    CHECK(levels.position(-20.0) == 50.0F);
    CHECK(levels.position(-120.0) == 450.0F);
    CHECK(levels.value(levels.position(-77.0)) == doctest::Approx(-77.0));

    const Scale frequencies(88e6, 108e6, 0.0F, 1000.0F);
    const auto [step, ticks] = frequencies.ticks(90.0F);
    CHECK(step == 2e6);
    CHECK(ticks.size() == 11);
    CHECK(ticks.front() == 88e6);
}

TEST_CASE("fitted levels contain the noise floor and the strongest signal") {
    std::vector<float> levels(100, -103.0F);
    levels.push_back(-31.0F);
    const auto fitted = Levels::fitting(levels);
    REQUIRE(fitted);
    CHECK(fitted->top == -20.0F);
    CHECK(fitted->bottom() == -120.0F);

    levels.push_back(NOT_A_NUMBER);
    CHECK_FALSE(Levels::fitting(levels));
    CHECK_FALSE(Levels::fitting({}));
}

TEST_CASE("bins are found by frequency") {
    const Grid grid{100.0, 10.0, 5};
    CHECK(grid.nearest(114.0) == 1);
    CHECK_FALSE(grid.nearest(94.9));
    CHECK_FALSE(grid.nearest(200.0));
    CHECK(grid.bins_between(0.0, 125.0) == std::pair<std::size_t, std::size_t>(0, 3));
    CHECK(grid.bins_between(120.0, 900.0) == std::pair<std::size_t, std::size_t>(2, 5));
    const auto [first, last] = grid.bins_between(500.0, 900.0);
    CHECK(first == last);
}

TEST_CASE("holds keep extremes and ignore missing bins") {
    Traces traces;
    traces.update(spectrum({-50.0F, NOT_A_NUMBER}));
    traces.update(spectrum({-70.0F, -90.0F}));
    traces.update(spectrum({-60.0F, NOT_A_NUMBER}));
    CHECK(traces.levels(TraceKind::max_hold)[0] == -50.0F);
    CHECK(traces.levels(TraceKind::min_hold)[0] == -70.0F);
    CHECK(traces.levels(TraceKind::max_hold)[1] == -90.0F);
    CHECK(traces.levels(TraceKind::live)[0] == -60.0F);
    CHECK_FALSE(traces.level_at(110.0));
}

TEST_CASE("changing the frequencies starts traces over") {
    Traces traces;
    traces.update(spectrum({-10.0F, -10.0F}));
    traces.update(spectrum({-80.0F, -80.0F, -80.0F}));
    CHECK(traces.levels(TraceKind::max_hold)[0] == -80.0F);
    CHECK(traces.levels(TraceKind::average)[0] == doctest::Approx(-80.0).epsilon(1e-3));
}

TEST_CASE("markers step between signals and skip noise") {
    Traces traces;
    traces.update(
        spectrum({-90.0F, -40.0F, -88.0F, -85.0F, -91.0F, -60.0F, -58.0F, -90.0F, -89.0F}));
    Markers markers;
    markers.place_on_peak(traces, 0.0, 1000.0);
    REQUIRE(markers.frequencies().size() == 1);
    CHECK(markers.frequencies()[0] == 110.0);

    markers.step(traces, Markers::Direction::higher);
    CHECK(markers.frequencies()[0] == 160.0);
    markers.step(traces, Markers::Direction::higher);
    CHECK(markers.frequencies()[0] == 160.0);
    markers.step(traces, Markers::Direction::lower);
    CHECK(markers.frequencies()[0] == 110.0);
}

TEST_CASE("placing moves the active marker") {
    Markers markers;
    markers.place(1.0);
    markers.add(2.0);
    markers.activate(0);
    markers.place(3.0);
    CHECK(markers.frequencies()[0] == 3.0);
    CHECK(markers.frequencies()[1] == 2.0);
}

TEST_CASE("lightness rises along every color map") {
    for (const Colormap map : COLORMAPS) {
        CAPTURE(name(map));
        const auto lightness = [&](int step) {
            const ImVec4 c =
                ImGui::ColorConvertU32ToFloat4(color(map, static_cast<float>(step) / 16.0F));
            return 0.2126F * c.x + 0.7152F * c.y + 0.0722F * c.z;
        };
        for (int step = 0; step < 16; ++step) {
            CHECK(lightness(step) < lightness(step + 1));
        }
    }
}
