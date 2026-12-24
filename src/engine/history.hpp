#pragma once

#include <algorithm>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <utility>

#include "radio/radio.hpp"
#include "radio/wire.hpp"
#include "specan/core/dsp/windowed_fft.hpp"

namespace specan {

struct SignalLevel {
    // The DC offset of the receiver, unless a signal is right at the center frequency.
    std::complex<float> mean;
    // The largest |I| or |Q|.
    int peak = 0;
};

// Recently received samples, addressed by their position in the signal.
//
// Positions count samples since the radio's timestamp zero, so samples the radio or host had to
// drop leave a gap instead of shifting what follows.
class History {
  public:
    // A stretch of samples without gaps.
    class Run {
      public:
        [[nodiscard]] std::uint64_t start() const {
            return start_;
        }
        [[nodiscard]] std::uint64_t end() const {
            return start_ + messages_.size() * samples_per_message_;
        }

        // Loads the segment beginning at `position`.
        void load(WindowedFft& fft, std::uint64_t position) const;

        // Measures the samples from `begin` to before `end`.
        [[nodiscard]] SignalLevel level(std::uint64_t begin, std::uint64_t end) const;

      private:
        friend class History;

        struct Message {
            Block block;
            std::size_t offset;
        };

        Run(const WireFormat& format, std::uint64_t start)
            : format_(format), samples_per_message_(format.samples_per_message()), start_(start) {}

        // Calls `visit` with the samples of each message and their distance from `begin`.
        template <typename Visitor>
        void visit(std::uint64_t begin, std::uint64_t end, const Visitor& visit) const;
        template <typename Sample, typename Visitor>
        void visit_as(std::uint64_t begin, std::uint64_t end, const Visitor& visit) const;

        WireFormat format_;
        std::uint64_t samples_per_message_;
        std::uint64_t start_;
        std::deque<Message> messages_;
    };

    History(const WireFormat& format, SampleClock clock) : format_(format), clock_(clock) {}

    void push(const Block& block);

    // Position after the newest sample.
    [[nodiscard]] std::uint64_t end() const {
        return runs_.empty() ? 0 : runs_.back().end();
    }

    // Oldest first.
    [[nodiscard]] const std::deque<Run>& runs() const {
        return runs_;
    }

    // The run containing everything from `begin` to before `end`, or null.
    [[nodiscard]] const Run* run_covering(std::uint64_t begin, std::uint64_t end) const;

    // Frees blocks that only hold samples before `position`.
    void discard_before(std::uint64_t position);

    // Samples that arrived, and samples that went missing, since the last call.
    [[nodiscard]] std::uint64_t take_received() {
        return std::exchange(received_, 0);
    }
    [[nodiscard]] std::uint64_t take_lost() {
        return std::exchange(lost_, 0);
    }

  private:
    WireFormat format_;
    SampleClock clock_;
    std::deque<Run> runs_;
    std::uint64_t received_ = 0;
    std::uint64_t lost_ = 0;
};

} // namespace specan
