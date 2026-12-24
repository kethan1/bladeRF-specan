#include "engine/realtime_processor.hpp"

#include <algorithm>

namespace specan {
namespace {

// Enough signal that handing it to another thread costs little in comparison.
constexpr double STRETCH_SECONDS = 250e-6;

// Slow enough that a signal at the center frequency does not pass for an offset.
constexpr double OFFSET_SECONDS = 50e-3;

} // namespace

RealtimeProcessor::RealtimeProcessor(const SweepPlan& plan, Analyzer& analyzer,
                                     const Stream& stream, SampleClock clock,
                                     SpectrumConsumer& consumer, StatsBoard& board)
    : Processor(plan, analyzer, stream, clock, consumer, board),
      segments_per_result_(std::max<std::uint64_t>(plan.dwell_samples / plan.segment_step(), 1)),
      segments_per_stretch_(std::clamp<std::uint64_t>(
          static_cast<std::uint64_t>(STRETCH_SECONDS * plan.rx.sample_rate) / plan.segment_step(),
          1, segments_per_result_)),
      offset_weight_(static_cast<float>(
          std::min(static_cast<double>(segments_per_stretch_ * plan.segment_step()) /
                       (OFFSET_SECONDS * plan.rx.sample_rate),
                   1.0))),
      result_(plan.fft_size, plan.detector) {}

void RealtimeProcessor::process() {
    stats_.received += history_.take_received();
    stats_.lost += history_.take_lost();
    for (const History::Run& run : history_.runs()) {
        process(run);
    }
    history_.discard_before(cursor_);
}

void RealtimeProcessor::process(const History::Run& run) {
    for (collect(run); !stretches_.empty(); collect(run)) {
        for (const Estimate& estimate : analyzer_.measure(stretches_, dc_offset_)) {
            add(estimate);
        }
    }
}

void RealtimeProcessor::collect(const History::Run& run) {
    stretches_.clear();
    cursor_ = std::max(cursor_, run.start());
    std::uint64_t in_result = result_.segments();
    while (stretches_.size() < analyzer_.capacity()) {
        const std::uint64_t segments =
            std::min(segments_per_stretch_, segments_per_result_ - in_result);
        const std::uint64_t end = cursor_ + (segments - 1) * plan_.segment_step() + plan_.fft_size;
        if (end > run.end()) {
            return;
        }
        stretches_.push_back({&run, cursor_, segments});
        cursor_ += segments * plan_.segment_step();
        in_result = (in_result + segments) % segments_per_result_;
    }
}

void RealtimeProcessor::add(const Estimate& estimate) {
    note_level(estimate.level);
    const std::complex<float> offset = dc_offset_.value_or(estimate.level.mean);
    dc_offset_ = offset + offset_weight_ * (estimate.level.mean - offset);

    result_.merge(estimate.power);
    if (result_.segments() == segments_per_result_) {
        deliver(result_, plan_.tunings.front().slices);
        end_sweep();
        result_.reset();
        ++stats_.results;
    }
}

} // namespace specan
