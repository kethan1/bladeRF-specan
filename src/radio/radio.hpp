#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>

#include "radio/channel.hpp"
#include "radio/wire.hpp"
#include "specan/core/spectrum/frequency_range.hpp"

namespace specan {

// Gain in decibels, or automatic.
using Gain = std::optional<int>;

class RadioError : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct RadioInfo {
    std::string model;
    std::string serial;
};

// What a radio can do. The defaults are those of a bladeRF 2.0 micro on USB 3.
struct RadioLimits {
    FrequencyRange frequency{70'000'000, 6'000'000'000};
    int min_gain = -15;
    int max_gain = 60;
    // Widest analog filter.
    double bandwidth = 56e6;
    std::uint32_t min_sample_rate = 520'834;
    // Highest rate the analog filter still applies to.
    std::uint32_t native_sample_rate = 61'440'000;
    // Highest rate with 16-bit samples.
    std::uint32_t wide_sample_rate = 61'440'000;
    // Highest rate with 8-bit samples, if supported.
    std::optional<std::uint32_t> narrow_sample_rate = 122'880'000;
    // Tunings the radio can store for a sweep.
    std::optional<std::size_t> max_tunings = 256;

    [[nodiscard]] std::uint32_t max_sample_rate(SampleFormat format) const;

    // Bandwidth that is reasonably flat and free of aliases.
    [[nodiscard]] double usable_bandwidth(std::uint32_t sample_rate) const;

    friend bool operator==(const RadioLimits&, const RadioLimits&) = default;
};

// Receiver setup that can only change while the stream is stopped.
struct RxConfig {
    SampleFormat format = SampleFormat::sc16_q11;
    std::uint32_t sample_rate = 0;
    // Analog filter bandwidth, or none to run without a filter.
    std::optional<std::uint32_t> bandwidth;
    // Samples the consumer may hold on to without starving the stream.
    std::size_t held_samples = 0;

    // Splits the stream so that latency stays low at slow rates and the per-block overhead stays
    // low at fast ones.
    [[nodiscard]] std::size_t samples_per_block() const;

    bool operator==(const RxConfig&) const = default;
};

// Raw samples as they arrived from the radio. Copies share the memory, which goes back to the radio
// with the last of them.
class Block {
  public:
    Block() = default;
    Block(std::shared_ptr<const std::byte> data, std::size_t size)
        : data_(std::move(data)), size_(size) {}

    [[nodiscard]] std::span<const std::byte> bytes() const {
        return {data_.get(), size_};
    }

  private:
    std::shared_ptr<const std::byte> data_;
    std::size_t size_ = 0;
};

// The receiving end of a running radio. The channel closes when it stops.
struct Stream {
    WireFormat format;
    std::shared_ptr<Channel<Block>> blocks;
};

// A radio that streams timestamped samples. Failures throw `RadioError`.
//
// Timestamps are in the radio's own ticks, which may span several samples. The engine derives the
// ratio from the stream.
class Radio {
  public:
    using Progress = std::function<void(std::size_t done)>;

    virtual ~Radio() = default;

    [[nodiscard]] virtual const RadioInfo& info() const = 0;
    [[nodiscard]] virtual const RadioLimits& limits() const = 0;

    // Prepares for streaming, storing `tunings` for schedule_tuning().
    virtual void configure(const RxConfig& config, std::span<const std::uint64_t> tunings,
                           const Progress& progress) = 0;

    virtual void set_gain(Gain gain) = 0;

    virtual void tune(std::uint64_t hz) = 0;

    // Queues a change to a stored tuning. Returns false when the queue is full.
    [[nodiscard]] virtual bool schedule_tuning(std::size_t tuning, std::uint64_t timestamp) = 0;

    // Current time of the running stream.
    [[nodiscard]] virtual std::uint64_t timestamp() = 0;

    virtual Stream start() = 0;

    // Ends the stream, reporting any error that ended it early.
    virtual void stop() = 0;
};

} // namespace specan
