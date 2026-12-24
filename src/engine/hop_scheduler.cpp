#include "engine/hop_scheduler.hpp"

#include <algorithm>

namespace specan {
namespace {

using std::chrono::microseconds;
using std::chrono::milliseconds;

/// How far ahead of the radio to plan after starting or falling behind.
constexpr milliseconds kLead(2);
/// Time the FPGA needs to act on a request.
constexpr microseconds kReaction(200);
/// How long to extrapolate the radio's position before asking again.
constexpr milliseconds kMaxAnchorAge(100);

}  // namespace

HopScheduler::HopScheduler(const SweepPlan& plan, SampleClock clock, Radio& radio,
                           Channel<Dwell>& dwells)
    : clock_(clock),
      radio_(radio),
      dwells_(dwells),
      sample_rate_(plan.rx.sample_rate),
      hops_(plan.hops.size()),
      settle_(plan.settle_samples),
      samples_per_hop_(plan.samples_per_hop()) {}

microseconds HopScheduler::advance() {
    const std::uint64_t earliest = position_now() + samples_in(kLead);
    const std::uint64_t ticks = clock_.ticks(std::max(free_from_, earliest));
    const std::uint64_t start = clock_.samples(ticks);

    if (!radio_.schedule_hop(next_hop_, ticks)) {
        const std::chrono::duration<double> hop(static_cast<double>(samples_per_hop_) /
                                                sample_rate_);
        return std::chrono::duration_cast<microseconds>(hop);
    }
    free_from_ = start + samples_per_hop_;

    // A request that arrived late took effect at an unknown position.
    if (position_now() + samples_in(kReaction) <= start) {
        dwells_.push({next_hop_, start + settle_});
        next_hop_ = (next_hop_ + 1) % hops_;
    }
    return microseconds(0);
}

std::uint64_t HopScheduler::position_now() {
    if (!anchor_ || Clock::now() - anchor_->time > kMaxAnchorAge) {
        const auto before = Clock::now();
        anchor_ = Anchor{before, clock_.samples(radio_.timestamp())};
    }
    return anchor_->position + samples_in(Clock::now() - anchor_->time);
}

std::uint64_t HopScheduler::samples_in(std::chrono::duration<double> duration) const {
    return static_cast<std::uint64_t>(duration.count() * sample_rate_);
}

}  // namespace specan
