#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <vector>

#include "engine/history.hpp"
#include "engine/plan.hpp"
#include "engine/task_pool.hpp"

using namespace specan;

namespace {

const Capabilities kMicro{.model = "test",
                          .serial = "",
                          .frequency = {70e6, 6e9},
                          .min_gain = -15,
                          .max_gain = 60,
                          .bandwidth = 56e6,
                          .min_sample_rate = 520'834,
                          .native_sample_rate = 61'440'000,
                          .wide_sample_rate = 61'440'000,
                          .narrow_sample_rate = 122'880'000,
                          .max_hops = 256};

Settings with_span(Span span) {
    Settings settings;
    settings.span = span;
    return settings;
}

RealtimePlan realtime(const Settings& settings) {
    return std::get<RealtimePlan>(make_plan(settings, kMicro).value());
}

SweepPlan sweep(const Settings& settings, const Capabilities& radio = kMicro) {
    return std::get<SweepPlan>(make_plan(settings, radio).value());
}

/// Messages of eight samples that hold their own position in both components.
class Recording {
public:
    static constexpr WireFormat kFormat{SampleFormat::kSc16Q11, 48};
    static constexpr std::uint64_t kSamples = 8;

    static Block block(std::initializer_list<std::uint64_t> timestamps) {
        struct alignas(16) Message {
            std::byte bytes[48];
        };
        const std::size_t size = timestamps.size() * sizeof(Message);
        const auto messages = std::make_shared<std::vector<Message>>(timestamps.size());
        auto message = messages->begin();
        for (const std::uint64_t timestamp : timestamps) {
            const std::span<std::byte> bytes = message++->bytes;
            write_timestamp(bytes, timestamp);
            auto position = static_cast<std::int16_t>(timestamp);
            for (auto& sample : samples_of<std::int16_t>(bytes)) {
                sample = {position, position};
                ++position;
            }
        }
        return {{messages, messages->front().bytes}, size};
    }

    static History history(std::initializer_list<std::initializer_list<std::uint64_t>> blocks) {
        const Block regular = block({0, kSamples});
        History history(kFormat, *SampleClock::calibrate(kFormat, regular.bytes()));
        for (const auto& timestamps : blocks) {
            history.push(block(timestamps));
        }
        return history;
    }
};

/// Mean of the samples in a frame, which is their power at DC.
double mean_of_frame(const History::Run& run, std::uint64_t position, std::size_t size) {
    SpectrumEstimator estimator(size, Window::kRectangular, 1.0F);
    run.load(estimator, position);
    return std::sqrt(estimator.estimate()[0] / 2.0);
}

}  // namespace

TEST_CASE("narrow spans run at the slowest sufficient rate") {
    CHECK(realtime(with_span(Span::around(1e9, 55e6))).rx.sample_rate == 61'440'000);
    CHECK(realtime(with_span(Span::around(1e9, 12e6))).rx.sample_rate == 30'720'000);
    CHECK(realtime(with_span(Span::around(1e9, 10e3))).rx.sample_rate == 960'000);
}

TEST_CASE("the oscillator stays out of view when bandwidth allows") {
    for (const double start : {70e6, 1e9, 5.98e9}) {
        const Span span{start, start + 20e6};
        const auto center = static_cast<double>(realtime(with_span(span)).center);
        CHECK_FALSE(span.contains(center));
        CHECK(kMicro.frequency.contains(center));
    }
    CHECK(realtime(with_span(Span::around(1e9, 50e6))).center == 1'000'000'000);
}

TEST_CASE("eight-bit samples widen the real-time span") {
    Settings settings = with_span(Span::around(1e9, 90e6));
    CHECK(std::holds_alternative<SweepPlan>(*make_plan(settings, kMicro)));
    settings.format = SampleFormat::kSc8Q7;
    const RealtimePlan plan = realtime(settings);
    CHECK(plan.rx.sample_rate == 122'880'000);
    CHECK_FALSE(plan.rx.bandwidth);
}

TEST_CASE("visible bins cover the requested span") {
    const RealtimePlan plan = realtime(with_span(Span::around(1e9, 20e6)));
    const double width = bin_width(plan.rx, plan.fft_size);
    CHECK(std::abs(static_cast<double>(plan.visible_bins) * width - 20e6) <= 2.0 * width);
}

TEST_CASE("the requested resolution is met") {
    Settings settings = with_span(Span::around(1e9, 20e6));
    for (const double hz : {1e3, 10e3, 100e3}) {
        settings.resolution = hz;
        const double actual = resolution_bandwidth(*make_plan(settings, kMicro), Window::kHann);
        CHECK(actual <= hz);
        CHECK(actual > hz / 2.0);
    }
}

TEST_CASE("hops cover the sweep without holes") {
    for (const Span span : {Span{70e6, 6e9}, Span{433e6, 950e6}, Span{5.9e9, 6e9}}) {
        const SweepPlan plan = sweep(with_span(span));
        const double width = bin_width(plan.rx, plan.fft_size);
        const double usable = kMicro.usable_bandwidth(plan.rx.sample_rate) / 2.0;
        const auto offset = [&](std::size_t bin) {
            return (static_cast<double>(bin) - static_cast<double>(plan.fft_size / 2)) * width;
        };

        std::size_t covered = 0;
        for (const auto& hop : plan.hops) {
            CHECK(hop.target == covered % plan.bins);
            covered += hop.bins;
            const double expected = plan.start + static_cast<double>(hop.target) * width;
            const double actual = static_cast<double>(hop.center) + offset(hop.source);
            CHECK(std::abs(actual - expected) <= 0.5);
            CHECK(offset(hop.source) >= -usable);
            CHECK(offset(hop.source + hop.bins) <= usable);
            CHECK(kMicro.frequency.contains(static_cast<double>(hop.center)));
        }
        CHECK(covered == 2 * plan.bins);
        CHECK(std::abs(plan.start - span.start) <= width);
        const double stop = plan.start + static_cast<double>(plan.bins) * width;
        CHECK(std::abs(stop - span.stop) <= width);
    }
}

TEST_CASE("alternating sweeps place the oscillator differently") {
    const SweepPlan plan = sweep(with_span({70e6, 6e9}));
    const double obscured = static_cast<double>(main_lobe_half_width(Window::kFlatTop)) *
                            bin_width(plan.rx, plan.fft_size);
    for (std::size_t hop = 0; hop < plan.hops_per_sweep; ++hop) {
        const std::uint64_t first = plan.hops[hop].center;
        const std::uint64_t second = plan.hops[hop + plan.hops_per_sweep].center;
        CHECK(static_cast<double>(first - second) > 2.0 * obscured);
    }
}

TEST_CASE("moving a sweep revisits the same hops") {
    const auto centers = [](Span span, std::optional<double> resolution) {
        Settings settings = with_span(span);
        settings.resolution = resolution;
        std::vector<std::uint64_t> result;
        for (const auto& hop : sweep(settings).hops) {
            result.push_back(hop.center);
        }
        return result;
    };
    const auto all = centers({70e6, 6e9}, std::nullopt);
    for (const Span span : {Span{100e6, 300e6}, Span{812.3e6, 1283.4e6}, Span{5.5e9, 6e9}}) {
        for (const auto resolution : {std::optional<double>(), std::optional(5e3)}) {
            for (const std::uint64_t center : centers(span, resolution)) {
                CHECK(std::ranges::contains(all, center));
            }
        }
    }
}

TEST_CASE("sweeps respect the limits of the radio and the display") {
    Settings settings = with_span({70e6, 6e9});
    Capabilities radio = kMicro;
    radio.max_hops = 150;
    const SweepPlan single = sweep(settings, radio);
    CHECK(single.hops.size() == single.hops_per_sweep);

    radio.max_hops = 10;
    CHECK_FALSE(make_plan(settings, radio));

    settings.resolution = 100.0;
    CHECK(sweep(settings).bins <= 1 << 20);
}

TEST_CASE("empty spans are rejected") {
    CHECK_FALSE(make_plan(with_span({1e9, 1e9}), kMicro));
}

TEST_CASE("frames span messages and blocks") {
    const History history = Recording::history({{0, 8}, {16, 24}});
    REQUIRE(history.runs().size() == 1);
    for (const std::uint64_t position : {0U, 3U, 7U, 15U, 16U}) {
        const double expected = static_cast<double>(position) + 7.5;
        CHECK(mean_of_frame(history.runs()[0], position, 16) == doctest::Approx(expected));
    }
}

TEST_CASE("gaps split runs and are counted") {
    History history = Recording::history({{0, 8}, {40, 48}});
    CHECK(history.runs().size() == 2);
    CHECK(history.run_covering(10, 42) == nullptr);
    REQUIRE(history.run_covering(40, 56) != nullptr);
    CHECK(mean_of_frame(*history.run_covering(40, 56), 40, 16) == doctest::Approx(47.5));
    CHECK(history.take_lost() == 24);
    CHECK(history.take_lost() == 0);
}

TEST_CASE("discarding keeps partially used messages and notices later gaps") {
    History history = Recording::history({{0, 8, 16}});
    history.discard_before(12);
    CHECK(history.runs()[0].start() == 8);
    CHECK(mean_of_frame(history.runs()[0], 12, 8) == doctest::Approx(15.5));

    history.discard_before(24);
    CHECK(history.end() == 24);
    history.push(Recording::block({32}));
    CHECK(history.take_lost() == 8);
}

TEST_CASE("the task pool runs every task exactly once") {
    TaskPool pool(4);
    std::vector<std::atomic<int>> runs(100);
    for (int round = 1; round <= 2000; ++round) {
        const std::size_t count = static_cast<std::size_t>(round) % runs.size() + 1;
        for (auto& run : runs) {
            run = 0;
        }
        pool.run(count, [&](std::size_t worker, std::size_t index) {
            REQUIRE(worker < pool.workers());
            ++runs[index];
        });
        for (std::size_t index = 0; index < runs.size(); ++index) {
            REQUIRE(runs[index] == (index < count ? 1 : 0));
        }
    }
}
