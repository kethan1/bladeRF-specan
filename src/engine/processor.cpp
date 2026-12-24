#include "engine/processor.hpp"

#include <algorithm>
#include <utility>

#include "specan/core/dsp/kernels.hpp"

namespace specan {
namespace {

constexpr std::chrono::seconds STALL_TIMEOUT(1);

// Taking all that has arrived lets a processor that fell behind share more work between its
// threads. The limit keeps the display going even then.
constexpr int MAX_BLOCKS_AT_ONCE = 64;

} // namespace

void StatsBoard::add(const ProcessingStats& stats) {
    const std::lock_guard lock(mutex_);
    stats_.results += stats.results;
    stats_.received += stats.received;
    stats_.lost += stats.lost;
    stats_.peak = std::max(stats_.peak, stats.peak);
}

ProcessingStats StatsBoard::take() {
    const std::lock_guard lock(mutex_);
    return std::exchange(stats_, {});
}

Processor::Processor(const SweepPlan& plan, Analyzer& analyzer, const Stream& stream,
                     SampleClock clock, SpectrumConsumer& consumer, StatsBoard& board)
    : plan_(plan), analyzer_(analyzer), history_(stream.format, clock), blocks_(stream.blocks),
      consumer_(consumer), board_(board), scratch_(plan.fft_size) {}

void Processor::run(const Block& first) {
    history_.push(first);
    while (const auto block = blocks_->pop_for(STALL_TIMEOUT)) {
        history_.push(*block);
        for (int n = 1; n < MAX_BLOCKS_AT_ONCE; ++n) {
            const auto more = blocks_->try_pop();
            if (!more) {
                break;
            }
            history_.push(*more);
        }
        arrival_ = std::chrono::steady_clock::now();
        process();
        consumer_.flush(arrival_);
        board_.add(std::exchange(stats_, {}));
    }
}

void Processor::deliver(const SegmentPower& power, std::span<const BinSlice> slices) {
    for (const BinSlice& slice : slices) {
        const auto scaled = std::span(scratch_).first(slice.count);
        kernels::scale(power.power().subspan(slice.fft_bin, slice.count), power.scale(), scaled);
        consumer_.update(slice.first_bin, scaled);
    }
}

void Processor::end_sweep() {
    consumer_.end_sweep(arrival_);
}

void Processor::note_level(const SignalLevel& level) {
    const float peak =
        static_cast<float>(level.peak) / static_cast<float>(full_scale(plan_.rx.format));
    stats_.peak = std::max(stats_.peak, peak);
}

} // namespace specan
