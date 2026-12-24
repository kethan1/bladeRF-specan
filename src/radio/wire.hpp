#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "dsp/iq.hpp"

namespace specan {

// Samples are interleaved I/Q pairs of this many bits per component.
enum class SampleFormat { sc16_q11, sc8_q7 };

constexpr std::size_t bytes_per_sample(SampleFormat format) {
    return format == SampleFormat::sc16_q11 ? 4 : 2;
}

// Largest magnitude of a sample component.
constexpr float full_scale(SampleFormat format) {
    return format == SampleFormat::sc16_q11 ? 2048.0F : 128.0F;
}

// Layout of a block of samples.
//
// Blocks consist of messages. Each starts with a 16-byte little-endian header holding a reserved
// word, a 64-bit timestamp and flags. Samples fill the rest.
struct WireFormat {
    SampleFormat sample = SampleFormat::sc16_q11;
    std::size_t message_bytes = 0;

    [[nodiscard]] std::size_t samples_per_message() const;
};

std::uint64_t read_timestamp(std::span<const std::byte> message);
void write_timestamp(std::span<std::byte> message, std::uint64_t timestamp);

template <typename T> std::span<const Iq<T>> samples_of(std::span<const std::byte> message);
template <typename T> std::span<Iq<T>> samples_of(std::span<std::byte> message);

// Converts between the radio's timestamp ticks and sample counts.
//
// The FPGA derives its counter from the sample clock, but at oversampled rates each tick can span
// two samples. The ratio is therefore read off the stream.
class SampleClock {
  public:
    // Fails for blocks of less than two messages.
    static std::optional<SampleClock> calibrate(const WireFormat& format,
                                                std::span<const std::byte> block);

    [[nodiscard]] std::uint64_t samples(std::uint64_t ticks) const {
        return ticks * samples_per_tick_;
    }
    [[nodiscard]] std::uint64_t ticks(std::uint64_t samples) const {
        return (samples + samples_per_tick_ - 1) / samples_per_tick_;
    }

  private:
    explicit SampleClock(std::uint64_t samples_per_tick) : samples_per_tick_(samples_per_tick) {}

    std::uint64_t samples_per_tick_;
};

} // namespace specan
