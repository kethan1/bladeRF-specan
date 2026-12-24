#include "engine/sweep_processor.hpp"

#include <algorithm>

namespace specan {

SweepProcessor::SweepProcessor(const SweepPlan& plan, Analyzer& analyzer, const Stream& stream,
                               SampleClock clock, SpectrumConsumer& consumer, StatsBoard& board,
                               Channel<Dwell>& dwells)
    : Processor(plan, analyzer, stream, clock, consumer, board), dwells_(dwells) {}

void SweepProcessor::process() {
    // Dwells are announced before they begin, so samples that are not part of one by now never
    // will be.
    while (const auto dwell = dwells_.try_pop()) {
        pending_.push_back(*dwell);
    }

    const std::uint64_t received = history_.end();
    const auto is_complete = [&](const Dwell& dwell) {
        return dwell.start + plan_.dwell_samples <= received;
    };
    for (;;) {
        const auto incomplete = std::ranges::find_if_not(pending_, is_complete);
        const auto complete = static_cast<std::size_t>(incomplete - pending_.begin());
        if (complete == 0) {
            break;
        }
        measure(std::min(complete, analyzer_.capacity()));
    }
    history_.discard_before(pending_.empty() ? received
                                             : std::min(pending_.front().start, received));
}

void SweepProcessor::measure(std::size_t count) {
    const std::uint64_t segments =
        (plan_.dwell_samples - plan_.fft_size) / plan_.segment_step() + 1;

    stretches_.clear();
    measured_tunings_.clear();
    for (std::size_t n = 0; n < count; ++n) {
        const auto [tuning, start] = pending_.front();
        pending_.pop_front();
        if (const auto* run = history_.run_covering(start, start + plan_.dwell_samples)) {
            stretches_.push_back({run, start, segments});
            measured_tunings_.push_back(tuning);
        }
    }
    stats_.received += count;
    stats_.lost += count - stretches_.size();

    const auto estimates = analyzer_.measure(stretches_);
    for (std::size_t n = 0; n < estimates.size(); ++n) {
        add(measured_tunings_[n], estimates[n]);
    }
}

void SweepProcessor::add(std::size_t index, const Estimate& estimate) {
    follow(index);
    note_level(estimate.level);

    const Tuning& tuning = plan_.tunings[index];
    deliver(estimate.power, tuning.slices);
    if (!has_swept_) {
        deliver(estimate.power, tuning.obscured);
    }
    ++stats_.results;

    last_tuning_ = index;
    if (tuning.completes_sweep) {
        end_sweep();
        last_tuning_.reset();
        has_swept_ = true;
    }
}

void SweepProcessor::follow(std::size_t tuning) {
    const std::size_t per_sweep = plan_.tunings_per_sweep();
    if (last_tuning_ &&
        (tuning <= *last_tuning_ || tuning / per_sweep != *last_tuning_ / per_sweep)) {
        end_sweep();
        has_swept_ = true;
    }
}

} // namespace specan
