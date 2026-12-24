#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <span>
#include <vector>

#include "engine/analyzer.hpp"
#include "engine/history.hpp"
#include "engine/sweep_plan.hpp"
#include "radio/radio.hpp"
#include "specan/core/spectrum/spectrum_consumer.hpp"

namespace specan {

struct ProcessingStats {
    // Finished results, one per tuning, or per dwell in real time.
    std::uint64_t results = 0;
    // Samples in real time, tunings in a sweep.
    std::uint64_t received = 0;
    std::uint64_t lost = 0;
    // The largest |I| or |Q| relative to full scale.
    float peak = 0.0F;
};

// Statistics that one thread collects and another one takes.
class StatsBoard {
  public:
    void add(const ProcessingStats& stats);
    // Everything since the last call.
    [[nodiscard]] ProcessingStats take();

  private:
    std::mutex mutex_;
    ProcessingStats stats_;
};

// Turns the blocks of a stream into spectrum updates.
class Processor {
  public:
    Processor(const SweepPlan& plan, Analyzer& analyzer, const Stream& stream, SampleClock clock,
              SpectrumConsumer& consumer, StatsBoard& board);
    virtual ~Processor() = default;

    Processor(const Processor&) = delete;
    Processor& operator=(const Processor&) = delete;

    // Runs until the stream ends or stalls, beginning with a block that was already received.
    void run(const Block& first);

  protected:
    using TimePoint = SpectrumConsumer::TimePoint;

    // Processes what has been added to the history, and discards what is no longer needed.
    virtual void process() = 0;

    void deliver(const SegmentPower& power, std::span<const BinSlice> slices);
    void end_sweep();
    void note_level(const SignalLevel& level);

    const SweepPlan& plan_;
    Analyzer& analyzer_;
    History history_;
    // Since the last block. The peak and what was lost are filled in by the implementations.
    ProcessingStats stats_;

  private:
    std::shared_ptr<Channel<Block>> blocks_;
    SpectrumConsumer& consumer_;
    StatsBoard& board_;
    std::vector<float> scratch_;
    TimePoint arrival_;
};

} // namespace specan
