#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

#include "engine/processor.hpp"
#include "engine/tuning_scheduler.hpp"

namespace specan {

// Puts the spectra of individual tunings together to sweeps.
class SweepProcessor final : public Processor {
  public:
    SweepProcessor(const SweepPlan& plan, Analyzer& analyzer, const Stream& stream,
                   SampleClock clock, SpectrumConsumer& consumer, StatsBoard& board,
                   Channel<Dwell>& dwells);

  private:
    void process() override;
    // Measures the first dwells that are waiting.
    void measure(std::size_t count);
    // Ends the sweep if its last tunings went missing.
    void follow(std::size_t tuning);
    void add(std::size_t tuning, const Estimate& estimate);

    Channel<Dwell>& dwells_;
    std::deque<Dwell> pending_;
    std::vector<Stretch> stretches_;
    std::vector<std::size_t> measured_tunings_;
    // What was measured last, unless it completed a sweep.
    std::optional<std::size_t> last_tuning_;
    bool has_swept_ = false;
};

} // namespace specan
