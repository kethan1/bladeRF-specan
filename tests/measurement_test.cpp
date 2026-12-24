// Runs the engine against the simulated radio and its known signals.

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

#include "engine/engine.hpp"
#include "radio/simulator/simulator.hpp"

using namespace specan;
using namespace std::chrono_literals;

namespace {

/// An unmodulated carrier and its level at the default gain.
constexpr double kCarrier = 1090e6;
constexpr float kCarrierLevel = -58.0F;

using SpectrumPtr = std::shared_ptr<const Spectrum>;

std::unique_ptr<Radio> simulate() {
    return std::make_unique<Simulator>();
}

Settings with_span(Span span) {
    Settings settings;
    settings.span = span;
    return settings;
}

SpectrumPtr wait_for(Engine& engine, const std::function<bool(const Spectrum&)>& condition) {
    const auto deadline = std::chrono::steady_clock::now() + 20s;
    while (std::chrono::steady_clock::now() < deadline) {
        const auto spectrum = engine.next_spectrum(100ms);
        if (spectrum != nullptr && condition(*spectrum)) {
            return spectrum;
        }
    }
    FAIL("timed out");
    return nullptr;
}

SpectrumPtr next(Engine& engine) {
    return wait_for(engine, [](const Spectrum& spectrum) { return spectrum.complete; });
}

/// The next spectrum of `span` without bins that are yet to be measured.
SpectrumPtr next_of(Engine& engine, Span span) {
    return wait_for(engine, [&](const Spectrum& s) {
        return s.complete && std::abs(s.start - span.start) <= s.bin_width &&
               std::ranges::none_of(s.mean, [](float level) { return std::isnan(level); });
    });
}

void check_carrier(const Spectrum& spectrum, float level = kCarrierLevel) {
    const auto strongest = std::ranges::max_element(spectrum.mean);
    const auto bin = static_cast<std::size_t>(strongest - spectrum.mean.begin());
    CAPTURE(spectrum.frequency(bin));
    CHECK(std::abs(spectrum.frequency(bin) - kCarrier) <= spectrum.bin_width);
    CHECK(std::abs(*strongest - level) < 2.0F);
}

}  // namespace

TEST_CASE("real-time spectra show signals where they are") {
    const Span span = Span::around(1092e6, 10e6);
    Engine engine(with_span(span), simulate, [] {});
    for (int n = 0; n < 10; ++n) {
        const auto spectrum = next(engine);
        CHECK(std::abs(spectrum->start - span.start) <= spectrum->bin_width);
        CHECK(std::abs(spectrum->stop() - span.stop) <= spectrum->bin_width);
        check_carrier(*spectrum);
    }
}

TEST_CASE("retuning never mislabels a spectrum") {
    Engine engine(with_span(Span::around(kCarrier, 10e6)), simulate, [] {});
    for (int step = 1; step < 20; ++step) {
        engine.apply(with_span(Span::around(kCarrier + (step % 5 - 2) * 1e6, 10e6)));
        for (int n = 0; n < 3; ++n) {
            check_carrier(*next(engine));
        }
    }
}

TEST_CASE("processing can be changed at any time") {
    Settings settings = with_span(Span::around(kCarrier, 10e6));
    Engine engine(settings, simulate, [] {});
    for (const auto interval : {100ms, 5ms, 40ms}) {
        for (const Window window : kWindows) {
            for (const Overlap overlap : kOverlaps) {
                settings.interval = interval;
                settings.window = window;
                settings.overlap = overlap;
                settings.density = overlap != Overlap::kNone;
                engine.apply(settings);
                check_carrier(*next(engine));
            }
        }
    }
}

TEST_CASE("eight-bit samples double the real-time bandwidth") {
    // Weak signals need gain to rise above the coarser quantisation.
    constexpr int kGain = 60;
    Settings settings = with_span(Span::around(1070e6, 90e6));
    settings.format = SampleFormat::kSc8Q7;
    settings.gain = kGain;
    Engine engine(settings, simulate, [] {});
    for (int n = 0; n < 5; ++n) {
        check_carrier(*next(engine), kCarrierLevel + kGain - 30);
    }
    const Status status = engine.status();
    CHECK(rx_config(status.plan.value()).sample_rate == 122'880'000);
}

TEST_CASE("density maps count every sample") {
    Engine engine(with_span(Span::around(kCarrier, 10e6)), simulate, [] {});
    const auto spectrum = next(engine);
    REQUIRE(spectrum->density);
    const Density& density = spectrum->density->density;
    for (std::size_t column = 0; column < density.columns(); ++column) {
        std::uint32_t total = 0;
        for (std::size_t level = 0; level < Density::kLevels; ++level) {
            total += density.counts()[level * density.columns() + column];
        }
        REQUIRE(total == spectrum->density->samples_per_column);
    }
}

TEST_CASE("sweeps are seamless and free of retuning artifacts") {
    const Span span{980e6, 1880e6};
    Engine engine(with_span(span), simulate, [] {});
    for (int n = 0; n < 5; ++n) {
        const auto spectrum = next_of(engine, span);
        CHECK(std::abs(spectrum->stop() - span.stop) <= spectrum->bin_width);
        check_carrier(*spectrum);

        float loudest_noise = -1000.0F;
        for (std::size_t bin = 0; bin < spectrum->peak.size(); ++bin) {
            if (std::abs(spectrum->frequency(bin) - kCarrier) > 1e6) {
                loudest_noise = std::max(loudest_noise, spectrum->peak[bin]);
            }
        }
        CHECK(loudest_noise < -85.0F);
    }
}

TEST_CASE("sweeps have no blind spots") {
    const Span span{1000e6, 1200e6};
    const Settings settings = with_span(span);
    const auto plan = std::get<SweepPlan>(*make_plan(settings, Simulator().capabilities()));
    Engine engine(settings, simulate, [] {});

    const auto before = next_of(engine, span);
    std::vector<std::size_t> obscured;
    for (const auto& hop : plan.hops) {
        const double offset = static_cast<double>(hop.center) - before->start;
        const auto bin = static_cast<std::size_t>(std::llround(offset / before->bin_width));
        if (offset >= 0.0 && bin < before->mean.size()) {
            obscured.push_back(bin);
        }
    }
    // Noise is never the same twice, so every bin that is measured changes.
    wait_for(engine, [&](const Spectrum& after) {
        return std::ranges::all_of(
            obscured, [&](std::size_t bin) { return after.mean[bin] != before->mean[bin]; });
    });
}

TEST_CASE("switching between modes keeps running") {
    Engine engine(with_span(Span::around(kCarrier, 10e6)), simulate, [] {});
    for (const double width : {300e6, 1e6, 100e6, 40e6}) {
        const Span span = Span::around(kCarrier + width / 10.0, width);
        engine.apply(with_span(span));
        check_carrier(*next_of(engine, span));
    }
}

TEST_CASE("missing radios are retried") {
    std::atomic<int> attempts = 0;
    const auto connect = [&]() -> std::unique_ptr<Radio> {
        if (attempts++ == 0) {
            throw RadioError("not there yet");
        }
        return simulate();
    };
    Engine engine(with_span(Span::around(kCarrier, 1e6)), connect, [] {});
    CHECK(next(engine) != nullptr);
    CHECK(attempts == 2);
}
