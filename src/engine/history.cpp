#include "engine/history.hpp"

#include <algorithm>
#include <cassert>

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

void History::Run::load(SpectrumEstimator& estimator, std::uint64_t position) const {
    assert(start() <= position && position + estimator.size() <= end());
    switch (format_.sample) {
        case SampleFormat::kSc16Q11:
            return load_as<std::int16_t>(estimator, position);
        case SampleFormat::kSc8Q7:
            return load_as<std::int8_t>(estimator, position);
    }
}

template <typename T>
void History::Run::load_as(SpectrumEstimator& estimator, std::uint64_t position) const {
    std::size_t index = (position - start_) / samples_per_message_;
    std::size_t skipped = (position - start_) % samples_per_message_;
    for (std::size_t loaded = 0; loaded < estimator.size(); ++index) {
        const Message& message = messages_[index];
        const auto bytes = message.block.bytes().subspan(message.offset, format_.message_bytes);
        const auto samples = samples_of<T>(bytes).subspan(skipped);
        const std::size_t count = std::min(samples.size(), estimator.size() - loaded);
        estimator.load(loaded, samples.first(count));
        loaded += count;
        skipped = 0;
    }
}

}  // namespace specan
