#pragma once

#include <complex>
#include <cstdint>
#include <span>

#include "dsp/iq.hpp"

/// Inner loops, compiled for several processor generations and selected at
/// startup. All spans of one call have the same length.
namespace specan::kernels {

void apply_window(std::span<const Iq<std::int8_t>> samples, std::span<const float> window,
                  std::span<std::complex<float>> frame);
void apply_window(std::span<const Iq<std::int16_t>> samples, std::span<const float> window,
                  std::span<std::complex<float>> frame);

void squared_magnitude(std::span<const std::complex<float>> spectrum, std::span<float> power);

/// Adds `more` to `sum` and raises `peak` to `peaks` where that is higher.
void accumulate(std::span<const float> more, std::span<const float> peaks, std::span<float> sum,
                std::span<float> peak);

void find_density_levels(std::span<const float> power, std::span<std::uint8_t> levels);

/// Adds `from` to `to` and zeroes it.
void move_counts(std::span<std::uint16_t> from, std::span<std::uint32_t> to);

void to_decibels(std::span<float> power);

void average_power(std::span<const float> levels, float weight, std::span<float> average);

}  // namespace specan::kernels
