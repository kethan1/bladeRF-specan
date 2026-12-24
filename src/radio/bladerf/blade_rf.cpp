#include "radio/bladerf/blade_rf.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>
#include <tuple>

#include "radio/bladerf/error.hpp"

namespace specan {
namespace {

constexpr bladerf_channel RX = BLADERF_CHANNEL_RX(0);
constexpr std::uint32_t OVERSAMPLED_RATE = 122'880'000;
// Quick tunes a bladeRF 2.0 micro can store before it must be reopened.
constexpr std::size_t QUICK_TUNE_SLOTS = 256;
// Payload that a USB 2.0 connection sustains.
constexpr std::uint32_t HIGH_SPEED_BYTES_PER_SECOND = 36'000'000;
// Buffers in flight. At about 0.5 ms each they ride out scheduling hiccups.
constexpr std::size_t TRANSFERS = 32;
// Buffers beyond those in flight or held, to absorb processing delays.
constexpr std::size_t SPARE_BUFFERS = 256;

// libbladeRF 2.6 renumbered the sample formats, so a program built for an older version would
// silently stream the wrong one, and the other way around.
void require_matching_library() {
    constexpr unsigned MAJOR = LIBBLADERF_API_VERSION >> 24U;
    constexpr unsigned MINOR = (LIBBLADERF_API_VERSION >> 16U) & 0xffU;
    struct bladerf_version installed{};
    bladerf_version(&installed);
    if (installed.major != MAJOR || (installed.minor >= 6) != (MINOR >= 6)) {
        throw RadioError(
            std::format("Built for libbladeRF {}.{}, but {}.{} is installed. Please rebuild.",
                        MAJOR, MINOR, installed.major, installed.minor));
    }
}

bladerf_devinfo find_device(std::string_view serial) {
    bladerf_devinfo* list = nullptr;
    const int count = bladerf_get_device_list(&list);
    if (count == BLADERF_ERR_NODEV) {
        throw RadioError("No bladeRF is connected.");
    }
    check(count, "list devices");
    const std::unique_ptr<bladerf_devinfo, decltype(&bladerf_free_device_list)> owner(
        list, &bladerf_free_device_list);

    const std::span devices(list, static_cast<std::size_t>(count));
    const auto match = std::ranges::find_if(devices, [&](const bladerf_devinfo& device) {
        return std::string_view(device.serial).starts_with(serial);
    });
    if (match == devices.end()) {
        throw RadioError(std::format("No bladeRF with serial number {} is connected.", serial));
    }
    return *match;
}

bool is_micro(bladerf* device) {
    return std::string_view(bladerf_get_board_name(device)) == "bladerf2";
}

bool is_super_speed(bladerf* device) {
    return bladerf_device_speed(device) == BLADERF_DEVICE_SPEED_SUPER;
}

using RangeGetter = int (*)(bladerf*, bladerf_channel, const bladerf_range**);

struct Range {
    double low;
    double high;
};

Range read_range(bladerf* device, RangeGetter get, std::string_view operation) {
    const bladerf_range* range = nullptr;
    check(get(device, RX, &range), operation);
    const double scale = range->scale;
    return {static_cast<double>(range->min) * scale, static_cast<double>(range->max) * scale};
}

RadioLimits read_limits(bladerf* device) {
    const Range frequencies =
        read_range(device, &bladerf_get_frequency_range, "read the frequency range");
    const Range gain = read_range(device, &bladerf_get_gain_range, "read the gain range");
    const Range rates = read_range(device, &bladerf_get_sample_rate_range, "read the sample rates");
    const Range filters = read_range(device, &bladerf_get_bandwidth_range, "read the bandwidths");
    const auto native_rate = static_cast<std::uint32_t>(rates.high);
    const auto bus_limit = [&](SampleFormat format) {
        return is_super_speed(device) ? std::numeric_limits<std::uint32_t>::max()
                                      : HIGH_SPEED_BYTES_PER_SECOND /
                                            static_cast<std::uint32_t>(bytes_per_sample(format));
    };

    RadioLimits limits{
        .frequency = {static_cast<std::uint64_t>(frequencies.low),
                      static_cast<std::uint64_t>(frequencies.high)},
        .min_gain = static_cast<int>(gain.low),
        .max_gain = static_cast<int>(gain.high),
        .bandwidth = filters.high,
        .min_sample_rate = static_cast<std::uint32_t>(std::ceil(rates.low)),
        .native_sample_rate = native_rate,
        .wide_sample_rate = std::min(native_rate, bus_limit(SampleFormat::sc16_q11)),
        .narrow_sample_rate = std::nullopt,
        .max_tunings = std::nullopt,
    };
    if (is_micro(device)) {
        limits.narrow_sample_rate = std::min(OVERSAMPLED_RATE, bus_limit(SampleFormat::sc8_q7));
        limits.max_tunings = QUICK_TUNE_SLOTS;
    }
    return limits;
}

// Whether the difference between two configurations matters to the board.
bool same_signal(const RxConfig& a, const RxConfig& b) {
    return std::tie(a.format, a.sample_rate, a.bandwidth) ==
           std::tie(b.format, b.sample_rate, b.bandwidth);
}

} // namespace

BladeRf::BladeRf(const std::string& serial) {
    require_matching_library();
    device_info_ = find_device(serial);
    open();
    info_ = {.model = is_micro(device_.get()) ? "bladeRF 2.0 micro" : "bladeRF",
             .serial = device_info_.serial};
    limits_ = read_limits(device_.get());
}

// Opens the board, or returns it to a pristine state.
//
// Neither the registers changed by oversampling nor the stored quick tunes can be undone otherwise,
// and libbladeRF warns that regular tuning may misbehave after quick tunes were used.
void BladeRf::open() {
    config_.reset();
    tunes_.clear();
    tunings_.clear();
    device_.reset();

    bladerf* device = nullptr;
    check(bladerf_open_with_devinfo(&device, &device_info_), "open the bladeRF");
    device_.reset(device, &bladerf_close);
    if (check(bladerf_is_fpga_configured(device), "query the FPGA") == 0) {
        throw RadioError("The bladeRF has no FPGA image loaded.");
    }
}

bool BladeRf::needs_reopening(const RxConfig& config,
                              std::span<const std::uint64_t> tunings) const {
    if (!config_) {
        return false;
    }
    const bool reconfigured = !same_signal(*config_, config);
    if (tunes_.empty()) {
        return reconfigured && config_->sample_rate > limits_.native_sample_rate;
    }
    const auto unknown = [this](std::uint64_t hz) { return !tunes_.contains(hz); };
    const auto missing = static_cast<std::size_t>(std::ranges::count_if(tunings, unknown));
    const bool exhausted = limits_.max_tunings && tunes_.size() + missing > *limits_.max_tunings;
    return reconfigured || tunings.empty() || exhausted;
}

void BladeRf::configure(const RxConfig& config, std::span<const std::uint64_t> tunings,
                        const Progress& progress) {
    if (needs_reopening(config, tunings)) {
        open();
    }
    if (!config_ || !same_signal(*config_, config)) {
        apply(config);
    }
    config_ = config;

    tunings_.clear();
    for (const std::uint64_t hz : tunings) {
        if (!tunes_.contains(hz)) {
            tunes_[hz] = save_quick_tune(hz);
        }
        tunings_.push_back({hz, tunes_[hz]});
        progress(tunings_.size());
    }
}

void BladeRf::apply(const RxConfig& config) {
    if (config.sample_rate > limits_.native_sample_rate) {
        check(bladerf_enable_feature(device_.get(), BLADERF_FEATURE_OVERSAMPLE, true),
              "enable oversampling");
    }
    bladerf_sample_rate rate = 0;
    check(bladerf_set_sample_rate(device_.get(), RX, config.sample_rate, &rate),
          "set the sample rate");
    if (config.bandwidth) {
        bladerf_bandwidth bandwidth = 0;
        check(bladerf_set_bandwidth(device_.get(), RX, *config.bandwidth, &bandwidth),
              "set the bandwidth");
    }
}

bladerf_quick_tune BladeRf::save_quick_tune(std::uint64_t hz) {
    tune(hz);
    bladerf_quick_tune quick_tune{};
    check(bladerf_get_quick_tune(device_.get(), RX, &quick_tune), "save a quick tune");
    return quick_tune;
}

void BladeRf::set_gain(Gain gain) {
    const auto mode = gain ? BLADERF_GAIN_MGC : BLADERF_GAIN_DEFAULT;
    check(bladerf_set_gain_mode(device_.get(), RX, mode), "set the gain mode");
    if (gain) {
        check(bladerf_set_gain(device_.get(), RX, *gain), "set the gain");
    }
}

void BladeRf::tune(std::uint64_t hz) {
    check(bladerf_set_frequency(device_.get(), RX, hz), "tune");
}

bool BladeRf::schedule_tuning(std::size_t tuning, std::uint64_t timestamp) {
    auto& [frequency, state] = tunings_[tuning];
    const int status = bladerf_schedule_retune(device_.get(), RX, timestamp, frequency, &state);
    if (status == BLADERF_ERR_QUEUE_FULL) {
        return false;
    }
    check(status, "schedule a retune");
    return true;
}

std::uint64_t BladeRf::timestamp() {
    bladerf_timestamp timestamp = 0;
    check(bladerf_get_timestamp(device_.get(), BLADERF_RX, &timestamp), "read the timestamp");
    return timestamp;
}

Stream BladeRf::start() {
    const bool wide = config_->format == SampleFormat::sc16_q11;
    const std::size_t samples = config_->samples_per_block();
    const std::size_t held = config_->held_samples / samples + 1;
    stream_ = std::make_unique<RxStream>(
        device_, RxStream::Config{
                     .format = wide ? BLADERF_FORMAT_SC16_Q11_META : BLADERF_FORMAT_SC8_Q7_META,
                     .samples_per_buffer = samples,
                     .bytes_per_buffer = samples * bytes_per_sample(config_->format),
                     .buffers = TRANSFERS + SPARE_BUFFERS + held,
                     .transfers = TRANSFERS,
                 });
    return {{config_->format, message_bytes()}, stream_->blocks()};
}

void BladeRf::stop() {
    if (stream_ == nullptr) {
        return;
    }
    const auto stream = std::move(stream_);
    stream->stop();
    if (!tunings_.empty()) {
        check(bladerf_cancel_scheduled_retunes(device_.get(), RX), "cancel retunes");
    }
}

std::size_t BladeRf::message_bytes() const {
    return is_super_speed(device_.get()) ? 2048 : 1024;
}

} // namespace specan
