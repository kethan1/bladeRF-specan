#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>
#include <initializer_list>
#include <thread>
#include <vector>

#include "radio/channel.hpp"
#include "radio/recycler.hpp"
#include "radio/span.hpp"
#include "radio/wire.hpp"

using namespace specan;
using namespace std::chrono_literals;

namespace {

constexpr WireFormat kNarrow{SampleFormat::kSc8Q7, 2048};

std::vector<std::byte> messages(std::initializer_list<std::uint64_t> timestamps) {
    std::vector<std::byte> block(timestamps.size() * kNarrow.message_bytes);
    std::size_t offset = 0;
    for (const std::uint64_t timestamp : timestamps) {
        write_timestamp(std::span(block).subspan(offset, kNarrow.message_bytes), timestamp);
        offset += kNarrow.message_bytes;
    }
    return block;
}

}  // namespace

TEST_CASE("spans are moved before they are shrunk") {
    constexpr Span kBounds{70.0, 6000.0};
    CHECK(Span{50.0, 150.0}.fit(kBounds) == Span{70.0, 170.0});
    CHECK(Span{5950.0, 6050.0}.fit(kBounds) == Span{5900.0, 6000.0});
    CHECK(Span{0.0, 9000.0}.fit(kBounds) == kBounds);
}

TEST_CASE("messages hold the expected number of samples") {
    CHECK(kNarrow.samples_per_message() == 1016);
    CHECK(WireFormat{SampleFormat::kSc16Q11, 2048}.samples_per_message() == 508);
}

TEST_CASE("the sample clock detects ticks that span two samples") {
    CHECK(SampleClock::calibrate(kNarrow, messages({0, 1016, 2032}))->samples(10) == 10);
    const auto halved = SampleClock::calibrate(kNarrow, messages({0, 508, 1016}));
    CHECK(halved->samples(10) == 20);
    CHECK(halved->ticks(21) == 11);
}

TEST_CASE("the sample clock ignores gaps") {
    CHECK(SampleClock::calibrate(kNarrow, messages({0, 9000, 10016}))->samples(1) == 1);
    CHECK_FALSE(SampleClock::calibrate(kNarrow, messages({0})));
}

TEST_CASE("channels drop items when full and drain after closing") {
    Channel<int> channel(2);
    CHECK(channel.push(1));
    CHECK(channel.push(2));
    CHECK_FALSE(channel.push(3));
    channel.close();
    CHECK_FALSE(channel.push(4));
    CHECK(channel.pop_for(0ms) == 1);
    CHECK(channel.try_pop() == 2);
    CHECK_FALSE(channel.pop_for(10s));
}

TEST_CASE("closing a channel wakes its consumer") {
    Channel<int> channel;
    const std::jthread closer([&] { channel.close(); });
    CHECK_FALSE(channel.pop_for(10s));
}

TEST_CASE("recycled objects come back after their last user") {
    Recycler<int> recycler;
    recycler.add(std::make_unique<int>(7));
    auto shared = recycler.lend(recycler.take());
    const auto copy = shared;
    CHECK(recycler.take() == nullptr);
    shared.reset();
    CHECK(recycler.take() == nullptr);
    const_cast<std::shared_ptr<int>&>(copy).reset();
    CHECK(*recycler.take() == 7);
}
