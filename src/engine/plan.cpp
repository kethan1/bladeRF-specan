#include "engine/plan.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <limits>
#include <optional>
#include <utility>

namespace specan {
namespace {

constexpr std::size_t kMinFftSize = 1 << 6;
constexpr std::size_t kMinSweepFftSize = 1 << 12;
constexpr std::size_t kMaxFftSize = 1 << 20;

/// Bins an automatically chosen resolution puts across the span.
constexpr double kAutoBins = 2000.0;
/// Bins in a whole sweep, bounding memory and display work.
constexpr double kMaxSweepBins = 1 << 20;
/// Part of the usable bandwidth each hop contributes, avoiding filter edges.
constexpr double kHopFraction = 0.91;
/// Hops are a multiple of this fraction of the FFT, so that their frequencies do
/// not depend on the resolution.
constexpr std::size_t kHopGranularity = 32;
/// Distance between the oscillator frequencies of alternating sweeps, as a
/// fraction of the FFT.
constexpr std::size_t kPassOffset = 64;
/// Distance of the local oscillator from the span, relative to its width.
constexpr double kOscillatorClearance = 0.02;

std::size_t choose_fft_size(const Settings& settings, std::uint32_t sample_rate, double span) {
    const double bins = settings.resolution
                            ? noise_bandwidth(settings.window) * sample_rate / *settings.resolution
                            : kAutoBins * sample_rate / span;
    const double limited = std::clamp(bins, double{kMinFftSize}, double{kMaxFftSize});
    return std::bit_ceil(static_cast<std::size_t>(std::ceil(limited)));
}

RxConfig make_rx_config(const Capabilities& radio, SampleFormat format, std::uint32_t sample_rate,
                        std::size_t fft_size) {
    // Keeps the configuration stable across all but the largest FFTs.
    constexpr std::size_t kUsualFftSize = 1 << 16;

    RxConfig rx{.format = format,
                .sample_rate = sample_rate,
                .bandwidth = std::nullopt,
                .held_samples = 2 * std::max(fft_size, kUsualFftSize)};
    if (sample_rate <= radio.native_sample_rate) {
        rx.bandwidth = static_cast<std::uint32_t>(std::min<double>(radio.bandwidth, sample_rate));
    }
    return rx;
}

/// Rates are octaves below `max_rate`, so that small changes keep the rate.
std::optional<std::uint32_t> slowest_rate_for(const Capabilities& radio, double bandwidth,
                                              std::uint32_t max_rate) {
    std::optional<std::uint32_t> slowest;
    for (std::uint32_t rate = max_rate;
         rate >= radio.min_sample_rate && radio.usable_bandwidth(rate) >= bandwidth; rate /= 2) {
        slowest = rate;
    }
    return slowest;
}

struct Tuning {
    std::uint32_t sample_rate;
    double center;
};

/// Places the local oscillator beside the span instead of in its middle, where it
/// would leave a spike and mirror one half of the spectrum onto the other.
std::optional<Tuning> offset_tuning(const Settings& settings, const Capabilities& radio,
                                    const Span& span) {
    const double clearance = span.width() * kOscillatorClearance;
    const std::uint32_t max_rate =
        std::min(radio.max_sample_rate(settings.format), radio.native_sample_rate);
    const auto rate = slowest_rate_for(radio, 2.0 * (span.width() + clearance), max_rate);
    if (!rate) {
        return std::nullopt;
    }
    const double below = span.start - clearance;
    return Tuning{*rate, below >= radio.frequency.start ? below : span.stop + clearance};
}

RealtimePlan plan_realtime(const Settings& settings, const Capabilities& radio, const Span& span,
                           std::uint32_t slowest_rate) {
    const Tuning tuning =
        offset_tuning(settings, radio, span).value_or(Tuning{slowest_rate, span.center()});
    const std::size_t fft_size = choose_fft_size(settings, tuning.sample_rate, span.width());
    const RxConfig rx = make_rx_config(radio, settings.format, tuning.sample_rate, fft_size);

    const double center = std::round(tuning.center);
    const double width = bin_width(rx, fft_size);
    const auto bin_at = [&](double hz) {
        return (hz - center) / width + static_cast<double>(fft_size / 2);
    };
    const double first = std::max(std::ceil(bin_at(span.start)), 0.0);
    const double last = std::min(std::floor(bin_at(span.stop)), static_cast<double>(fft_size - 1));
    return {
        .rx = rx,
        .center = static_cast<std::uint64_t>(center),
        .fft_size = fft_size,
        .first_visible = static_cast<std::size_t>(first),
        .visible_bins = static_cast<std::size_t>(std::max(last - first, 0.0)) + 1,
    };
}

std::expected<Plan, std::string> plan_sweep(const Settings& settings, const Capabilities& radio,
                                            const Span& span) {
    const std::uint32_t sample_rate = radio.max_sample_rate(settings.format);
    const double hop_width = radio.usable_bandwidth(sample_rate) * kHopFraction;

    const auto finest =
        std::bit_floor(static_cast<std::size_t>(kMaxSweepBins / span.width() * sample_rate));
    const std::size_t fft_size = std::min(
        std::max(choose_fft_size(settings, sample_rate, span.width()), kMinSweepFftSize), finest);
    const RxConfig rx = make_rx_config(radio, settings.format, sample_rate, fft_size);
    const double width = bin_width(rx, fft_size);

    // Hops sit on a fixed grid that starts at the radio's lowest frequency. Moving
    // the span then mostly revisits hops the radio already knows.
    const std::size_t granule = fft_size / kHopGranularity;
    const std::size_t bins_per_hop =
        static_cast<std::size_t>(hop_width / width) / (2 * granule) * (2 * granule);
    const auto bin_at = [&](double hz) { return (hz - radio.frequency.start) / width; };
    const auto first = static_cast<std::size_t>(std::ceil(bin_at(span.start)));
    const auto last = std::max(static_cast<std::size_t>(bin_at(span.stop)), first);
    const std::size_t highest_center =
        static_cast<std::size_t>(bin_at(radio.frequency.stop)) / granule * granule;

    const std::size_t first_band = first / bins_per_hop;
    const std::size_t needed = last / bins_per_hop + 1 - first_band;
    const std::size_t available = radio.max_hops.value_or(std::numeric_limits<std::size_t>::max());
    if (needed > available) {
        return std::unexpected(std::format(
            "sweeping this span takes {} hops but the radio supports {}", needed, available));
    }

    SweepPlan plan{
        .rx = rx,
        .fft_size = fft_size,
        .start = radio.frequency.start + static_cast<double>(first) * width,
        .bins = last + 1 - first,
        .hops_per_sweep = needed,
        .hops = {},
        .settle_samples = settle_samples(settings, rx),
        .dwell = std::max(settings.dwell, 1),
    };
    const std::size_t passes = needed <= available / 2 ? 2 : 1;
    for (std::size_t pass = 0; pass < passes; ++pass) {
        for (std::size_t index = 0; index < needed; ++index) {
            const std::size_t band = (first_band + index) * bins_per_hop;
            const std::size_t center =
                std::min(band + bins_per_hop / 2, highest_center) - pass * (fft_size / kPassOffset);
            const std::size_t begin = std::max(band, first);
            const std::size_t end = std::min(band + bins_per_hop, last + 1);
            const double hz = radio.frequency.start + static_cast<double>(center) * width;
            plan.hops.push_back({
                .center = static_cast<std::uint64_t>(std::llround(hz)),
                .source = begin + fft_size / 2 - center,
                .target = begin - first,
                .bins = end - begin,
            });
        }
    }
    return plan;
}

}  // namespace

std::chrono::duration<double> SweepPlan::duration() const {
    const auto samples = static_cast<double>(samples_per_hop() * hops_per_sweep);
    return std::chrono::duration<double>(samples / rx.sample_rate);
}

std::expected<Plan, std::string> make_plan(const Settings& settings, const Capabilities& radio) {
    if (!(settings.span.width() > 0.0)) {
        return std::unexpected("the span is empty");
    }
    const Span span = settings.span.fit(radio.frequency);
    const std::uint32_t max_rate = radio.max_sample_rate(settings.format);
    if (const auto rate = slowest_rate_for(radio, span.width(), max_rate)) {
        return plan_realtime(settings, radio, span, *rate);
    }
    return plan_sweep(settings, radio, span);
}

double bin_width(const RxConfig& rx, std::size_t fft_size) {
    return static_cast<double>(rx.sample_rate) / static_cast<double>(fft_size);
}

double resolution_bandwidth(const Plan& plan, Window window) {
    return std::visit(
        [&](const auto& p) { return noise_bandwidth(window) * bin_width(p.rx, p.fft_size); }, plan);
}

const RxConfig& rx_config(const Plan& plan) {
    return std::visit([](const auto& p) -> const RxConfig& { return p.rx; }, plan);
}

std::uint64_t settle_samples(const Settings& settings, const RxConfig& rx) {
    const std::chrono::duration<double> settle = settings.settle;
    return static_cast<std::uint64_t>(std::ceil(settle.count() * rx.sample_rate));
}

}  // namespace specan
