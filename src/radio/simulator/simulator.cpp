#include "radio/simulator/simulator.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "radio/recycler.hpp"
#include "radio/simulator/scene.hpp"

namespace specan {
namespace {

using Clock = std::chrono::steady_clock;
using Seconds = std::chrono::duration<double>;

constexpr std::size_t kMessageBytes = 2048;
constexpr std::size_t kRetuneQueue = 16;
constexpr std::size_t kSpareBlocks = 128;
constexpr double kSettleSeconds = 100e-6;
constexpr int kAutomaticGain = 40;

struct alignas(64) Message {
    std::byte bytes[kMessageBytes];
};
using Buffer = std::vector<Message>;

template <typename T>
void quantize(std::span<const std::complex<float>> signal, float full_scale,
              std::span<Iq<T>> samples) {
    // Rounds half up without the library call std::round needs.
    constexpr int kOffset = 1 << 15;
    const float limit = full_scale - 1.0F;
    const auto convert = [&](float value) {
        const float scaled = std::clamp(value * full_scale, -limit, limit);
        return static_cast<T>(static_cast<int>(scaled + kOffset + 0.5F) - kOffset);
    };
    for (std::size_t n = 0; n < samples.size(); ++n) {
        samples[n] = {convert(signal[n].real()), convert(signal[n].imag())};
    }
}

}  // namespace

/// Receiver state shared with the generator. Positions count samples.
class Simulator::Tuner {
public:
    struct State {
        std::uint64_t center;
        int gain;
        bool settled;
    };

    void set_gain(int gain) {
        const std::lock_guard lock(mutex_);
        gain_ = gain;
    }

    /// Returns false when too many retunes after `now` are waiting.
    bool schedule(std::uint64_t position, std::uint64_t hz, std::uint64_t now) {
        const std::lock_guard lock(mutex_);
        const auto waiting =
            std::ranges::count_if(retunes_, [&](const Retune& r) { return r.position > now; });
        if (waiting >= static_cast<std::ptrdiff_t>(kRetuneQueue)) {
            return false;
        }
        retunes_.push_back({std::max(position, now), hz});
        return true;
    }

    State advance_to(std::uint64_t position, std::uint64_t settle) {
        const std::lock_guard lock(mutex_);
        while (!retunes_.empty() && retunes_.front().position <= position) {
            center_ = retunes_.front().center;
            settled_from_ = retunes_.front().position + settle;
            retunes_.pop_front();
        }
        return {center_, gain_, position >= settled_from_};
    }

    /// Completes outstanding retunes and forgets positions of the last stream.
    void restart() {
        const std::lock_guard lock(mutex_);
        if (!retunes_.empty()) {
            center_ = retunes_.back().center;
            retunes_.clear();
        }
        settled_from_ = 0;
    }

private:
    struct Retune {
        std::uint64_t position;
        std::uint64_t center;
    };

    std::mutex mutex_;
    std::uint64_t center_ = 100'000'000;
    int gain_ = 30;
    std::deque<Retune> retunes_;
    std::uint64_t settled_from_ = 0;
};

class Simulator::Generator {
public:
    Generator(const RxConfig& config, std::uint64_t samples_per_tick, Clock::time_point started,
              std::shared_ptr<Tuner> tuner, std::shared_ptr<Channel<Block>> blocks)
        : config_(config),
          samples_per_tick_(samples_per_tick),
          started_(started),
          tuner_(std::move(tuner)),
          blocks_(std::move(blocks)),
          scene_(config.sample_rate) {
        const std::size_t messages =
            config.samples_per_block() * bytes_per_sample(config.format) / kMessageBytes;
        const std::size_t held = config.held_samples / config.samples_per_block() + 1;
        for (std::size_t n = 0; n < held + kSpareBlocks; ++n) {
            buffers_.add(std::make_unique<Buffer>(messages));
        }
    }

    void run(const std::stop_token& stop) {
        while (!stop.stop_requested()) {
            auto buffer = buffers_.take();
            if (buffer == nullptr) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }
            wait_until_past(buffer->size() * samples_per_message_);
            for (Message& message : *buffer) {
                fill(message);
            }
            const std::size_t size = buffer->size() * kMessageBytes;
            const auto shared = buffers_.lend(std::move(buffer));
            blocks_->push({{shared, shared->front().bytes}, size});
        }
    }

private:
    /// Like the real thing, only ever deliver samples from the past, and drop
    /// some when falling behind.
    void wait_until_past(std::uint64_t samples) {
        constexpr double kMaxLagSeconds = 0.05;
        const double rate = config_.sample_rate;
        const auto now =
            static_cast<std::uint64_t>(Seconds(Clock::now() - started_).count() * rate);
        if (now > position_ + samples + static_cast<std::uint64_t>(kMaxLagSeconds * rate)) {
            position_ = (now - samples) / samples_per_message_ * samples_per_message_;
        }
        if (position_ + samples > now) {
            const auto ahead = static_cast<double>(position_ + samples - now);
            std::this_thread::sleep_for(Seconds(ahead / rate));
        }
    }

    void fill(Message& message) {
        const auto settle = static_cast<std::uint64_t>(kSettleSeconds * config_.sample_rate);
        const auto [center, gain, settled] = tuner_->advance_to(position_, settle);
        const auto signal = scene_.render(center, gain, settled, position_, samples_per_message_);

        const std::span<std::byte> bytes(message.bytes);
        write_timestamp(bytes, position_ / samples_per_tick_);
        if (config_.format == SampleFormat::kSc16Q11) {
            quantize(signal, full_scale(config_.format), samples_of<std::int16_t>(bytes));
        } else {
            quantize(signal, full_scale(config_.format), samples_of<std::int8_t>(bytes));
        }
        position_ += samples_per_message_;
    }

    RxConfig config_;
    std::size_t samples_per_message_ =
        WireFormat{config_.format, kMessageBytes}.samples_per_message();
    std::uint64_t samples_per_tick_;
    Clock::time_point started_;
    std::shared_ptr<Tuner> tuner_;
    std::shared_ptr<Channel<Block>> blocks_;
    Scene scene_;
    Recycler<Buffer> buffers_;
    std::uint64_t position_ = 0;
};

Simulator::Simulator()
    : capabilities_{.model = "Simulated bladeRF",
                    .serial = "simulator",
                    .frequency = {70e6, 6e9},
                    .min_gain = -15,
                    .max_gain = 60,
                    .bandwidth = 56e6,
                    .min_sample_rate = 520'834,
                    .native_sample_rate = 61'440'000,
                    .wide_sample_rate = 61'440'000,
                    .narrow_sample_rate = 122'880'000,
                    .max_hops = 256},
      tuner_(std::make_shared<Tuner>()) {}

Simulator::~Simulator() {
    stop();
}

void Simulator::configure(const RxConfig& config, std::span<const std::uint64_t> hops,
                          const Progress& progress) {
    config_ = config;
    hops_.assign(hops.begin(), hops.end());
    progress(hops.size());
}

void Simulator::set_gain(Gain gain) {
    tuner_->set_gain(gain.value_or(kAutomaticGain));
}

void Simulator::tune(std::uint64_t hz) {
    const std::uint64_t now = position();
    tuner_->schedule(now, hz, now);
}

bool Simulator::schedule_hop(std::size_t hop, std::uint64_t timestamp) {
    return tuner_->schedule(timestamp * samples_per_tick(), hops_[hop], position());
}

std::uint64_t Simulator::timestamp() {
    return position() / samples_per_tick();
}

std::uint64_t Simulator::position() const {
    if (!started_) {
        return 0;
    }
    return static_cast<std::uint64_t>(Seconds(Clock::now() - *started_).count() *
                                      config_.sample_rate);
}

std::uint64_t Simulator::samples_per_tick() const {
    return config_.sample_rate > capabilities_.native_sample_rate ? 2 : 1;
}

Stream Simulator::start() {
    tuner_->restart();
    blocks_ = std::make_shared<Channel<Block>>();
    started_ = Clock::now();
    worker_ = std::jthread([this, started = *started_](const std::stop_token& stop) {
        Generator(config_, samples_per_tick(), started, tuner_, blocks_).run(stop);
    });
    return {{config_.format, kMessageBytes}, blocks_};
}

void Simulator::stop() {
    if (!started_) {
        return;
    }
    worker_.request_stop();
    worker_.join();
    blocks_->close();
    started_.reset();
    tuner_->restart();
}

}  // namespace specan
