#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <variant>
#include <vector>

#include "engine/settings.hpp"
#include "radio/radio.hpp"

namespace specan {

// Observes the span without gaps, because it fits into the radio's bandwidth.
struct RealtimePlan {
    RxConfig rx;
    std::uint64_t center = 0;
    std::size_t fft_size = 0;
    // Bins inside the requested span, counted from the lowest frequency.
    std::size_t first_visible = 0;
    std::size_t visible_bins = 0;
};

// Covers the span by retuning the radio.
struct SweepPlan {
    struct Hop {
        std::uint64_t center = 0;
        // First bin to use, counted from the lowest frequency.
        std::size_t source = 0;
        // Where that bin goes in the sweep.
        std::size_t target = 0;
        std::size_t bins = 0;
    };

    RxConfig rx;
    std::size_t fft_size = 0;
    // Frequency of the first bin.
    double start = 0.0;
    std::size_t bins = 0;
    std::size_t hops_per_sweep = 0;
    // Hops of one or two consecutive sweeps. The second one tunes slightly lower to see what the
    // oscillator of the first one obscured.
    std::vector<Hop> hops;
    std::uint64_t settle_samples = 0;
    int dwell = 1;

    // Samples used from each hop.
    [[nodiscard]] std::uint64_t dwell_samples() const {
        return fft_size * static_cast<std::uint64_t>(dwell);
    }
    // Samples from one retune to the next.
    [[nodiscard]] std::uint64_t samples_per_hop() const {
        return settle_samples + dwell_samples();
    }
    [[nodiscard]] std::chrono::duration<double> duration() const;
};

// How to carry out a measurement with a given radio.
using Plan = std::variant<RealtimePlan, SweepPlan>;

// Fails with an explanation for the user.
std::expected<Plan, std::string> make_plan(const Settings& settings, const Capabilities& radio);

double bin_width(const RxConfig& rx, std::size_t fft_size);
double resolution_bandwidth(const Plan& plan, Window window);
const RxConfig& rx_config(const Plan& plan);
std::uint64_t settle_samples(const Settings& settings, const RxConfig& rx);

} // namespace specan
