#include "engine/sweep_processor.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

#include "dsp/decibel.hpp"

namespace specan {
namespace {

constexpr std::chrono::seconds kStallTimeout(1);
/// Longest time to keep the results of a slow sweep from the user.
constexpr std::chrono::milliseconds kMaxDelay(100);
constexpr float kNotMeasured = std::numeric_limits<float>::quiet_NaN();

}  // namespace

SweepProcessor::SweepProcessor(const SweepPlan& plan, const Settings& settings,
                               const Stream& stream, SampleClock clock, TaskPool& pool,
                               Publisher& publisher, StatusBoard& board)
    : plan_(plan),
      obscured_(settings.hide_dc ? std::optional(main_lobe_half_width(settings.window))
                                 : std::nullopt),
      blocks_(stream.blocks),
      history_(stream.format, clock),
      pool_(pool),
      estimators_(pool.workers(),
                  SpectrumEstimator(plan.fft_size, settings.window, full_scale(plan.rx.format))),
      detectors_(pool.workers(), Detector(plan.fft_size)),
      hop_mean_(plan.fft_size),
      hop_peak_(plan.fft_size),
      mean_(plan.bins, kNotMeasured),
      peak_(plan.bins, kNotMeasured),
      publisher_(publisher),
      meter_(board) {}

void SweepProcessor::run(const Block& first, Channel<Dwell>& dwells) {
    history_.push(first);
    while (const auto block = blocks_->pop_for(kStallTimeout)) {
        const auto started = std::chrono::steady_clock::now();
        history_.push(*block);

        // Dwells are announced before they begin, so samples not covered by one at
        // this point never will be.
        while (const auto dwell = dwells.try_pop()) {
            pending_.push_back(*dwell);
        }
        process();
        meter_.count_work(started);
    }
}

void SweepProcessor::process() {
    const std::uint64_t received = history_.end();
    std::vector<Dwell> ready;
    while (!pending_.empty() && pending_.front().start + plan_.dwell_samples() <= received) {
        ready.push_back(pending_.front());
        pending_.pop_front();
        if (ready.size() == detectors_.size()) {
            measure(ready);
            ready.clear();
        }
    }
    if (!ready.empty()) {
        measure(ready);
    }
    history_.discard_before(pending_.empty() ? received
                                             : std::min(pending_.front().start, received));
}

void SweepProcessor::measure(std::span<const Dwell> dwells) {
    pool_.run(dwells.size(), [&](std::size_t worker, std::size_t index) {
        SpectrumEstimator& estimator = estimators_[worker];
        Detector& detector = detectors_[index];
        detector.reset();

        const std::uint64_t begin = dwells[index].start;
        const std::uint64_t end = begin + plan_.dwell_samples();
        if (const auto* run = history_.run_covering(begin, end)) {
            for (std::uint64_t frame = begin; frame < end; frame += plan_.fft_size) {
                run->load(estimator, frame);
                detector.add(estimator.estimate());
            }
        }
    });

    for (std::size_t index = 0; index < dwells.size(); ++index) {
        const std::size_t hop = dwells[index].hop;
        const auto sweep_of = [this](std::size_t h) { return h / plan_.hops_per_sweep; };
        if (last_hop_ && (hop <= *last_hop_ || sweep_of(hop) != sweep_of(*last_hop_))) {
            // The final hop of the previous sweep went missing.
            publish(true);
        }

        const bool measured = detectors_[index].frames() > 0;
        meter_.count_signal(1, measured ? 0 : 1);
        if (measured) {
            insert(plan_.hops[hop], detectors_[index]);
        }

        last_hop_ = hop;
        if ((hop + 1) % plan_.hops_per_sweep == 0) {
            publish(true);
        } else if (std::chrono::steady_clock::now() - published_ > kMaxDelay) {
            publish(false);
        }
    }
}

void SweepProcessor::insert(const SweepPlan::Hop& hop, const Detector& detector) {
    detector.read(hop_mean_, hop_peak_);
    insert(hop, hop_mean_, mean_);
    insert(hop, hop_peak_, peak_);
}

void SweepProcessor::insert(const SweepPlan::Hop& hop, std::span<float> power,
                            std::span<float> sweep) const {
    const std::size_t oscillator = plan_.fft_size / 2;
    if (obscured_) {
        bridge(power, oscillator, *obscured_);
    }
    to_decibels(power);

    for (std::size_t bin = 0; bin < hop.bins; ++bin) {
        const std::size_t source = hop.source + bin;
        const std::size_t distance =
            source > oscillator ? source - oscillator : oscillator - source;
        // Obscured bins keep what a hop of the previous sweep measured there.
        float& level = sweep[hop.target + bin];
        if (std::isnan(level) || !obscured_ || distance > *obscured_) {
            level = power[source];
        }
    }
}

void SweepProcessor::publish(bool complete) {
    publisher_.publish([&](Spectrum& spectrum) {
        spectrum.start = plan_.start;
        spectrum.bin_width = bin_width(plan_.rx, plan_.fft_size);
        spectrum.complete = complete;
        spectrum.density.reset();
        spectrum.mean = mean_;
        spectrum.peak = peak_;
    });
    published_ = std::chrono::steady_clock::now();
    if (complete) {
        last_hop_.reset();
        meter_.count_spectrum();
    }
}

}  // namespace specan
