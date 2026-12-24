#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "dsp/detector.hpp"
#include "dsp/spectrum_estimator.hpp"
#include "engine/history.hpp"
#include "engine/hop_scheduler.hpp"
#include "engine/output.hpp"
#include "engine/plan.hpp"
#include "engine/task_pool.hpp"

namespace specan {

/// Assembles the measurements of individual hops into sweeps.
class SweepProcessor {
public:
    SweepProcessor(const SweepPlan& plan, const Settings& settings,
                   const SpectrumEstimator& estimator, const Stream& stream, SampleClock clock,
                   TaskPool& pool, Publisher& publisher, StatusBoard& board);

    /// Runs until the stream ends or stalls, beginning with a received block.
    void run(const Block& first, Channel<Dwell>& dwells);

private:
    void process();
    void measure(std::span<const Dwell> dwells);
    /// Adds the measurement of a hop to the sweep.
    void insert(const SweepPlan::Hop& hop, const Detector& detector);
    void insert(const SweepPlan::Hop& hop, std::span<float> power, std::span<float> sweep) const;
    void publish(bool complete);

    const SweepPlan& plan_;
    /// Bins to either side of the oscillator that it obscures, if hidden.
    std::optional<std::size_t> obscured_;
    std::shared_ptr<Channel<Block>> blocks_;
    History history_;
    TaskPool& pool_;
    /// One per worker.
    std::vector<SpectrumEstimator> estimators_;
    /// One per dwell that is measured at the same time.
    std::vector<Detector> detectors_;
    std::vector<float> hop_mean_;
    std::vector<float> hop_peak_;

    std::deque<Dwell> pending_;
    /// The sweep in progress, holding on to older results until they are updated.
    std::vector<float> mean_;
    std::vector<float> peak_;
    /// Hop measured last, unless it completed the sweep.
    std::optional<std::size_t> last_hop_;

    Publisher& publisher_;
    std::chrono::steady_clock::time_point published_ = std::chrono::steady_clock::now();
    Meter meter_;
};

}  // namespace specan
