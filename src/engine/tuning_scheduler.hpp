#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

#include "engine/precise_timers.hpp"
#include "engine/sweep_plan.hpp"
#include "radio/channel.hpp"
#include "radio/radio.hpp"

namespace specan {

// The stretch of signal in which the radio has settled on a tuning.
struct Dwell {
    std::size_t tuning;
    // Position of the first settled sample.
    std::uint64_t start;
};

// Keeps the radio's retune queue filled.
//
// Retunes execute in the FPGA at exact sample positions, so the received signal can be cut into
// tunings without knowing anything about USB latency.
class TuningScheduler {
  public:
    TuningScheduler(const SweepPlan& plan, SampleClock clock, Radio& radio, Channel<Dwell>& dwells);

    // Queues one tuning. Returns how long to wait before queueing another.
    [[nodiscard]] std::chrono::microseconds advance();

  private:
    using Clock = std::chrono::steady_clock;

    struct Anchor {
        Clock::time_point time;
        std::uint64_t position;
    };

    // Current position of the radio, erring on the late side by the duration of a query.
    [[nodiscard]] std::uint64_t position_now();
    [[nodiscard]] std::uint64_t samples_in(std::chrono::duration<double> duration) const;

    // The queue of the radio only lasts for a few milliseconds.
    PreciseTimers precise_timers_;
    const SweepPlan& plan_;
    SampleClock clock_;
    Radio& radio_;
    Channel<Dwell>& dwells_;

    std::size_t next_tuning_ = 0;
    // Earliest position the next retune may happen at.
    std::uint64_t free_from_ = 0;
    std::optional<Anchor> anchor_;
};

} // namespace specan
