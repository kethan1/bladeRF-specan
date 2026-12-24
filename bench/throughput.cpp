// Measures how much signal the engine could process if the radio were faster.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <format>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>

#include "engine/engine.hpp"
#include "radio/recycler.hpp"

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

    [[nodiscard]] const RadioInfo& info() const override {
        return info_;
    }
    [[nodiscard]] const RadioLimits& limits() const override {
        return limits_;
    }
    void configure(const RxConfig& config, std::span<const std::uint64_t>,
                   const Progress&) override {
        format_ = {config.format, MESSAGE_BYTES};
    }
    void set_gain(Gain) override {}
    void tune(std::uint64_t) override {}
    [[nodiscard]] bool schedule_tuning(std::size_t, std::uint64_t) override {
        return false;
    }
    [[nodiscard]] std::uint64_t timestamp() override {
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

    RadioInfo info_;
    RadioLimits limits_;
    std::atomic<std::uint64_t>& delivered_;
    WireFormat format_;
    Recycler<Buffer> blocks_;
    std::shared_ptr<Channel<Block>> channel_;
    std::jthread worker_;
};

class Discard final : public SpectrumConsumer {
    void begin(std::shared_ptr<const SpectrumLayout> /*layout*/) override {}
    void update(std::uint32_t /*first_bin*/, std::span<const float> /*power*/) override {}
    void end_sweep(TimePoint /*time*/) override {}
};

void measure(SampleFormat format, double bin_width_hz) {
    SweepConfig config;
    config.format = format;
    config.bin_width_hz = bin_width_hz;
    config.ranges = {format == SampleFormat::sc8_q7 ? FrequencyRange{955'000'000, 1'045'000'000}
                                                    : FrequencyRange{975'000'000, 1'025'000'000}};

    std::atomic<std::uint64_t> delivered = 0;
    Discard consumer;
    Engine engine([&] { return std::make_unique<Replay>(delivered); }, consumer);
    engine.configure(config);
    engine.start();
    while (engine.take_stats().results == 0) {
        std::this_thread::sleep_for(10ms);
    }

    const std::uint64_t before = delivered;
    const auto started = std::chrono::steady_clock::now();
    const std::clock_t processor_time = std::clock();
    std::this_thread::sleep_for(2s);
    const auto samples = static_cast<double>(delivered - before);
    const double elapsed = Seconds(std::chrono::steady_clock::now() - started).count();
    const double busy = static_cast<double>(std::clock() - processor_time) / CLOCKS_PER_SEC;

    const auto plan = engine.plan();
    std::cout << std::format("{:>7}  {:>8}  {:>6.0f} MS/s  {:>6.0f} MS/s  {:>5.2f}\n",
                             format == SampleFormat::sc8_q7 ? "8 bits" : "12 bits", plan->fft_size,
                             samples / elapsed / 1e6, samples / busy / 1e6,
                             plan->rx.sample_rate * busy / samples)
              << std::flush;
}

} // namespace

int main() {
    std::cout << "samples  FFT size   throughput     per core  cores for real time\n";
    for (const SampleFormat format : {SampleFormat::sc16_q11, SampleFormat::sc8_q7}) {
        for (const double bin_width_hz : {61e3, 15e3, 4e3, 1e3}) {
            measure(format, bin_width_hz);
        }
    }
}
