// Runs the engine against the bladeRF driver, linked to a fake libbladeRF.

#include "radio/bladerf/blade_rf.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <cmath>
#include <format>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "engine/engine.hpp"
#include "support/fake_bladerf.hpp"
#include "support/sweep_collector.hpp"

using namespace specan;
using namespace std::chrono_literals;

namespace {

const std::vector<std::string> NOTHING;

constexpr std::uint64_t KHZ = 1'000;
constexpr std::uint64_t MHZ = 1'000'000;

std::unique_ptr<Radio> open_fake() {
    return std::make_unique<BladeRf>();
}

SweepConfig sweep_of(FrequencyRange range, SampleFormat format = SampleFormat::sc16_q11) {
    SweepConfig config;
    config.ranges = {range};
    config.format = format;
    return config;
}

bool shows_tone(const test::Sweep& sweep) {
    const std::size_t bin = sweep.strongest_bin();
    return std::abs(sweep.frequency(bin) - fake_bladerf::TONE) <= sweep.layout->bin_width_hz &&
           std::abs(sweep.levels_db[bin] - fake_bladerf::TONE_LEVEL) < 2.0;
}

// Describes signals where there are none in the first sweeps, and waits until one shows the tone.
// On a busy machine it can be missing for a while, since samples get lost.
std::vector<std::string> wrong_signals(Engine& engine, test::SweepCollector& collector,
                                       const SweepConfig& config) {
    constexpr double LOUD_DB = fake_bladerf::TONE_LEVEL - 40.0;
    engine.configure(config);
    // The plan is replaced once the radio turns out to be another one than expected.
    const auto is_current = [&](const test::Sweep& sweep) {
        return sweep.layout == engine.plan() && sweep.is_complete();
    };

    std::vector<std::string> wrong;
    for (int n = 0; n < 10; ++n) {
        const auto sweep = collector.next(is_current);
        REQUIRE(sweep.has_value());
        const std::size_t bin = sweep->strongest_bin();
        const double distance_hz = std::abs(sweep->frequency(bin) - fake_bladerf::TONE);
        if (sweep->levels_db[bin] > LOUD_DB && distance_hz > 5 * sweep->layout->bin_width_hz) {
            wrong.push_back(std::format("{:.1f} dB at {:.3f} MHz in sweep {}",
                                        sweep->levels_db[bin], sweep->frequency(bin) / 1e6, n));
        }
    }
    const auto right = collector.next(
        [&](const test::Sweep& sweep) { return is_current(sweep) && shows_tone(sweep); });
    if (!right) {
        wrong.emplace_back("no tone");
    }
    return wrong;
}

std::string failure(const std::function<void()>& action) {
    try {
        action();
    } catch (const RadioError& error) {
        return error.what();
    }
    return "";
}

} // namespace

TEST_CASE("every board is driven by the rules", "[bladerf]") {
    const auto board = GENERATE(fake_bladerf::Behavior{}, fake_bladerf::Behavior{.classic = true},
                                fake_bladerf::Behavior{.high_speed_usb = true});
    fake_bladerf::behave_like(board);
    {
        test::SweepCollector collector;
        Engine engine(open_fake, collector);
        // The default range could take a sweep, after which the board has to be opened again.
        engine.configure(sweep_of({999'500 * KHZ, 1'004'500 * KHZ}));
        engine.start();
        for (const FrequencyRange range :
             {FrequencyRange{999'500 * KHZ, 1'004'500 * KHZ},
              FrequencyRange{998'500 * KHZ, 1'003'500 * KHZ}, FrequencyRange{800 * MHZ, 1300 * MHZ},
              FrequencyRange{850 * MHZ, 1400 * MHZ},
              FrequencyRange{999'800 * KHZ, 1'000'800 * KHZ}}) {
            CAPTURE(range.start_hz);
            CHECK(wrong_signals(engine, collector, sweep_of(range)) == NOTHING);
        }
    }
    CHECK(fake_bladerf::violations() == NOTHING);
    CHECK(fake_bladerf::times_opened() == 2);
}

TEST_CASE("oversampling is entered and left cleanly", "[bladerf]") {
    fake_bladerf::behave_like({});
    {
        test::SweepCollector collector;
        Engine engine(open_fake, collector);
        engine.start();
        const FrequencyRange narrow{999'500 * KHZ, 1'004'500 * KHZ};
        for (const SweepConfig& config :
             {sweep_of(narrow), sweep_of({965 * MHZ, 1055 * MHZ}, SampleFormat::sc8_q7),
              sweep_of({700 * MHZ, 1400 * MHZ}, SampleFormat::sc8_q7), sweep_of(narrow)}) {
            CAPTURE(config.ranges[0].start_hz);
            CHECK(wrong_signals(engine, collector, config) == NOTHING);
        }
    }
    CHECK(fake_bladerf::violations() == NOTHING);
}

TEST_CASE("a full sweep fits into the quick tune slots", "[bladerf]") {
    fake_bladerf::behave_like({});
    {
        test::SweepCollector collector;
        Engine engine(open_fake, collector);
        engine.configure(sweep_of({1 * MHZ, 7000 * MHZ}));
        engine.start();
        CHECK(wrong_signals(engine, collector, sweep_of({1 * MHZ, 7000 * MHZ})) == NOTHING);
    }
    CHECK(fake_bladerf::violations() == NOTHING);
    CHECK(fake_bladerf::times_opened() == 1);
}

TEST_CASE("the engine reconnects after the stream fails", "[bladerf]") {
    fake_bladerf::behave_like({.failure_seconds = 0.1});
    test::SweepCollector collector;
    Engine engine(open_fake, collector);
    engine.start();
    const auto deadline = std::chrono::steady_clock::now() + 20s;
    while (fake_bladerf::times_opened() < 3 && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(10ms);
    }
    CHECK(fake_bladerf::times_opened() >= 3);
}

TEST_CASE("errors explain themselves", "[bladerf]") {
    constexpr unsigned BUILT_FOR = (LIBBLADERF_API_VERSION >> 16U) & 0xffU;
    constexpr unsigned INSTALLED = BUILT_FOR >= 6 ? 5 : 6;
    fake_bladerf::behave_like({.library_minor = INSTALLED});
    CHECK(failure([] { BladeRf(); }) ==
          std::format("Built for libbladeRF 2.{}, but 2.{} is installed. Please rebuild.",
                      BUILT_FOR, INSTALLED));

    fake_bladerf::behave_like({});
    CHECK(failure([] { BladeRf("beef"); }) == "No bladeRF with serial number beef is connected.");
}

TEST_CASE("blocks outlive their stream and radio", "[bladerf]") {
    fake_bladerf::behave_like({});
    Block block;
    {
        BladeRf radio;
        radio.configure({.format = SampleFormat::sc16_q11,
                         .sample_rate = 30'720'000,
                         .bandwidth = 20'000'000,
                         .held_samples = 65536},
                        {}, [](std::size_t) {});
        const Stream stream = radio.start();
        block = stream.blocks->pop_for(5s).value();
        radio.stop();
    }
    CHECK(read_timestamp(block.bytes()) == 0);
    CHECK(SampleClock::calibrate({SampleFormat::sc16_q11, 2048}, block.bytes()));
    block = {};
    CHECK(fake_bladerf::violations() == NOTHING);
}
