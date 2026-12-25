// Runs the engine against the simulated radio and its known signals.

#include "engine/engine.hpp"

#include <algorithm>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <chrono>
#include <cmath>
#include <memory>
#include <thread>

#include "radio/simulator/simulator.hpp"
#include "support/sweep_collector.hpp"

using namespace specan;
using namespace std::chrono_literals;
using Catch::Matchers::WithinAbs;

namespace {

constexpr std::uint64_t MHZ = 1'000'000;

// An unmodulated carrier and its level at the default gain.
constexpr double CARRIER = 1090e6;
constexpr double CARRIER_DB = -58.0;

std::unique_ptr<Radio> simulate() {
    return std::make_unique<Simulator>();
}

SweepConfig sweep_of(std::uint64_t start_mhz, std::uint64_t stop_mhz) {
    SweepConfig config;
    config.ranges = {{start_mhz * MHZ, stop_mhz * MHZ}};
    return config;
}

struct Receiver {
    explicit Receiver(const SweepConfig& config, Engine::Connect connect = simulate)
        : engine(std::move(connect), collector) {
        engine.configure(config);
        engine.start();
    }

    test::Sweep next() {
        auto sweep = collector.next_of(engine.plan());
        REQUIRE(sweep.has_value());
        return *std::move(sweep);
    }

    test::SweepCollector collector;
    Engine engine;
};

void check_carrier(const test::Sweep& sweep, double level_db = CARRIER_DB) {
    const std::size_t bin = sweep.strongest_bin();
    CHECK_THAT(sweep.frequency(bin), WithinAbs(CARRIER, sweep.layout->bin_width_hz));
    CHECK_THAT(sweep.levels_db[bin], WithinAbs(level_db, 2.0));
}

template <typename Condition> bool wait_until(Condition condition) {
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    while (std::chrono::steady_clock::now() < deadline) {
        if (condition()) {
            return true;
        }
        std::this_thread::sleep_for(2ms);
    }
    return false;
}

} // namespace

TEST_CASE("real-time spectra show signals where they are", "[engine]") {
    Receiver receiver(sweep_of(1087, 1097));
    REQUIRE(receiver.engine.plan()->is_realtime());
    for (int n = 0; n < 10; ++n) {
        check_carrier(receiver.next());
    }
}

TEST_CASE("a new configuration never mislabels a spectrum", "[engine]") {
    Receiver receiver(sweep_of(1085, 1095));
    for (std::uint64_t step = 1; step < 12; ++step) {
        const std::uint64_t start = 1083 + step % 5;
        receiver.engine.configure(sweep_of(start, start + 10));
        for (int n = 0; n < 3; ++n) {
            check_carrier(receiver.next());
        }
    }
}

TEST_CASE("levels do not depend on how they are measured", "[engine]") {
    SweepConfig config = sweep_of(1085, 1095);
    config.window = GENERATE(WindowType::hann, WindowType::blackman_harris, WindowType::flat_top);
    config.detector = GENERATE(Detector::average, Detector::peak);
    config.dwell = GENERATE(0ms, 5ms);
    Receiver receiver(config);
    check_carrier(receiver.next());
}

TEST_CASE("eight-bit samples double the real-time bandwidth", "[engine]") {
    // Weak signals need gain to rise above the coarser quantization.
    constexpr int GAIN = 60;
    SweepConfig config = sweep_of(1025, 1115);
    config.format = SampleFormat::sc8_q7;
    Receiver receiver(config);
    receiver.engine.set_gain(GAIN);
    CHECK(receiver.engine.plan()->rx.sample_rate == 122'880'000);

    const auto amplified = receiver.collector.next([](const test::Sweep& sweep) {
        return sweep.is_complete() && std::ranges::max(sweep.levels_db) > CARRIER_DB + 20.0;
    });
    REQUIRE(amplified.has_value());
    // The gain may have changed in the middle of that one.
    check_carrier(receiver.next(), CARRIER_DB + GAIN - 30);
}

TEST_CASE("sweeps are seamless and free of retuning artifacts", "[engine]") {
    SweepConfig config = sweep_of(980, 1880);
    config.detector = Detector::peak;
    Receiver receiver(config);
    for (int n = 0; n < 6; ++n) {
        const test::Sweep sweep = receiver.next();
        check_carrier(sweep);
        double loudest_noise = -1000.0;
        for (std::size_t bin = 0; bin < sweep.levels_db.size(); ++bin) {
            if (std::abs(sweep.frequency(bin) - CARRIER) > 1e6) {
                loudest_noise = std::max(loudest_noise, sweep.levels_db[bin]);
            }
        }
        CHECK(loudest_noise < -85.0);
    }
}

TEST_CASE("several ranges end up side by side", "[engine]") {
    SweepConfig config = sweep_of(1080, 1100);
    config.ranges.push_back({5970 * MHZ, 5990 * MHZ});
    Receiver receiver(config);
    REQUIRE_FALSE(receiver.engine.plan()->is_realtime());
    REQUIRE(receiver.engine.plan()->bands.size() == 2);
    for (int n = 0; n < 5; ++n) {
        check_carrier(receiver.next());
    }
}

TEST_CASE("sweeps have no blind spots", "[engine]") {
    Receiver receiver(sweep_of(1000, 1200));
    const auto plan = receiver.engine.plan();
    const test::Sweep before = receiver.next();

    // Noise is never the same twice, so every bin that is measured changes.
    const auto after = receiver.collector.next([&](const test::Sweep& sweep) {
        return std::ranges::all_of(plan->tunings, [&](const Tuning& tuning) {
            const std::uint32_t bin = plan->bin_at(static_cast<double>(tuning.center_hz));
            return sweep.levels_db[bin] != before.levels_db[bin];
        });
    });
    CHECK(after.has_value());
}

TEST_CASE("switching between real time and sweeping keeps running", "[engine]") {
    Receiver receiver(sweep_of(1085, 1095));
    for (const auto& config :
         {sweep_of(970, 1270), sweep_of(1089, 1091), sweep_of(1050, 1150), sweep_of(1074, 1114)}) {
        receiver.engine.configure(config);
        check_carrier(receiver.next());
    }
}

TEST_CASE("the statistics add up", "[engine]") {
    Receiver receiver(sweep_of(1085, 1095));
    static_cast<void>(receiver.next());
    static_cast<void>(receiver.engine.take_stats());
    std::this_thread::sleep_for(300ms);

    const ProcessingStats stats = receiver.engine.take_stats();
    const auto plan = receiver.engine.plan();
    const std::uint64_t segments = plan->dwell_samples / plan->segment_step();
    const std::uint64_t used = stats.results * segments * plan->segment_step();
    // A result that is not finished yet, and the overlap with the segment after it.
    const std::uint64_t waiting = plan->dwell_samples + plan->fft_size;
    CHECK(used <= stats.received + waiting);
    if (stats.lost == 0) {
        CHECK(used + waiting >= stats.received);
    }
    CHECK(stats.peak > 0.001F);
    CHECK(stats.peak < 0.1F);
}

TEST_CASE("the consumer is flushed on request while nothing is received", "[engine]") {
    test::SweepCollector collector;
    Engine engine(simulate, collector);
    REQUIRE(wait_until([&] { return engine.status().state == EngineState::stopped; }));
    const int flushes = collector.flushes();
    engine.refresh();
    CHECK(wait_until([&] { return collector.flushes() > flushes; }));
}

TEST_CASE("the radio stops and starts again", "[engine]") {
    Receiver receiver(sweep_of(1000, 1200));
    check_carrier(receiver.next());
    receiver.engine.stop();
    REQUIRE(wait_until([&] { return receiver.engine.status().state == EngineState::stopped; }));
    static_cast<void>(receiver.engine.take_stats());
    std::this_thread::sleep_for(20ms);
    CHECK(receiver.engine.take_stats().received == 0);

    receiver.engine.start();
    CHECK(wait_until([&] { return receiver.engine.take_stats().results > 0; }));
}

TEST_CASE("missing radios are retried", "[engine]") {
    std::atomic<int> attempts = 0;
    Receiver receiver(sweep_of(1089, 1091), [&]() -> std::unique_ptr<Radio> {
        if (attempts++ == 0) {
            throw RadioError("not there yet");
        }
        return simulate();
    });
    REQUIRE(wait_until([&] { return receiver.engine.status().message == "not there yet"; }));
    CHECK(receiver.engine.status().state == EngineState::searching);
    check_carrier(receiver.next());
    CHECK(attempts == 2);
    CHECK(receiver.engine.status().radio->model == "Simulated bladeRF");
}

TEST_CASE("the plan follows the radio that turns up", "[engine]") {
    class NarrowRadio final : public Radio {
      public:
        NarrowRadio() {
            limits_.frequency = {1000 * MHZ, 1100 * MHZ};
        }
        [[nodiscard]] const RadioInfo& info() const override {
            return simulator_.info();
        }
        [[nodiscard]] const RadioLimits& limits() const override {
            return limits_;
        }
        void configure(const RxConfig& config, std::span<const std::uint64_t> tunings,
                       const Progress& progress) override {
            simulator_.configure(config, tunings, progress);
        }
        void set_gain(Gain gain) override {
            simulator_.set_gain(gain);
        }
        void tune(std::uint64_t hz) override {
            simulator_.tune(hz);
        }
        [[nodiscard]] bool schedule_tuning(std::size_t tuning, std::uint64_t timestamp) override {
            return simulator_.schedule_tuning(tuning, timestamp);
        }
        [[nodiscard]] std::uint64_t timestamp() override {
            return simulator_.timestamp();
        }
        Stream start() override {
            return simulator_.start();
        }
        void stop() override {
            simulator_.stop();
        }

      private:
        Simulator simulator_;
        RadioLimits limits_;
    };

    Receiver receiver(sweep_of(900, 2000), [] { return std::make_unique<NarrowRadio>(); });
    REQUIRE(wait_until([&] { return receiver.engine.plan()->bands[0].start_hz == 1000e6; }));
    check_carrier(receiver.next());

    CHECK_THROWS_AS(receiver.engine.configure(sweep_of(2000, 2100)), PlanError);
    check_carrier(receiver.next());
}
