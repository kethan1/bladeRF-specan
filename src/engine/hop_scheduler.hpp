#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

#include "engine/plan.hpp"
#include "radio/channel.hpp"
#include "radio/radio.hpp"

namespace specan {

/// The stretch of signal in which the radio is settled on a hop.
struct Dwell {
    std::size_t hop;
    /// Position of the first settled sample.
    std::uint64_t start;
};

/// Keeps the radio's retune queue filled.
///
/// Retunes execute in the FPGA at exact sample positions, so the received signal
/// can be cut into hops without knowing anything about USB latency.
class HopScheduler {
public:
    HopScheduler(const SweepPlan& plan, SampleClock clock, Radio& radio, Channel<Dwell>& dwells);

    /// Queues one hop. Returns how long to wait before queueing another.
    std::chrono::microseconds advance();

private:
    using Clock = std::chrono::steady_clock;

    struct Anchor {
        Clock::time_point time;
        std::uint64_t position;
    };

    /// Current position of the radio, erring on the late side by the duration of a
    /// query.
    std::uint64_t position_now();
    std::uint64_t samples_in(std::chrono::duration<double> duration) const;

    SampleClock clock_;
    Radio& radio_;
    Channel<Dwell>& dwells_;
    double sample_rate_;
    std::size_t hops_;
    std::uint64_t settle_;
    std::uint64_t samples_per_hop_;

    std::size_t next_hop_ = 0;
    /// Earliest position the next retune may happen at.
    std::uint64_t free_from_ = 0;
    std::optional<Anchor> anchor_;
};

}  // namespace specan
