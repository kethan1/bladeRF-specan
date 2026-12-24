#include "engine/history.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <vector>

using namespace specan;
using Catch::Approx;

namespace {

// Messages of eight samples that hold their own position in both components.
class Recording {
  public:
    static constexpr WireFormat FORMAT{SampleFormat::sc16_q11, 48};
    static constexpr std::uint64_t SAMPLES = 8;

    static Block block(std::initializer_list<std::uint64_t> timestamps) {
        struct alignas(16) Message {
            std::byte bytes[48];
        };
        const std::size_t size = timestamps.size() * sizeof(Message);
        const auto messages = std::make_shared<std::vector<Message>>(timestamps.size());
        auto message = messages->begin();
        for (const std::uint64_t timestamp : timestamps) {
            const std::span<std::byte> bytes = message++->bytes;
            write_timestamp(bytes, timestamp);
            auto position = static_cast<std::int16_t>(timestamp);
            for (auto& sample : samples_of<WideIqSample>(bytes)) {
                sample = {position, position};
                ++position;
            }
        }
        return {{messages, messages->front().bytes}, size};
    }

    static History history(std::initializer_list<std::initializer_list<std::uint64_t>> blocks) {
        const Block regular = block({0, SAMPLES});
        History history(FORMAT, *SampleClock::calibrate(FORMAT, regular.bytes()));
        for (const auto& timestamps : blocks) {
            history.push(block(timestamps));
        }
        return history;
    }
};

// The mean of the samples in a segment, which is its magnitude at DC.
double mean_of_segment(const History::Run& run, std::uint64_t position, std::size_t size) {
    WindowedFft fft(size, WindowType::rectangular, 1.0);
    run.load(fft, position);
    return fft.transform({})[0].real();
}

} // namespace

TEST_CASE("segments span messages and blocks", "[history]") {
    const History history = Recording::history({{0, 8}, {16, 24}});
    REQUIRE(history.runs().size() == 1);
    for (const std::uint64_t position : {0U, 3U, 7U, 15U, 16U}) {
        const double expected = static_cast<double>(position) + 7.5;
        CHECK(mean_of_segment(history.runs()[0], position, 16) == Approx(expected));
    }
}

TEST_CASE("gaps split runs and are counted", "[history]") {
    History history = Recording::history({{0, 8}, {40, 48}});
    CHECK(history.runs().size() == 2);
    CHECK(history.run_covering(10, 42) == nullptr);
    REQUIRE(history.run_covering(40, 56) != nullptr);
    CHECK(mean_of_segment(*history.run_covering(40, 56), 40, 16) == Approx(47.5));
    CHECK(history.take_received() == 32);
    CHECK(history.take_lost() == 24);
    CHECK(history.take_lost() == 0);
}

TEST_CASE("discarding keeps partially used messages and notices later gaps", "[history]") {
    History history = Recording::history({{0, 8, 16}});
    history.discard_before(12);
    CHECK(history.runs()[0].start() == 8);
    CHECK(mean_of_segment(history.runs()[0], 12, 8) == Approx(15.5));

    history.discard_before(24);
    CHECK(history.end() == 24);
    history.push(Recording::block({32}));
    CHECK(history.take_lost() == 8);
}

TEST_CASE("the level of a stretch covers its own samples only", "[history]") {
    const History history = Recording::history({{0, 8}, {16, 24}});
    const SignalLevel level = history.runs()[0].level(5, 21);
    CHECK(level.mean.real() == Approx(12.5));
    CHECK(level.mean.imag() == Approx(12.5));
    CHECK(level.peak == 20);
}
