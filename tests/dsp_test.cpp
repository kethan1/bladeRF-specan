#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <vector>

#include "dsp/decibel.hpp"
#include "dsp/density.hpp"
#include "dsp/detector.hpp"
#include "dsp/spectrum_estimator.hpp"
#include "dsp/window.hpp"

using namespace specan;

namespace {

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();

std::vector<Iq<std::int16_t>> tone(std::size_t size, double bin, double amplitude) {
    std::vector<Iq<std::int16_t>> samples(size);
    for (std::size_t n = 0; n < size; ++n) {
        const double phase =
            2.0 * std::numbers::pi * bin * static_cast<double>(n) / static_cast<double>(size);
        samples[n] = {static_cast<std::int16_t>(std::lround(amplitude * std::cos(phase))),
                      static_cast<std::int16_t>(std::lround(amplitude * std::sin(phase)))};
    }
    return samples;
}

float level_of_tone(Window window, double tone_bin, std::size_t bin) {
    const auto samples = tone(1024, tone_bin, 2047.0);
    SpectrumEstimator estimator(1024, window, 2047.0F);
    estimator.load<std::int16_t>(0, samples);
    return decibels(estimator.estimate()[bin]);
}

}  // namespace

TEST_CASE("windows sum to one and have the stated noise bandwidth") {
    for (const Window window : kWindows) {
        CAPTURE(name(window));
        double sum = 0.0;
        double energy = 0.0;
        for (const double coefficient : window_coefficients(window, 4096)) {
            sum += coefficient;
            energy += coefficient * coefficient;
        }
        CHECK(sum == doctest::Approx(1.0).epsilon(1e-6));
        CHECK(energy * 4096.0 == doctest::Approx(noise_bandwidth(window)).epsilon(1e-4));
    }
    CHECK(noise_bandwidth(Window::kHann) == doctest::Approx(1.5));
}

TEST_CASE("a full-scale tone reads 0 dBFS") {
    for (const Window window : kWindows) {
        CAPTURE(name(window));
        CHECK(std::abs(level_of_tone(window, 100.0, 100)) < 0.01F);
    }
    CHECK(std::abs(level_of_tone(Window::kFlatTop, 100.5, 100)) < 0.05F);
}

TEST_CASE("frames can be loaded in pieces") {
    const auto samples = tone(1024, 33.3, 1000.0);
    const std::span<const Iq<std::int16_t>> all = samples;
    SpectrumEstimator estimator(1024, Window::kHann, 2048.0F);

    estimator.load(0, all);
    const auto whole = estimator.estimate();
    const std::vector<float> expected(whole.begin(), whole.end());

    estimator.load(508, all.subspan(508));
    estimator.load(0, all.first(7));
    estimator.load(7, all.subspan(7, 501));
    const auto pieces = estimator.estimate();
    CHECK(std::vector<float>(pieces.begin(), pieces.end()) == expected);
}

TEST_CASE("decibels match the exact conversion") {
    for (int tenths = -2000; tenths <= 400; ++tenths) {
        const float db = static_cast<float>(tenths) / 10.0F;
        CAPTURE(db);
        REQUIRE(std::abs(decibels(std::pow(10.0F, db / 10.0F)) - db) < 1e-3F);
        REQUIRE(std::abs(decibels(power_ratio(db)) - db) < 2e-3F);
    }
    CHECK(decibels(0.0F) < -300.0F);
    CHECK(std::isfinite(decibels(0.0F)));
}

TEST_CASE("averaging is done on power and skips missing levels") {
    std::array average = {kNaN, 1.0F, 1.0F};
    average_power(std::array{-10.0F, -200.0F, kNaN}, 0.5F, average);
    CHECK(average[0] == doctest::Approx(0.1).epsilon(1e-3));
    CHECK(average[1] == doctest::Approx(0.5).epsilon(1e-3));
    CHECK(average[2] == 1.0F);
}

TEST_CASE("bridging interpolates and leaves edges alone") {
    std::array power = {1.0F, 9.0F, 9.0F, 9.0F, 5.0F};
    bridge(power, 2, 1);
    CHECK(power == std::array{1.0F, 2.0F, 3.0F, 4.0F, 5.0F});

    std::array narrow = {1.0F, 9.0F, 1.0F};
    bridge(narrow, 0, 1);
    bridge(narrow, 2, 1);
    CHECK(narrow == std::array{1.0F, 9.0F, 1.0F});
}

TEST_CASE("merged detectors match a single one") {
    const std::array<std::array<float, 4>, 3> frames = {
        {{1.0F, 2.0F, 3.0F, 4.0F}, {4.0F, 0.0F, 1.0F, 2.0F}, {1.0F, 1.0F, 5.0F, 0.0F}}};
    Detector single(4);
    Detector merged(4);
    for (const auto& frame : frames) {
        single.add(frame);
        Detector part(4);
        part.add(frame);
        merged.merge(part);
    }
    for (const Detector* detector : {&single, &merged}) {
        std::array<float, 4> mean{};
        std::array<float, 4> peak{};
        detector->read(mean, peak);
        CHECK(detector->frames() == 3);
        CHECK(mean == std::array{3.0F, 2.0F, 2.0F, 1.0F});
        CHECK(peak == std::array{5.0F, 4.0F, 4.0F, 2.0F});
    }
}

TEST_CASE("density levels descend with power") {
    CHECK(Density::level(2.0F) == 0);
    CHECK(Density::level(1.0F) == 0);
    CHECK(Density::level(0.5F) == Density::kLevelsPerOctave);
    CHECK(Density::level(0.0F) == Density::kLevels - 1);
}

TEST_CASE("density columns are ordered by frequency") {
    DensityCounter counter(4);
    Density density(4);
    counter.add(std::array{1.0F, 0.5F, 0.25F, 0.125F});
    counter.move_into(density);
    const std::array<std::size_t, 4> expected = {8, 12, 0, 4};
    for (std::size_t column = 0; column < 4; ++column) {
        CHECK(density.counts()[column * Density::kLevels + expected[column]] == 1);
    }
}

TEST_CASE("density counters start over when moved and never overflow") {
    constexpr std::uint32_t kSpectra = 70'000;
    DensityCounter counter(2);
    Density density(2);
    for (std::uint32_t n = 0; n < kSpectra; ++n) {
        counter.add(std::array{1.0F, 1.0F});
    }
    counter.move_into(density);
    counter.move_into(density);
    CHECK(density.counts()[0] == kSpectra);
    CHECK(std::accumulate(density.counts().begin(), density.counts().end(), 0U) == 2 * kSpectra);
}
