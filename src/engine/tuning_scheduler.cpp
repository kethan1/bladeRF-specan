#include "engine/tuning_scheduler.hpp"

#include <algorithm>

namespace specan {
namespace {

using std::chrono::microseconds;
using std::chrono::milliseconds;

// How far ahead of the radio to plan after starting or falling behind.
constexpr milliseconds LEAD(2);
// Time the FPGA needs to act on a request.
constexpr microseconds REACTION(200);
// How long to extrapolate the radio's position before asking again.
constexpr milliseconds MAX_ANCHOR_AGE(100);

} // namespace

TuningScheduler::TuningScheduler(const SweepPlan& plan, SampleClock clock, Radio& radio,
                                 Channel<Dwell>& dwells)
    : plan_(plan), clock_(clock), radio_(radio), dwells_(dwells) {}

microseconds TuningScheduler::advance() {
    const std::uint64_t earliest = position_now() + samples_in(LEAD);
    const std::uint64_t ticks = clock_.ticks(std::max(free_from_, earliest));
    const std::uint64_t start = clock_.samples(ticks);

    if (!radio_.schedule_tuning(next_tuning_, ticks)) {
        const std::chrono::duration<double> time_per_tuning(
            static_cast<double>(plan_.samples_per_tuning()) / plan_.rx.sample_rate);
        return std::chrono::duration_cast<microseconds>(time_per_tuning);
    }
    free_from_ = start + plan_.samples_per_tuning();

    // A request that arrived late took effect at an unknown position.
    if (position_now() + samples_in(REACTION) <= start) {
        dwells_.push({next_tuning_, start + plan_.settle_samples});
        next_tuning_ = (next_tuning_ + 1) % plan_.tunings.size();
    }
    return microseconds(0);
}

std::uint64_t TuningScheduler::position_now() {
    if (!anchor_ || Clock::now() - anchor_->time > MAX_ANCHOR_AGE) {
        const auto before = Clock::now();
        anchor_ = Anchor{before, clock_.samples(radio_.timestamp())};
    }
    return anchor_->position + samples_in(Clock::now() - anchor_->time);
}

std::uint64_t TuningScheduler::samples_in(std::chrono::duration<double> duration) const {
    return static_cast<std::uint64_t>(duration.count() * plan_.rx.sample_rate);
}

} // namespace specan
