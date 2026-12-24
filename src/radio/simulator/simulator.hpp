#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "radio/radio.hpp"

namespace specan {

// A bladeRF 2.0 micro surrounded by synthetic signals.
//
// It produces the same byte stream as the hardware, down to timestamps, gaps and the disturbance
// while the synthesizer settles.
class Simulator final : public Radio {
  public:
    Simulator();
    ~Simulator() override;

    [[nodiscard]] const RadioInfo& info() const override {
        return info_;
    }
    [[nodiscard]] const RadioLimits& limits() const override {
        return limits_;
    }
    void configure(const RxConfig& config, std::span<const std::uint64_t> tunings,
                   const Progress& progress) override;
    void set_gain(Gain gain) override;
    void tune(std::uint64_t hz) override;
    [[nodiscard]] bool schedule_tuning(std::size_t tuning, std::uint64_t timestamp) override;
    [[nodiscard]] std::uint64_t timestamp() override;
    Stream start() override;
    void stop() override;

  private:
    class Tuner;
    class Generator;

    // Samples generated since the stream started.
    [[nodiscard]] std::uint64_t position() const;
    // Mimics the FPGA, whose counter advances every other oversampled sample.
    [[nodiscard]] std::uint64_t samples_per_tick() const;

    RadioInfo info_{.model = "Simulated bladeRF", .serial = "0"};
    RadioLimits limits_;
    RxConfig config_;
    std::vector<std::uint64_t> tunings_;
    std::shared_ptr<Tuner> tuner_;
    std::optional<std::chrono::steady_clock::time_point> started_;
    std::shared_ptr<Channel<Block>> blocks_;
    std::jthread worker_;
};

} // namespace specan
