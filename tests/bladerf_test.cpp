// Runs the engine against the bladeRF driver, linked to a fake libbladeRF.

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <string>

#include "engine/engine.hpp"
#include "fake_bladerf.hpp"
#include "radio/bladerf/blade_rf.hpp"

using namespace specan;
using namespace std::chrono_literals;

namespace {

std::unique_ptr<Radio> connect() {
    return std::make_unique<BladeRf>();
}

Settings with_span(Span span, SampleFormat format = SampleFormat::kSc16Q11) {
    Settings settings;
    settings.span = span;
    settings.format = format;
    return settings;
}

bool shows_tone(const Spectrum& spectrum) {
    const auto strongest = std::ranges::max_element(spectrum.mean);
    const auto bin = static_cast<std::size_t>(strongest - spectrum.mean.begin());
    return std::abs(spectrum.frequency(bin) - fake_bladerf::kTone) <= spectrum.bin_width &&
           std::abs(*strongest - fake_bladerf::kToneLevel) < 2.0F;
}

/// Counts spectra of a span that do not show the tone where it belongs, leaving
/// out the first sweep, in which an oscillator may obscure it.
int mislabeled_spectra(Engine& engine, const Settings& settings) {
    engine.apply(settings);
    const auto deadline = std::chrono::steady_clock::now() + 20s;
    int seen = 0;
    int mislabeled = 0;
    while (seen < 12) {
        REQUIRE(std::chrono::steady_clock::now() < deadline);
        const auto spectrum = engine.next_spectrum(100ms);
        const Status status = engine.status();
        if (spectrum == nullptr || !spectrum->complete || !status.radio) {
            continue;
        }
        const Span span = settings.span.fit(status.radio->frequency);
        const double tolerance = 2.0 * spectrum->bin_width;
        const bool current =
            std::abs(spectrum->start - span.start) <= tolerance &&
            std::abs(spectrum->stop() - span.stop) <= tolerance &&
            std::ranges::none_of(spectrum->mean, [](float level) { return std::isnan(level); });
        if (current && ++seen > 2 && !shows_tone(*spectrum)) {
            ++mislabeled;
        }
    }
    return mislabeled;
}

std::string failure(const std::function<void()>& action) {
    try {
        action();
    } catch (const RadioError& error) {
        return error.what();
    }
    return "";
}

}  // namespace

TEST_CASE("every board is driven by the rules") {
    fake_bladerf::Behavior board;
    SUBCASE("bladeRF 2.0 micro") {}
    SUBCASE("bladeRF x40") {
        board.classic = true;
    }
    SUBCASE("USB 2.0") {
        board.high_speed_usb = true;
    }
    fake_bladerf::behave_like(board);
    {
        Engine engine(with_span(Span::around(1002e6, 5e6)), connect, [] {});
        for (const Span span :
             {Span::around(1002e6, 5e6), Span::around(1001e6, 5e6), Span{800e6, 1300e6},
              Span{850e6, 1400e6}, Span::around(1000.3e6, 1e6)}) {
            CAPTURE(span.start);
            CHECK(mislabeled_spectra(engine, with_span(span)) == 0);
        }
    }
    CHECK(fake_bladerf::violations() == std::vector<std::string>{});
    CHECK(fake_bladerf::times_opened() == 2);
}

TEST_CASE("oversampling is entered and left cleanly") {
    fake_bladerf::behave_like({});
    {
        Engine engine(with_span(Span::around(1002e6, 5e6)), connect, [] {});
        for (const Settings& settings :
             {with_span(Span::around(1010e6, 90e6), SampleFormat::kSc8Q7),
              with_span({700e6, 1400e6}, SampleFormat::kSc8Q7),
              with_span(Span::around(1002e6, 5e6))}) {
            CAPTURE(settings.span.start);
            CHECK(mislabeled_spectra(engine, settings) == 0);
        }
    }
    CHECK(fake_bladerf::violations() == std::vector<std::string>{});
}

TEST_CASE("a full sweep fits into the quick tune slots") {
    fake_bladerf::behave_like({});
    {
        Engine engine(with_span({0.0, 7e9}), connect, [] {});
        CHECK(mislabeled_spectra(engine, with_span({0.0, 7e9})) == 0);
    }
    CHECK(fake_bladerf::violations() == std::vector<std::string>{});
    CHECK(fake_bladerf::times_opened() == 1);
}

TEST_CASE("the engine reconnects after the stream fails") {
    fake_bladerf::behave_like({.failure_seconds = 0.1});
    Engine engine(with_span(Span::around(1002e6, 5e6)), connect, [] {});
    const auto deadline = std::chrono::steady_clock::now() + 20s;
    while (fake_bladerf::times_opened() < 3) {
        REQUIRE(std::chrono::steady_clock::now() < deadline);
        engine.next_spectrum(10ms);
    }
}

TEST_CASE("errors explain themselves") {
    fake_bladerf::behave_like({.library_minor = 6});
    CHECK(failure([] { BladeRf(); }) ==
          "built for libbladeRF 2.5 but 2.6 is installed, please rebuild");

    fake_bladerf::behave_like({});
    CHECK(failure([] { BladeRf("beef"); }) == "no bladeRF with serial number beef is connected");
}

TEST_CASE("blocks outlive their stream and radio") {
    fake_bladerf::behave_like({});
    Block block;
    {
        BladeRf radio;
        radio.configure({.format = SampleFormat::kSc16Q11,
                         .sample_rate = 30'720'000,
                         .bandwidth = 20'000'000,
                         .held_samples = 65536},
                        {}, [](std::size_t) {});
        const Stream stream = radio.start();
        block = stream.blocks->pop_for(5s).value();
        radio.stop();
    }
    CHECK(read_timestamp(block.bytes()) == 0);
    CHECK(SampleClock::calibrate({SampleFormat::kSc16Q11, 2048}, block.bytes()));
    block = {};
    CHECK(fake_bladerf::violations() == std::vector<std::string>{});
}
