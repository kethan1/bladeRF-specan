#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <initializer_list>
#include <thread>
#include <vector>

#include "radio/channel.hpp"
#include "radio/recycler.hpp"
#include "radio/wire.hpp"

using namespace specan;
using namespace std::chrono_literals;

namespace {

constexpr WireFormat NARROW{SampleFormat::sc8_q7, 2048};

std::vector<std::byte> messages(std::initializer_list<std::uint64_t> timestamps) {
    std::vector<std::byte> block(timestamps.size() * NARROW.message_bytes);
    std::size_t offset = 0;
    for (const std::uint64_t timestamp : timestamps) {
        write_timestamp(std::span(block).subspan(offset, NARROW.message_bytes), timestamp);
        offset += NARROW.message_bytes;
    }
    return block;
}

} // namespace

TEST_CASE("messages hold the expected number of samples", "[wire]") {
    CHECK(NARROW.samples_per_message() == 1016);
    CHECK(WireFormat{SampleFormat::sc16_q11, 2048}.samples_per_message() == 508);
}

TEST_CASE("the sample clock detects ticks that span two samples", "[wire]") {
    CHECK(SampleClock::calibrate(NARROW, messages({0, 1016, 2032}))->samples(10) == 10);
    const auto halved = SampleClock::calibrate(NARROW, messages({0, 508, 1016}));
    CHECK(halved->samples(10) == 20);
    CHECK(halved->ticks(21) == 11);
}

TEST_CASE("the sample clock ignores gaps", "[wire]") {
    CHECK(SampleClock::calibrate(NARROW, messages({0, 9000, 10016}))->samples(1) == 1);
    CHECK_FALSE(SampleClock::calibrate(NARROW, messages({0})));
}

TEST_CASE("channels drop items when full and drain after closing", "[channel]") {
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

TEST_CASE("closing a channel wakes its consumer", "[channel]") {
    Channel<int> channel;
    const std::jthread closer([&] { channel.close(); });
    CHECK_FALSE(channel.pop_for(10s));
}

TEST_CASE("recycled objects come back after their last user", "[recycler]") {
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
