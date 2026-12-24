#pragma once

#include <complex>
#include <cstdint>
#include <optional>
#include <vector>

#include "engine/processor.hpp"
#include "specan/core/dsp/segment_power.hpp"

namespace specan {

// Turns every sample of a single tuning into spectra.
class RealtimeProcessor final : public Processor {
  public:
    RealtimeProcessor(const SweepPlan& plan, Analyzer& analyzer, const Stream& stream,
                      SampleClock clock, SpectrumConsumer& consumer, StatsBoard& board);

  private:
    void process() override;
    void process(const History::Run& run);
    // Divides what a run has to offer among the threads.
    void collect(const History::Run& run);
    void add(const Estimate& estimate);

    std::uint64_t segments_per_result_;
    std::uint64_t segments_per_stretch_;
    // How much each stretch changes the DC offset.
    float offset_weight_;
    std::optional<std::complex<float>> dc_offset_;

    // Position of the next segment.
    std::uint64_t cursor_ = 0;
    std::vector<Stretch> stretches_;
    SegmentPower result_;
};

} // namespace specan
