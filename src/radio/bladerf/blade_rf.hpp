#pragma once

#include <libbladeRF.h>

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "radio/bladerf/rx_stream.hpp"
#include "radio/radio.hpp"

namespace specan {

// A bladeRF attached over USB.
class BladeRf final : public Radio {
  public:
    // Opens the board whose serial number starts with `serial`, or any board.
    explicit BladeRf(const std::string& serial = {});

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
    struct Tuning {
        std::uint64_t frequency;
        bladerf_quick_tune state;
    };

    void open();
    [[nodiscard]] bool needs_reopening(const RxConfig& config,
                                       std::span<const std::uint64_t> tunings) const;
    void apply(const RxConfig& config);
    bladerf_quick_tune save_quick_tune(std::uint64_t hz);
    [[nodiscard]] std::size_t message_bytes() const;

    bladerf_devinfo device_info_;
    std::shared_ptr<bladerf> device_;
    RadioInfo info_;
    RadioLimits limits_;
    std::optional<RxConfig> config_;
    // Synthesizer states the board has stored since it was opened.
    std::unordered_map<std::uint64_t, bladerf_quick_tune> tunes_;
    std::vector<Tuning> tunings_;
    std::unique_ptr<RxStream> stream_;
};

} // namespace specan
