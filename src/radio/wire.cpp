#include "radio/wire.hpp"

#include <algorithm>
#include <bit>
#include <cstring>
#include <limits>

namespace specan {
namespace {

static_assert(std::endian::native == std::endian::little, "messages are read in place");

constexpr std::size_t HEADER_BYTES = 16;
constexpr std::size_t TIMESTAMP_OFFSET = 4;

} // namespace

std::size_t WireFormat::samples_per_message() const {
    return (message_bytes - HEADER_BYTES) / bytes_per_sample(sample);
}

std::uint64_t read_timestamp(std::span<const std::byte> message) {
    std::uint64_t timestamp = 0;
    std::memcpy(&timestamp, message.data() + TIMESTAMP_OFFSET, sizeof(timestamp));
    return timestamp;
}

void write_timestamp(std::span<std::byte> message, std::uint64_t timestamp) {
    std::memcpy(message.data() + TIMESTAMP_OFFSET, &timestamp, sizeof(timestamp));
}

template <typename Sample> std::span<const Sample> samples_of(std::span<const std::byte> message) {
    const auto payload = message.subspan(HEADER_BYTES);
    return {reinterpret_cast<const Sample*>(payload.data()), payload.size() / sizeof(Sample)};
}

template <typename Sample> std::span<Sample> samples_of(std::span<std::byte> message) {
    const auto payload = message.subspan(HEADER_BYTES);
    return {reinterpret_cast<Sample*>(payload.data()), payload.size() / sizeof(Sample)};
}

template std::span<const IqSample> samples_of(std::span<const std::byte>);
template std::span<const WideIqSample> samples_of(std::span<const std::byte>);
template std::span<IqSample> samples_of(std::span<std::byte>);
template std::span<WideIqSample> samples_of(std::span<std::byte>);

std::optional<SampleClock> SampleClock::calibrate(const WireFormat& format,
                                                  std::span<const std::byte> block) {
    // Lost samples only ever lengthen a step, so the shortest one is gap-free.
    auto shortest = std::numeric_limits<std::uint64_t>::max();
    for (std::size_t offset = format.message_bytes; offset + format.message_bytes <= block.size();
         offset += format.message_bytes) {
        const std::uint64_t previous =
            read_timestamp(block.subspan(offset - format.message_bytes, format.message_bytes));
        const std::uint64_t current = read_timestamp(block.subspan(offset, format.message_bytes));
        if (current > previous) {
            shortest = std::min(shortest, current - previous);
        }
    }
    if (shortest == std::numeric_limits<std::uint64_t>::max()) {
        return std::nullopt;
    }
    return SampleClock(std::max<std::uint64_t>(format.samples_per_message() / shortest, 1));
}

} // namespace specan
