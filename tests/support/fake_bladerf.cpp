#include "fake_bladerf.hpp"

#include <libbladeRF.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <format>
#include <map>
#include <mutex>
#include <numbers>
#include <thread>

namespace {

using Clock = std::chrono::steady_clock;
using Seconds = std::chrono::duration<double>;

constexpr const char* SERIAL = "fa4ecafe";
constexpr unsigned NATIVE_RATE = 61'440'000;
constexpr unsigned CLASSIC_RATE = 40'000'000;
constexpr std::size_t QUICK_TUNE_SLOTS = 256;
constexpr std::size_t RETUNE_QUEUE = 16;
constexpr std::size_t HEADER_BYTES = 16;
constexpr double SETTLE_SECONDS = 150e-6;

fake_bladerf::Behavior behavior;
std::mutex record_mutex;
std::vector<std::string> broken_rules;
std::atomic<int> opened = 0;

void require(bool condition, std::string rule) {
    if (!condition) {
        const std::lock_guard lock(record_mutex);
        broken_rules.push_back(std::move(rule));
    }
}

// Sleeping can take much longer than such short durations.
void pretend_to_work(std::chrono::microseconds duration) {
    const auto done = Clock::now() + duration;
    while (Clock::now() < done) {
        std::this_thread::yield();
    }
}

} // namespace

struct bladerf {
    struct Retune {
        std::uint64_t ticks;
        std::uint64_t frequency;
    };

    double tick_rate() const {
        return oversampled ? rate / 2.0 : rate;
    }
    std::uint64_t ticks_now() const {
        return static_cast<std::uint64_t>(Seconds(Clock::now() - enabled_at).count() * tick_rate());
    }

    bool oversampled = false;
    unsigned rate = 0;
    std::uint64_t tuned = 0;
    std::map<std::uint32_t, std::uint64_t> quick_tunes;

    std::atomic<bool> enabled = false;
    std::atomic<bool> streaming = false;
    Clock::time_point enabled_at;

    std::mutex mutex;
    std::uint64_t oscillator = 0;
    std::deque<Retune> retunes;
};

struct bladerf_stream {
    bladerf* device;
    bladerf_stream_cb callback;
    void* user_data;
    bool wide;
    std::size_t samples_per_buffer;
    std::size_t transfers;
    std::vector<std::vector<std::uint64_t>> storage;
    std::vector<void*> buffers;
};
using StreamState = struct bladerf_stream;

namespace {

// Fills messages with the tone as seen by the current oscillator.
class Reception {
  public:
    explicit Reception(const StreamState& stream)
        : stream_(stream), device_(*stream.device), bytes_per_sample_(stream.wide ? 4 : 2),
          message_bytes_(behavior.high_speed_usb ? 1024 : 2048),
          samples_per_message_((message_bytes_ - HEADER_BYTES) / bytes_per_sample_) {}

    // Waits until the samples of the next buffer lie in the past, dropping some after falling
    // behind.
    void wait_for_samples() {
        constexpr double MAX_LAG_SECONDS = 0.05;
        const double now = Seconds(Clock::now() - device_.enabled_at).count() * device_.rate;
        const auto size = static_cast<double>(samples_per_buffer());
        if (now > static_cast<double>(position_) + size + MAX_LAG_SECONDS * device_.rate) {
            const auto position = static_cast<std::uint64_t>(now - size);
            position_ = position / samples_per_message_ * samples_per_message_;
        }
        const double ahead = static_cast<double>(position_) + size - now;
        std::this_thread::sleep_for(Seconds(ahead / device_.rate));
    }

    void fill(void* buffer) {
        auto* message = static_cast<std::byte*>(buffer);
        for (std::size_t n = 0; n < messages_per_buffer(); ++n, message += message_bytes_) {
            const double samples_per_tick = device_.rate / device_.tick_rate();
            const auto ticks =
                static_cast<std::uint64_t>(static_cast<double>(position_) / samples_per_tick);
            std::memcpy(message + 4, &ticks, sizeof(ticks));

            const double cycles = (fake_bladerf::TONE - oscillator_at(ticks)) / device_.rate;
            const bool settled = ticks >= settled_from_;
            const float amplitude = !settled ? 0.9F : std::abs(cycles) < 0.5 ? 0.1F : 0.0F;
            if (stream_.wide) {
                write<std::int16_t>(message + HEADER_BYTES, cycles, amplitude * 2047.0F);
            } else {
                write<std::int8_t>(message + HEADER_BYTES, cycles, amplitude * 127.0F);
            }
            position_ += samples_per_message_;
        }
    }

  private:
    std::size_t messages_per_buffer() const {
        return stream_.samples_per_buffer * bytes_per_sample_ / message_bytes_;
    }
    std::uint64_t samples_per_buffer() const {
        return messages_per_buffer() * samples_per_message_;
    }

    double oscillator_at(std::uint64_t ticks) {
        const std::lock_guard lock(device_.mutex);
        while (!device_.retunes.empty() && device_.retunes.front().ticks <= ticks) {
            // The board retunes on time even if the samples from then were dropped.
            const auto [tuned_at, frequency] = device_.retunes.front();
            device_.oscillator = frequency;
            settled_from_ =
                tuned_at + static_cast<std::uint64_t>(SETTLE_SECONDS * device_.tick_rate());
            device_.retunes.pop_front();
        }
        return static_cast<double>(device_.oscillator);
    }

    template <typename T> void write(std::byte* target, double cycles, float amplitude) {
        static const auto SINE = [] {
            std::array<float, 4096> table{};
            for (std::size_t n = 0; n < table.size(); ++n) {
                table[n] = static_cast<float>(
                    std::sin(2.0 * std::numbers::pi * static_cast<double>(n) / table.size()));
            }
            return table;
        }();
        const auto turn = [](double value) {
            return static_cast<std::uint32_t>((value - std::floor(value)) * 4294967296.0);
        };
        auto* samples = reinterpret_cast<T*>(target);
        std::uint32_t phase = turn(cycles * static_cast<double>(position_));
        const std::uint32_t step = turn(cycles);
        for (std::size_t n = 0; n < samples_per_message_; ++n, phase += step) {
            random_ = random_ * 1664525U + 1013904223U;
            const float noise = static_cast<float>(random_ >> 24U) / 128.0F - 1.0F;
            const std::uint32_t index = phase >> 20U;
            samples[2 * n] = static_cast<T>(amplitude * SINE[(index + 1024) % 4096] + noise);
            samples[2 * n + 1] = static_cast<T>(amplitude * SINE[index] - noise);
        }
    }

    const StreamState& stream_;
    bladerf& device_;
    std::size_t bytes_per_sample_;
    std::size_t message_bytes_;
    std::size_t samples_per_message_;
    std::uint64_t position_ = 0;
    std::uint64_t settled_from_ = 0;
    std::uint32_t random_ = 1;
};

template <typename Range> int give_range(const bladerf_range** range, Range classic, Range micro) {
    static thread_local bladerf_range value;
    const auto [min, max] = behavior.classic ? classic : micro;
    value = {.min = min, .max = max, .step = 1, .scale = 1.0F};
    *range = &value;
    return 0;
}

using Limits = std::pair<std::int64_t, std::int64_t>;
constexpr Limits CLASSIC_FREQUENCIES{237'500'000, 3'800'000'000};
constexpr Limits MICRO_FREQUENCIES{70'000'000, 6'000'000'000};

} // namespace

namespace fake_bladerf {

void behave_like(const Behavior& wanted) {
    const std::lock_guard lock(record_mutex);
    behavior = wanted;
    broken_rules.clear();
    opened = 0;
}

std::vector<std::string> violations() {
    const std::lock_guard lock(record_mutex);
    return broken_rules;
}

int times_opened() {
    return opened;
}

} // namespace fake_bladerf

extern "C" {

void bladerf_version(struct bladerf_version* version) {
    constexpr unsigned MINOR = (LIBBLADERF_API_VERSION >> 16U) & 0xffU;
    *version = {.major = 2,
                .minor = static_cast<std::uint16_t>(behavior.library_minor.value_or(MINOR)),
                .patch = 0,
                .describe = "fake"};
}

const char* bladerf_strerror(int error) {
    return error == BLADERF_ERR_IO ? "File or device I/O failure" : "unknown error";
}

int bladerf_get_device_list(bladerf_devinfo** devices) {
    *devices = new bladerf_devinfo{};
    std::strcpy((*devices)->serial, SERIAL);
    return 1;
}

void bladerf_free_device_list(bladerf_devinfo* devices) {
    delete devices;
}

int bladerf_open_with_devinfo(bladerf** device, bladerf_devinfo* info) {
    require(std::strcmp(info->serial, SERIAL) == 0, "opens a listed device");
    ++opened;
    *device = new bladerf;
    return 0;
}

void bladerf_close(bladerf* device) {
    require(!device->streaming, "does not close a device that is streaming");
    delete device;
}

const char* bladerf_get_board_name(bladerf*) {
    return behavior.classic ? "bladerf1" : "bladerf2";
}

int bladerf_is_fpga_configured(bladerf*) {
    return 1;
}

bladerf_dev_speed bladerf_device_speed(bladerf*) {
    return behavior.high_speed_usb ? BLADERF_DEVICE_SPEED_HIGH : BLADERF_DEVICE_SPEED_SUPER;
}

int bladerf_enable_feature(bladerf* device, bladerf_feature, bool enable) {
    require(!behavior.classic, "only oversamples on the micro");
    device->oversampled = enable;
    return 0;
}

int bladerf_get_frequency_range(bladerf*, bladerf_channel, const bladerf_range** range) {
    return give_range(range, CLASSIC_FREQUENCIES, MICRO_FREQUENCIES);
}

int bladerf_get_sample_rate_range(bladerf*, bladerf_channel, const bladerf_range** range) {
    return give_range(range, Limits{80'000, CLASSIC_RATE}, Limits{520'834, NATIVE_RATE});
}

int bladerf_get_bandwidth_range(bladerf*, bladerf_channel, const bladerf_range** range) {
    return give_range(range, Limits{1'500'000, 28'000'000}, Limits{200'000, 56'000'000});
}

int bladerf_get_gain_range(bladerf*, bladerf_channel, const bladerf_range** range) {
    return give_range(range, Limits{5, 66}, Limits{-15, 60});
}

int bladerf_set_frequency(bladerf* device, bladerf_channel, bladerf_frequency hz) {
    const auto [min, max] = behavior.classic ? CLASSIC_FREQUENCIES : MICRO_FREQUENCIES;
    const auto signed_hz = static_cast<std::int64_t>(hz);
    require(min <= signed_hz && signed_hz <= max, std::format("{} Hz is in range", hz));
    pretend_to_work(std::chrono::microseconds(500));
    const std::lock_guard lock(device->mutex);
    device->tuned = device->oscillator = hz;
    return 0;
}

int bladerf_set_sample_rate(bladerf* device, bladerf_channel, bladerf_sample_rate rate,
                            bladerf_sample_rate* actual) {
    require(!device->streaming, "sets the rate before streaming");
    require(device->quick_tunes.empty(), "sets the rate before saving quick tunes");
    require(device->rate <= NATIVE_RATE, "reopens the device after oversampling");
    require(rate <= (behavior.classic ? CLASSIC_RATE : NATIVE_RATE) || device->oversampled,
            std::format("{} S/s is in range", rate));
    device->rate = *actual = rate;
    return 0;
}

int bladerf_set_bandwidth(bladerf* device, bladerf_channel, bladerf_bandwidth bandwidth,
                          bladerf_bandwidth* actual) {
    require(!device->oversampled, "leaves the filter alone while oversampling");
    *actual = bandwidth;
    return 0;
}

int bladerf_set_gain_mode(bladerf*, bladerf_channel, bladerf_gain_mode) {
    return 0;
}

int bladerf_set_gain(bladerf*, bladerf_channel, bladerf_gain) {
    return 0;
}

int bladerf_enable_module(bladerf* device, bladerf_channel, bool enable) {
    require(!device->streaming, "switches the receiver before and after streaming");
    device->enabled_at = Clock::now();
    device->enabled = enable;
    return 0;
}

int bladerf_get_timestamp(bladerf* device, bladerf_direction, bladerf_timestamp* timestamp) {
    require(device->enabled, "reads the timestamp while enabled");
    pretend_to_work(std::chrono::microseconds(100));
    *timestamp = device->ticks_now();
    return 0;
}

int bladerf_get_quick_tune(bladerf* device, bladerf_channel, bladerf_quick_tune* tune) {
    const std::size_t slot = device->quick_tunes.size();
    require(behavior.classic || slot < QUICK_TUNE_SLOTS, "stays within the quick tune slots");
    device->quick_tunes[static_cast<std::uint32_t>(slot)] = device->tuned;
    tune->nfrac = static_cast<std::uint32_t>(slot);
    return 0;
}

int bladerf_schedule_retune(bladerf* device, bladerf_channel, bladerf_timestamp ticks,
                            bladerf_frequency hz, bladerf_quick_tune* tune) {
    if (!device->streaming) {
        return BLADERF_ERR_IO;
    }
    require(device->quick_tunes[tune->nfrac] == hz, "passes the quick tune of the frequency");
    pretend_to_work(std::chrono::microseconds(60));

    const std::lock_guard lock(device->mutex);
    if (device->retunes.size() >= RETUNE_QUEUE) {
        return BLADERF_ERR_QUEUE_FULL;
    }
    require(device->retunes.empty() || device->retunes.back().ticks <= ticks,
            "schedules retunes in order");
    device->retunes.push_back({std::max<std::uint64_t>(ticks, device->ticks_now()), hz});
    return 0;
}

int bladerf_cancel_scheduled_retunes(bladerf* device, bladerf_channel) {
    const std::lock_guard lock(device->mutex);
    device->retunes.clear();
    return 0;
}

int bladerf_init_stream(struct bladerf_stream** stream, bladerf* device, bladerf_stream_cb callback,
                        void*** buffers, size_t num_buffers, bladerf_format format,
                        size_t samples_per_buffer, size_t num_transfers, void* data) {
    const bool wide = format == BLADERF_FORMAT_SC16_Q11_META;
    const std::size_t bytes = samples_per_buffer * (wide ? 4 : 2);
    const double queued = static_cast<double>(num_transfers * samples_per_buffer) / device->rate;
    require(wide || format == BLADERF_FORMAT_SC8_Q7_META, "uses a format with timestamps");
    require(wide || !behavior.classic, "streams 8 bits on the micro only");
    require(!wide || !device->oversampled, "streams 8 bits while oversampling");
    require(samples_per_buffer % 1024 == 0 && num_transfers <= num_buffers, "has a valid layout");
    require(queued < 0.9, "does not let transfers time out");
    require(num_transfers * bytes <= 16U << 20U, "stays within the usbfs limit");

    auto* created =
        new StreamState{device, callback, data, wide, samples_per_buffer, num_transfers, {}, {}};
    for (std::size_t n = 0; n < num_buffers; ++n) {
        created->storage.emplace_back(bytes / sizeof(std::uint64_t));
        created->buffers.push_back(created->storage.back().data());
    }
    *stream = created;
    *buffers = created->buffers.data();
    return 0;
}

int bladerf_stream(struct bladerf_stream* stream, bladerf_channel_layout) {
    bladerf& device = *stream->device;
    require(device.enabled, "enables the receiver before streaming");
    device.streaming = true;

    Reception reception(*stream);
    std::vector<void*> queue(stream->buffers.begin(),
                             stream->buffers.begin() +
                                 static_cast<std::ptrdiff_t>(stream->transfers));
    int status = 0;
    for (std::size_t slot = 0;; slot = (slot + 1) % queue.size()) {
        const double now = Seconds(Clock::now() - device.enabled_at).count();
        if (behavior.failure_seconds > 0.0 && now > behavior.failure_seconds) {
            status = BLADERF_ERR_IO;
            break;
        }
        reception.wait_for_samples();
        reception.fill(queue[slot]);

        bladerf_metadata metadata{};
        queue[slot] = stream->callback(&device, stream, &metadata, queue[slot],
                                       stream->samples_per_buffer, stream->user_data);
        if (queue[slot] == BLADERF_STREAM_SHUTDOWN) {
            break;
        }
    }
    device.streaming = false;
    return status;
}

void bladerf_deinit_stream(struct bladerf_stream* stream) {
    require(!stream->device->streaming, "does not free a running stream");
    delete stream;
}

} // extern "C"
