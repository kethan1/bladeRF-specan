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

    [[nodiscard]] const Capabilities& capabilities() const override {
        return capabilities_;
    }
    void configure(const RxConfig& config, std::span<const std::uint64_t> hops,
                   const Progress& progress) override;
    void set_gain(Gain gain) override;
    void tune(std::uint64_t hz) override;
    bool schedule_hop(std::size_t hop, std::uint64_t timestamp) override;
    std::uint64_t timestamp() override;
    Stream start() override;
    void stop() override;

  private:
    struct Hop {
        std::uint64_t frequency;
        bladerf_quick_tune tune;
    };

    void open();
    [[nodiscard]] bool needs_reopening(const RxConfig& config,
                                       std::span<const std::uint64_t> hops) const;
    void apply(const RxConfig& config);
    bladerf_quick_tune save_quick_tune(std::uint64_t hz);
    [[nodiscard]] std::size_t message_bytes() const;

    bladerf_devinfo info_;
    std::shared_ptr<bladerf> device_;
    Capabilities capabilities_;
    std::optional<RxConfig> config_;
    // Synthesizer states the board has stored since it was opened.
    std::unordered_map<std::uint64_t, bladerf_quick_tune> tunes_;
    std::vector<Hop> hops_;
    std::unique_ptr<RxStream> stream_;
};

} // namespace specan
