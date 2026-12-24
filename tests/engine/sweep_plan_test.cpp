#include "engine/sweep_plan.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <numeric>
#include <set>

using namespace specan;
using Catch::Matchers::WithinAbs;
using namespace std::chrono_literals;

namespace {

constexpr std::uint64_t KHZ = 1'000;
constexpr std::uint64_t MHZ = 1'000'000;

const RadioLimits MICRO;

SweepConfig sweep_of(std::vector<FrequencyRange> ranges, double bin_width_hz = 15e3) {
    SweepConfig config;
    config.ranges = std::move(ranges);
    config.bin_width_hz = bin_width_hz;
    return config;
}

SweepPlan plan_for(std::vector<FrequencyRange> ranges, double bin_width_hz = 15e3) {
    return make_sweep_plan(sweep_of(std::move(ranges), bin_width_hz), MICRO);
}

double rf_offset(const SweepPlan& plan, std::uint32_t fft_bin) {
    const auto bin = static_cast<double>(fft_bin);
    return (fft_bin < plan.fft_size / 2 ? bin : bin - plan.fft_size) * plan.bin_width_hz;
}

// Every sweep has to measure each bin once, at its own frequency, within the passband.
void check_bins_are_tiled(const SweepPlan& plan, bool with_obscured) {
    const double usable = MICRO.usable_bandwidth(plan.rx.sample_rate) / 2.0;
    std::vector<int> visits(plan.bin_count, 0);
    for (const Tuning& tuning : plan.tunings) {
        std::vector<BinSlice> slices = tuning.slices;
        if (with_obscured) {
            slices.insert(slices.end(), tuning.obscured.begin(), tuning.obscured.end());
        }
        for (const BinSlice& slice : slices) {
            REQUIRE(slice.fft_bin + slice.count <= plan.fft_size);
            for (const std::uint32_t n : {0U, slice.count - 1}) {
                const double offset = rf_offset(plan, slice.fft_bin + n);
                CHECK_THAT(static_cast<double>(tuning.center_hz) + offset,
                           WithinAbs(plan.frequency_at(slice.first_bin + n), 0.5));
                CHECK(std::abs(offset) <= usable);
            }
            for (std::uint32_t n = 0; n < slice.count; ++n) {
                ++visits[slice.first_bin + n];
            }
        }
        if (tuning.completes_sweep) {
            if (with_obscured) {
                CHECK(std::ranges::count(visits, 1) == std::ssize(visits));
                std::ranges::fill(visits, 0);
            }
        }
    }
    if (!with_obscured) {
        // What one sweep cannot see is clear in the other.
        CHECK(std::ranges::min(visits) >= 1);
    }
}

} // namespace

TEST_CASE("narrow ranges are received at the slowest sufficient rate", "[plan]") {
    CHECK(plan_for({{972 * MHZ, 1027 * MHZ}}).rx.sample_rate == 61'440'000);
    CHECK(plan_for({{994 * MHZ, 1006 * MHZ}}).rx.sample_rate == 30'720'000);
    CHECK(plan_for({{1000 * MHZ, 1000 * MHZ + 10 * KHZ}}).rx.sample_rate == 960'000);
}

TEST_CASE("the oscillator stays out of view when bandwidth allows", "[plan]") {
    for (const std::uint64_t start : {70 * MHZ, 1000 * MHZ, 5980 * MHZ}) {
        const FrequencyRange range{start, start + 20 * MHZ};
        const SweepPlan plan = plan_for({range});
        REQUIRE(plan.is_realtime());
        const std::uint64_t center = plan.tunings.front().center_hz;
        CHECK((center < range.start_hz || center > range.stop_hz));
        CHECK(center >= MICRO.frequency.start_hz);
        CHECK(center <= MICRO.frequency.stop_hz);
        check_bins_are_tiled(plan, true);
    }
    CHECK(plan_for({{975 * MHZ, 1025 * MHZ}}).tunings.front().center_hz == 1000 * MHZ);
}

TEST_CASE("ranges that are close together are received at once", "[plan]") {
    const SweepPlan plan = plan_for({{430 * MHZ, 440 * MHZ}, {449 * MHZ, 455 * MHZ}});
    CHECK(plan.is_realtime());
    REQUIRE(plan.bands.size() == 2);
    CHECK_THAT(plan.bands[1].start_hz, WithinAbs(449e6, plan.bin_width_hz));
    check_bins_are_tiled(plan, true);
}

TEST_CASE("eight-bit samples widen what can be received at once", "[plan]") {
    SweepConfig config = sweep_of({{955 * MHZ, 1045 * MHZ}});
    CHECK_FALSE(make_sweep_plan(config, MICRO).is_realtime());

    config.format = SampleFormat::sc8_q7;
    const SweepPlan plan = make_sweep_plan(config, MICRO);
    CHECK(plan.is_realtime());
    CHECK(plan.rx.sample_rate == 122'880'000);
    CHECK_FALSE(plan.rx.bandwidth.has_value());
}

TEST_CASE("bins are never wider than requested", "[plan]") {
    for (const double width : {1e3, 10e3, 100e3}) {
        const double actual = plan_for({{990 * MHZ, 1010 * MHZ}}, width).bin_width_hz;
        CHECK(actual <= width);
        CHECK(actual > width / 2.0);
    }
}

TEST_CASE("each sweep covers all of its ranges once", "[plan]") {
    const auto ranges =
        GENERATE(std::vector<FrequencyRange>{{70 * MHZ, 6000 * MHZ}},
                 std::vector<FrequencyRange>{{433 * MHZ, 950 * MHZ}},
                 std::vector<FrequencyRange>{{5900 * MHZ, 6000 * MHZ}},
                 std::vector<FrequencyRange>{{88 * MHZ, 108 * MHZ}, {902 * MHZ, 928 * MHZ}},
                 std::vector<FrequencyRange>{
                     {400 * MHZ, 401 * MHZ}, {402 * MHZ, 403 * MHZ}, {2400 * MHZ, 2500 * MHZ}});
    const SweepPlan plan = plan_for(ranges);
    REQUIRE_FALSE(plan.is_realtime());
    check_bins_are_tiled(plan, true);
    check_bins_are_tiled(plan, false);

    REQUIRE(plan.bands.size() == ranges.size());
    for (std::size_t n = 0; n < ranges.size(); ++n) {
        const Band& band = plan.bands[n];
        CHECK_THAT(band.start_hz,
                   WithinAbs(static_cast<double>(ranges[n].start_hz), plan.bin_width_hz));
        CHECK_THAT(band.start_hz + band.bin_count * plan.bin_width_hz,
                   WithinAbs(static_cast<double>(ranges[n].stop_hz), 1.01 * plan.bin_width_hz));
    }
}

TEST_CASE("ranges far apart do not make the radio visit what lies between them", "[plan]") {
    const SweepPlan plan = plan_for({{100 * MHZ, 110 * MHZ}, {5000 * MHZ, 5010 * MHZ}});
    CHECK(plan.tunings_per_sweep() <= 4);
}

TEST_CASE("overlapping ranges are joined and those out of reach left out", "[plan]") {
    const SweepPlan plan =
        plan_for({{900 * MHZ, 1300 * MHZ}, {800 * MHZ, 1000 * MHZ}, {1 * MHZ, 30 * MHZ}});
    REQUIRE(plan.bands.size() == 1);
    CHECK_THAT(plan.bands[0].start_hz, WithinAbs(800e6, plan.bin_width_hz));
}

TEST_CASE("alternating sweeps place the oscillator differently", "[plan]") {
    SweepConfig config = sweep_of({{70 * MHZ, 6000 * MHZ}});
    config.window = WindowType::flat_top;
    const SweepPlan plan = make_sweep_plan(config, MICRO);
    const std::size_t per_sweep = plan.tunings_per_sweep();
    REQUIRE(plan.tunings.size() == 2 * per_sweep);
    for (std::size_t n = 0; n < per_sweep; ++n) {
        const std::uint64_t shift =
            plan.tunings[n].center_hz - plan.tunings[n + per_sweep].center_hz;
        CHECK(static_cast<double>(shift) > 2.0 * plan.carrier_half_width * plan.bin_width_hz);
    }
}

TEST_CASE("another sweep tunes to frequencies the radio already knows", "[plan]") {
    const auto centers = [](const SweepPlan& plan) {
        std::set<std::uint64_t> result;
        for (const Tuning& tuning : plan.tunings) {
            result.insert(tuning.center_hz);
        }
        return result;
    };
    const auto all = centers(plan_for({{70 * MHZ, 6000 * MHZ}}));
    for (const FrequencyRange range :
         {FrequencyRange{100 * MHZ, 300 * MHZ}, FrequencyRange{812'300 * KHZ, 1'283'400 * KHZ},
          FrequencyRange{5500 * MHZ, 6000 * MHZ}}) {
        for (const double bin_width : {100e3, 1e3}) {
            CHECK(std::ranges::includes(all, centers(plan_for({range}, bin_width))));
        }
    }
}

TEST_CASE("sweeps respect the limits of the radio and the display", "[plan]") {
    const SweepConfig config = sweep_of({{70 * MHZ, 6000 * MHZ}});
    RadioLimits radio;
    radio.max_tunings = 150;
    const SweepPlan single = make_sweep_plan(config, radio);
    CHECK(single.tunings.size() == single.tunings_per_sweep());
    check_bins_are_tiled(single, true);

    radio.max_tunings = 10;
    CHECK_THROWS_AS(make_sweep_plan(config, radio), PlanError);

    CHECK(plan_for({{70 * MHZ, 6000 * MHZ}}, 1.0).bin_count <= 1U << 21);
}

TEST_CASE("the dwell lasts at least as long as an FFT", "[plan]") {
    SweepConfig config = sweep_of({{70 * MHZ, 6000 * MHZ}});
    const SweepPlan shortest = make_sweep_plan(config, MICRO);
    CHECK(shortest.dwell_samples == shortest.fft_size);
    CHECK(shortest.sweep_seconds() < 0.06);

    config.dwell = 1ms;
    CHECK(make_sweep_plan(config, MICRO).dwell_samples == 61'440);
}

TEST_CASE("impossible requests are refused", "[plan]") {
    CHECK_THROWS_AS(plan_for({}), PlanError);
    CHECK_THROWS_AS(plan_for({{1000 * MHZ, 1000 * MHZ}}), PlanError);
    CHECK_THROWS_AS(plan_for({{1 * MHZ, 30 * MHZ}}), PlanError);
    CHECK_THROWS_AS(plan_for({{100 * MHZ, 200 * MHZ}}, 0.0), PlanError);
}
