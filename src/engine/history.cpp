#include "engine/history.hpp"

#include <algorithm>
#include <cassert>

#include "specan/core/dsp/kernels.hpp"

namespace specan {

void History::push(const Block& block) {
    const auto bytes = block.bytes();
    for (std::size_t offset = 0; offset + format_.message_bytes <= bytes.size();
         offset += format_.message_bytes) {
        const std::uint64_t start =
            clock_.samples(read_timestamp(bytes.subspan(offset, format_.message_bytes)));
        if (runs_.empty() || runs_.back().end() != start) {
            if (!runs_.empty() && start > runs_.back().end()) {
                lost_ += start - runs_.back().end();
            }
            runs_.push_back(Run(format_, start));
        }
        runs_.back().messages_.push_back({block, offset});
        received_ += format_.samples_per_message();
    }
}

const History::Run* History::run_covering(std::uint64_t begin, std::uint64_t end) const {
    const auto run = std::ranges::find_if(
        runs_, [&](const Run& r) { return r.start() <= begin && end <= r.end(); });
    return run == runs_.end() ? nullptr : &*run;
}

void History::discard_before(std::uint64_t position) {
    for (Run& run : runs_) {
        while (!run.messages_.empty() && run.start_ + run.samples_per_message_ <= position) {
            run.messages_.pop_front();
            run.start_ += run.samples_per_message_;
        }
    }
    // The last run stays, even when empty, to detect gaps after it.
    while (runs_.size() > 1 && runs_.front().messages_.empty()) {
        runs_.pop_front();
    }
}

void History::Run::load(WindowedFft& fft, std::uint64_t position) const {
    visit(position, position + fft.size(),
          [&fft](std::size_t offset, auto samples) { fft.load(offset, samples); });
}

SignalLevel History::Run::level(std::uint64_t begin, std::uint64_t end) const {
    SignalLevel level;
    visit(begin, end, [&level](std::size_t /*offset*/, auto samples) {
        level.mean += kernels::mean(samples) * static_cast<float>(samples.size());
        level.peak = std::max(level.peak, kernels::peak_magnitude(samples));
    });
    level.mean /= static_cast<float>(end - begin);
    return level;
}

template <typename Visitor>
void History::Run::visit(std::uint64_t begin, std::uint64_t end, const Visitor& visit) const {
    assert(start() <= begin && end <= this->end());
    switch (format_.sample) {
    case SampleFormat::sc16_q11:
        return visit_as<WideIqSample>(begin, end, visit);
    case SampleFormat::sc8_q7:
        return visit_as<IqSample>(begin, end, visit);
    }
}

template <typename Sample, typename Visitor>
void History::Run::visit_as(std::uint64_t begin, std::uint64_t end, const Visitor& visit) const {
    std::size_t index = (begin - start_) / samples_per_message_;
    std::size_t skipped = (begin - start_) % samples_per_message_;
    for (std::uint64_t position = begin; position < end; ++index) {
        const Message& message = messages_[index];
        const auto bytes = message.block.bytes().subspan(message.offset, format_.message_bytes);
        const auto samples = samples_of<Sample>(bytes).subspan(skipped);
        const auto piece = samples.first(std::min<std::uint64_t>(samples.size(), end - position));
        visit(position - begin, piece);
        position += piece.size();
        skipped = 0;
    }
}

} // namespace specan
