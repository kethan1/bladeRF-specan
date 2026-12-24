// Measures how much signal the engine could process if the radio were faster.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>

#include <format>

#include "engine/engine.hpp"
#include "radio/recycler.hpp"
#include "radio/simulator/simulator.hpp"

using namespace specan;
using namespace std::chrono_literals;

namespace {

using Seconds = std::chrono::duration<double>;

constexpr std::size_t MESSAGE_BYTES = 2048;
constexpr std::size_t MESSAGES_PER_BLOCK = 64;
constexpr std::size_t BLOCKS = 128;

// Delivers the same blocks as fast as they are taken.
class Replay final : public Radio {
  public:
    explicit Replay(std::atomic<std::uint64_t>& delivered) : delivered_(delivered) {}
    ~Replay() override {
        stop();
    }

    const Capabilities& capabilities() const override {
        return capabilities_;
    }
    void configure(const RxConfig& config, std::span<const std::uint64_t>,
                   const Progress&) override {
        format_ = {config.format, MESSAGE_BYTES};
    }
    void set_gain(Gain) override {}
    void tune(std::uint64_t) override {}
    bool schedule_hop(std::size_t, std::uint64_t) override {
        return false;
    }
    std::uint64_t timestamp() override {
        return delivered_;
    }

    Stream start() override {
        for (std::size_t n = 0; n < BLOCKS; ++n) {
            blocks_.add(make_noise(n));
        }
        channel_ = std::make_shared<Channel<Block>>();
        worker_ = std::jthread([this](const std::stop_token& stop) { deliver(stop); });
        return {format_, channel_};
    }

    void stop() override {
        if (worker_.joinable()) {
            worker_.request_stop();
            worker_.join();
            channel_->close();
        }
    }

  private:
    struct alignas(64) Message {
        std::byte bytes[MESSAGE_BYTES];
    };
    using Buffer = std::vector<Message>;

    // Components stay within ±127, which is valid in either format.
    static std::unique_ptr<Buffer> make_noise(std::uint64_t seed) {
        auto buffer = std::make_unique<Buffer>(MESSAGES_PER_BLOCK);
        auto* samples = reinterpret_cast<std::int16_t*>(buffer->data());
        for (std::size_t n = 0; n < MESSAGES_PER_BLOCK * MESSAGE_BYTES / sizeof(*samples); ++n) {
            seed = seed * 6364136223846793005U + 1442695040888963407U;
            samples[n] = static_cast<std::int8_t>(seed >> 56U);
        }
        return buffer;
    }

    void deliver(const std::stop_token& stop) {
        std::uint64_t position = 0;
        while (!stop.stop_requested()) {
            auto buffer = blocks_.take();
            if (buffer == nullptr) {
                std::this_thread::sleep_for(50us);
                continue;
            }
            for (Message& message : *buffer) {
                write_timestamp(message.bytes, position);
                position += format_.samples_per_message();
            }
            delivered_ = position;
            const std::shared_ptr<Buffer> shared = blocks_.lend(std::move(buffer));
            channel_->push({{shared, shared->front().bytes}, MESSAGES_PER_BLOCK * MESSAGE_BYTES});
        }
    }

    Capabilities capabilities_ = Simulator().capabilities();
    std::atomic<std::uint64_t>& delivered_;
    WireFormat format_;
    Recycler<Buffer> blocks_;
    std::shared_ptr<Channel<Block>> channel_;
    std::jthread worker_;
};

void measure(SampleFormat format, Overlap overlap, bool density) {
    const double rate = format == SampleFormat::sc8_q7 ? 122.88e6 : 61.44e6;
    Settings settings;
    settings.span = Span::around(1e9, 0.75 * rate);
    settings.format = format;
    settings.overlap = overlap;
    settings.density = density;

    std::atomic<std::uint64_t> delivered = 0;
    Engine engine(settings, [&] { return std::make_unique<Replay>(delivered); }, [] {});
    std::this_thread::sleep_for(500ms);

    const std::uint64_t before = delivered;
    const auto started = std::chrono::steady_clock::now();
    const std::clock_t processor_time = std::clock();
    std::this_thread::sleep_for(2s);
    const auto samples = static_cast<double>(delivered - before);
    const double elapsed = Seconds(std::chrono::steady_clock::now() - started).count();
    const double busy = static_cast<double>(std::clock() - processor_time) / CLOCKS_PER_SEC;

    std::cout << std::format("{:>7}  {:>6}%  {:>7}  {:>6.0f} MS/s  {:>6.0f} MS/s  {:>5.2f}\n",
                             format == SampleFormat::sc8_q7 ? "8-bit" : "12-bit", percent(overlap),
                             density ? "yes" : "no", samples / elapsed / 1e6, samples / busy / 1e6,
                             rate * busy / samples)
              << std::flush;
}

} // namespace

int main() {
    std::cout << "samples  overlap  density   throughput     per core  cores for real time\n";
    for (const SampleFormat format : {SampleFormat::sc16_q11, SampleFormat::sc8_q7}) {
        measure(format, Overlap::none, false);
        measure(format, Overlap::half, false);
        measure(format, Overlap::half, true);
        measure(format, Overlap::three_quarters, true);
    }
}
