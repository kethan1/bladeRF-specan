#include "engine/analyzer.hpp"

#include <algorithm>
#include <cassert>

namespace specan {
namespace {

// More than one per worker, so that a thread that loses its processor does not hold up the others
// for long.
constexpr std::size_t ESTIMATES_PER_WORKER = 4;

// Below this, waking other threads takes longer than doing their work.
constexpr std::uint64_t WORTH_SHARING_SAMPLES = 1 << 16;

} // namespace

Analyzer::Analyzer(const SweepPlan& plan, TaskPool& pool)
    : segment_step_(plan.segment_step()), pool_(pool),
      estimates_(ESTIMATES_PER_WORKER * pool.workers(),
                 {SegmentPower(plan.fft_size, plan.detector), {}}) {
    for (std::size_t worker = 0; worker < pool.workers(); ++worker) {
        ffts_.emplace_back(plan.fft_size, plan.window, full_scale(plan.rx.format),
                           FftPlanning::thorough);
    }
}

std::span<const Estimate> Analyzer::measure(std::span<const Stretch> stretches,
                                            std::optional<std::complex<float>> dc_offset) {
    assert(stretches.size() <= capacity());

    std::uint64_t samples = 0;
    for (const Stretch& stretch : stretches) {
        samples += stretch.segments * segment_step_;
    }
    if (samples < WORTH_SHARING_SAMPLES) {
        for (std::size_t n = 0; n < stretches.size(); ++n) {
            measure(stretches[n], dc_offset, ffts_.front(), estimates_[n]);
        }
    } else {
        pool_.run(stretches.size(), [&](std::size_t worker, std::size_t n) {
            measure(stretches[n], dc_offset, ffts_[worker], estimates_[n]);
        });
    }
    return std::span(estimates_).first(stretches.size());
}

void Analyzer::measure(const Stretch& stretch, std::optional<std::complex<float>> dc_offset,
                       WindowedFft& fft, Estimate& estimate) const {
    const std::uint64_t end = stretch.start + (stretch.segments - 1) * segment_step_ + fft.size();
    estimate.level = stretch.run->level(stretch.start, end);
    estimate.power.reset();
    for (std::uint64_t n = 0; n < stretch.segments; ++n) {
        stretch.run->load(fft, stretch.start + n * segment_step_);
        estimate.power.add(fft.transform(dc_offset.value_or(estimate.level.mean)));
    }
}

} // namespace specan
