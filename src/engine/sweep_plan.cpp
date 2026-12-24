#include "engine/sweep_plan.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <limits>
#include <optional>
#include <set>

#include "specan/core/text/frequency_text.hpp"

namespace specan {
namespace {

constexpr double CLOCK_HZ = 38.4e6;

constexpr std::uint32_t MIN_FFT = 1 << 6;
constexpr std::uint32_t MAX_FFT = 1 << 20;
// Settling takes longer than receiving this much, so shorter FFTs would hardly be faster.
constexpr std::uint32_t MIN_SWEEP_FFT = 1 << 12;
constexpr double MAX_SWEEP_BINS = 1 << 21;

constexpr double SETTLE_SECONDS = 300e-6;
// Keeps the display from having to follow every FFT.
constexpr double SHORTEST_REALTIME_DWELL_SECONDS = 250e-6;

// Part of the usable bandwidth each tuning contributes, avoiding filter edges.
constexpr double STEP_FRACTION = 0.91;
// Steps are a multiple of this fraction of the FFT, so that the frequencies to tune to do not
// depend on the resolution.
constexpr std::uint32_t STEP_GRANULARITY = 32;
// How far the oscillator moves between sweeps, as a fraction of the FFT.
constexpr std::uint32_t OSCILLATOR_SHIFT = 64;
// Distance of the oscillator from the ranges, relative to their width.
constexpr double OSCILLATOR_CLEARANCE = 0.02;

// Clips the ranges to what the radio can tune to, sorts them and joins what overlaps.
std::vector<FrequencyRange> find_bands(const std::vector<FrequencyRange>& ranges,
                                       const FrequencyRange& tunable) {
    std::vector<FrequencyRange> clipped;
    for (const FrequencyRange& range : ranges) {
        if (range.start_hz >= range.stop_hz) {
            throw PlanError("A range has to stop above the frequency it starts at.");
        }
        const FrequencyRange part{std::max(range.start_hz, tunable.start_hz),
                                  std::min(range.stop_hz, tunable.stop_hz)};
        if (part.start_hz < part.stop_hz) {
            clipped.push_back(part);
        }
    }
    if (ranges.empty()) {
        throw PlanError("Add at least one frequency range.");
    }
    if (clipped.empty()) {
        throw PlanError(std::format("This bladeRF tunes from {} to {}.",
                                    format_frequency(static_cast<double>(tunable.start_hz)),
                                    format_frequency(static_cast<double>(tunable.stop_hz))));
    }
    std::ranges::sort(clipped, {}, &FrequencyRange::start_hz);

    std::vector<FrequencyRange> bands;
    for (const FrequencyRange& range : clipped) {
        if (!bands.empty() && range.start_hz <= bands.back().stop_hz) {
            bands.back().stop_hz = std::max(bands.back().stop_hz, range.stop_hz);
        } else {
            bands.push_back(range);
        }
    }
    return bands;
}

std::uint32_t choose_fft_size(double bin_width_hz, std::uint32_t sample_rate) {
    const double bins =
        std::clamp(std::ceil(sample_rate / bin_width_hz - 1e-6), double{MIN_FFT}, double{MAX_FFT});
    return std::bit_ceil(static_cast<std::uint32_t>(bins));
}

RxConfig make_rx_config(const RadioLimits& radio, SampleFormat format, std::uint32_t sample_rate,
                        std::uint64_t dwell_samples) {
    // Keeps the configuration the same for all but the longest measurements.
    constexpr std::uint64_t USUAL_DWELL = 1 << 16;

    RxConfig rx{.format = format,
                .sample_rate = sample_rate,
                .bandwidth = std::nullopt,
                .held_samples = 2 * std::max(dwell_samples, USUAL_DWELL)};
    if (sample_rate <= radio.native_sample_rate) {
        rx.bandwidth = static_cast<std::uint32_t>(std::min<double>(radio.bandwidth, sample_rate));
    }
    return rx;
}

// Rates are octaves below `max_rate`, so that small changes keep the rate.
std::optional<std::uint32_t> slowest_rate_for(const RadioLimits& radio, double bandwidth,
                                              std::uint32_t max_rate) {
    std::optional<std::uint32_t> slowest;
    for (std::uint32_t rate = max_rate;
         rate >= radio.min_sample_rate && radio.usable_bandwidth(rate) >= bandwidth; rate /= 2) {
        slowest = rate;
    }
    return slowest;
}

struct Reception {
    std::uint32_t sample_rate;
    double center_hz;
};

// Finds a tuning that covers everything between two frequencies. If possible, the oscillator is
// placed beside them instead of in the middle, where it would leave a spike and mirror one half of
// the spectrum onto the other.
std::optional<Reception> receive_at_once(const SweepConfig& config, const RadioLimits& radio,
                                         double start_hz, double stop_hz) {
    const double width = stop_hz - start_hz;
    const std::uint32_t max_rate = radio.max_sample_rate(config.format);
    const double clearance = width * OSCILLATOR_CLEARANCE;
    if (const auto rate = slowest_rate_for(radio, 2.0 * (width + clearance),
                                           std::min(max_rate, radio.native_sample_rate))) {
        const double below = start_hz - clearance;
        const bool is_tunable = below >= static_cast<double>(radio.frequency.start_hz);
        return Reception{*rate, is_tunable ? below : stop_hz + clearance};
    }
    if (const auto rate = slowest_rate_for(radio, width, max_rate)) {
        return Reception{*rate, (start_hz + stop_hz) / 2.0};
    }
    return std::nullopt;
}

// Places tunings and bands on a grid that starts at the lowest frequency the radio tunes to.
class TuningMapper {
  public:
    TuningMapper(SweepPlan& plan, double origin_hz)
        : plan_(plan), map_(plan), origin_hz_(origin_hz) {}

    void add_band(const FrequencyRange& band) {
        const auto first = static_cast<std::uint32_t>(
            std::max(std::ceil(position_of(static_cast<double>(band.start_hz))), 0.0));
        const auto last = std::max(
            static_cast<std::uint32_t>(position_of(static_cast<double>(band.stop_hz))), first);
        map_.add_band(origin_hz_ + first * plan_.bin_width_hz, first, last + 1 - first);
    }

    // Uses `count` bins from a position on while the oscillator is at `center`.
    void add_tuning(std::uint32_t center, std::uint32_t position, std::uint32_t count,
                    std::uint32_t obscured) {
        Tuning tuning{
            .center_hz =
                static_cast<std::uint64_t>(std::llround(origin_hz_ + center * plan_.bin_width_hz)),
            .slices = {},
            .obscured = {},
        };
        const std::uint32_t end = position + count;
        const auto clamped = [&](std::uint32_t bin) { return std::clamp(bin, position, end); };
        add_slices(tuning.slices, center, position, clamped(center - obscured));
        add_slices(tuning.obscured, center, clamped(center - obscured), clamped(center + obscured));
        add_slices(tuning.slices, center, clamped(center + obscured), end);
        plan_.tunings.push_back(std::move(tuning));
    }

    [[nodiscard]] double position_of(double hz) const {
        return (hz - origin_hz_) / plan_.bin_width_hz;
    }

  private:
    // The FFT starts with the frequency of the oscillator. What is below it comes last.
    void add_slices(std::vector<BinSlice>& slices, std::uint32_t center, std::uint32_t begin,
                    std::uint32_t end) {
        const std::uint32_t middle = std::clamp(center, begin, end);
        const auto append = [&](std::uint32_t fft_bin, std::uint32_t from, std::uint32_t to) {
            const auto found = map_.slices(fft_bin, from, to - from);
            slices.insert(slices.end(), found.begin(), found.end());
        };
        append(plan_.fft_size + begin - center, begin, middle);
        append(middle - center, middle, end);
    }

    SweepPlan& plan_;
    BinMap map_;
    double origin_hz_;
};

SweepPlan make_common_plan(const SweepConfig& config, const RadioLimits& radio,
                           std::uint32_t sample_rate, std::uint32_t fft_size,
                           double dwell_seconds) {
    SweepPlan plan{};
    plan.fft_size = fft_size;
    plan.bin_width_hz = double{static_cast<double>(sample_rate)} / fft_size;
    plan.carrier_half_width = static_cast<std::uint32_t>(main_lobe_half_width(config.window));
    plan.clock_hz = CLOCK_HZ;
    plan.window = config.window;
    plan.detector = config.detector;
    plan.dwell_samples =
        std::max<std::uint64_t>(static_cast<std::uint64_t>(dwell_seconds * sample_rate), fft_size);
    plan.rx = make_rx_config(radio, config.format, sample_rate, plan.dwell_samples);
    return plan;
}

SweepPlan make_realtime_plan(const SweepConfig& config, const RadioLimits& radio,
                             const std::vector<FrequencyRange>& bands, const Reception& reception) {
    const std::uint32_t fft_size = choose_fft_size(config.bin_width_hz, reception.sample_rate);
    const double dwell = std::max(std::chrono::duration<double>(config.dwell).count(),
                                  SHORTEST_REALTIME_DWELL_SECONDS);
    SweepPlan plan = make_common_plan(config, radio, reception.sample_rate, fft_size, dwell);

    const std::uint32_t center = fft_size / 2;
    TuningMapper mapper(plan, std::round(reception.center_hz) - center * plan.bin_width_hz);
    for (const FrequencyRange& band : bands) {
        mapper.add_band(band);
    }
    mapper.add_tuning(center, 0, fft_size, 0);
    plan.tunings.front().completes_sweep = true;
    return plan;
}

SweepPlan make_hopping_plan(const SweepConfig& config, const RadioLimits& radio,
                            const std::vector<FrequencyRange>& bands) {
    const std::uint32_t sample_rate = radio.max_sample_rate(config.format);

    double span_hz = 0.0;
    for (const FrequencyRange& band : bands) {
        span_hz += static_cast<double>(band.stop_hz - band.start_hz);
    }
    const auto finest = std::bit_floor(static_cast<std::uint32_t>(
        std::min(MAX_SWEEP_BINS / span_hz * sample_rate, double{MAX_FFT})));
    const std::uint32_t fft_size = std::min(
        std::max(choose_fft_size(config.bin_width_hz, sample_rate), MIN_SWEEP_FFT), finest);

    SweepPlan plan = make_common_plan(config, radio, sample_rate, fft_size,
                                      std::chrono::duration<double>(config.dwell).count());
    plan.settle_samples = static_cast<std::uint64_t>(std::ceil(SETTLE_SECONDS * sample_rate));

    TuningMapper mapper(plan, static_cast<double>(radio.frequency.start_hz));
    for (const FrequencyRange& band : bands) {
        mapper.add_band(band);
    }

    const double step_hz = radio.usable_bandwidth(sample_rate) * STEP_FRACTION;
    const std::uint32_t granule = fft_size / STEP_GRANULARITY;
    const std::uint32_t step =
        static_cast<std::uint32_t>(step_hz / plan.bin_width_hz) / (2 * granule) * (2 * granule);
    std::set<std::uint32_t> steps;
    for (const FrequencyRange& band : bands) {
        const double first = mapper.position_of(static_cast<double>(band.start_hz));
        const double last = mapper.position_of(static_cast<double>(band.stop_hz));
        for (auto n = static_cast<std::uint32_t>(first) / step;
             n <= static_cast<std::uint32_t>(last) / step; ++n) {
            steps.insert(n);
        }
    }

    const std::size_t available =
        radio.max_tunings.value_or(std::numeric_limits<std::size_t>::max());
    if (steps.size() > available) {
        throw PlanError(std::format("This sweep takes {} tunings, but the radio can store {}.",
                                    steps.size(), available));
    }
    const std::uint32_t passes = steps.size() <= available / 2 ? 2 : 1;
    const std::uint32_t obscured = passes == 2 ? plan.carrier_half_width : 0;
    const auto highest_center = static_cast<std::uint32_t>(mapper.position_of(
                                    static_cast<double>(radio.frequency.stop_hz))) /
                                granule * granule;
    for (std::uint32_t pass = 0; pass < passes; ++pass) {
        for (const std::uint32_t n : steps) {
            const std::uint32_t center = std::min(n * step + step / 2, highest_center) -
                                         pass * (fft_size / OSCILLATOR_SHIFT);
            mapper.add_tuning(center, n * step, step, obscured);
        }
        plan.tunings.back().completes_sweep = true;
    }
    return plan;
}

} // namespace

std::size_t SweepPlan::tunings_per_sweep() const noexcept {
    const auto sweeps = std::ranges::count(tunings, true, &Tuning::completes_sweep);
    return tunings.size() / static_cast<std::size_t>(sweeps);
}

double SweepPlan::sweep_seconds() const noexcept {
    return static_cast<double>(samples_per_tuning() * tunings_per_sweep()) / rx.sample_rate;
}

SweepPlan make_sweep_plan(const SweepConfig& config, const RadioLimits& radio) {
    if (!(config.bin_width_hz > 0)) {
        throw PlanError("The bin width has to be positive.");
    }
    const std::vector<FrequencyRange> bands = find_bands(config.ranges, radio.frequency);
    const auto reception =
        receive_at_once(config, radio, static_cast<double>(bands.front().start_hz),
                        static_cast<double>(bands.back().stop_hz));
    return reception ? make_realtime_plan(config, radio, bands, *reception)
                     : make_hopping_plan(config, radio, bands);
}

} // namespace specan
