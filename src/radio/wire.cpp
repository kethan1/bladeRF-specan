#include "radio/wire.hpp"

#include <algorithm>
#include <bit>
#include <cstring>
#include <limits>

namespace specan {
namespace {

static_assert(std::endian::native == std::endian::little, "messages are read in place");

constexpr std::size_t kHeaderBytes = 16;
constexpr std::size_t kTimestampOffset = 4;

}  // namespace

std::size_t WireFormat::samples_per_message() const {
    return (message_bytes - kHeaderBytes) / bytes_per_sample(sample);
}

std::uint64_t read_timestamp(std::span<const std::byte> message) {
    std::uint64_t timestamp = 0;
    std::memcpy(&timestamp, message.data() + kTimestampOffset, sizeof(timestamp));
    return timestamp;
}

void write_timestamp(std::span<std::byte> message, std::uint64_t timestamp) {
    std::memcpy(message.data() + kTimestampOffset, &timestamp, sizeof(timestamp));
}

template <typename T>
std::span<const Iq<T>> samples_of(std::span<const std::byte> message) {
    const auto payload = message.subspan(kHeaderBytes);
    return {reinterpret_cast<const Iq<T>*>(payload.data()), payload.size() / sizeof(Iq<T>)};
}

template <typename T>
std::span<Iq<T>> samples_of(std::span<std::byte> message) {
    const auto payload = message.subspan(kHeaderBytes);
    return {reinterpret_cast<Iq<T>*>(payload.data()), payload.size() / sizeof(Iq<T>)};
}

template std::span<const Iq<std::int8_t>> samples_of(std::span<const std::byte>);
template std::span<const Iq<std::int16_t>> samples_of(std::span<const std::byte>);
template std::span<Iq<std::int8_t>> samples_of(std::span<std::byte>);
template std::span<Iq<std::int16_t>> samples_of(std::span<std::byte>);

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

}  // namespace specan
