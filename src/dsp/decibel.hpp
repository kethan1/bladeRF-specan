#pragma once

#include <algorithm>
#include <bit>
#include <cstdint>
#include <numbers>
#include <span>

namespace specan {

inline constexpr float kDecibelsPerOctave =
    10.0F * std::numbers::ln2_v<float> / std::numbers::ln10_v<float>;

/// Converts power to decibels, accurate to 0.001 dB and free of branches so that
/// loops vectorise. Zero maps to roughly -382 dB rather than infinity.
constexpr float decibels(float power) {
    constexpr int kMantissaBits = 23;
    constexpr auto kReduction = std::bit_cast<std::int32_t>(std::numbers::sqrt2_v<float> / 2.0F);

    const auto bits = std::bit_cast<std::int32_t>(power);
    const std::int32_t exponent = (bits - kReduction) >> kMantissaBits;
    const auto mantissa = std::bit_cast<float>(bits - exponent * (1 << kMantissaBits));

    const float s = (mantissa - 1.0F) / (mantissa + 1.0F);
    const float s2 = s * s;
    const float ln =
        2.0F * s * (1.0F + s2 * (1.0F / 3.0F + s2 * (1.0F / 5.0F + s2 * (1.0F / 7.0F))));
    return static_cast<float>(exponent) * kDecibelsPerOctave +
           ln * (10.0F / std::numbers::ln10_v<float>);
}

/// Inverse of `decibels` with a relative error below 0.0001.
constexpr float power_ratio(float db) {
    // Shifting into the positive range makes truncation round down.
    constexpr int kBias = 127;
    const float exponent = std::clamp(db / kDecibelsPerOctave + kBias, 1.0F, 254.0F);
    const auto whole = static_cast<std::int32_t>(exponent);
    const float x = (exponent - static_cast<float>(whole)) * std::numbers::ln2_v<float>;
    const float mantissa =
        1.0F +
        x * (1.0F + x * (1.0F / 2.0F + x * (1.0F / 6.0F + x * (1.0F / 24.0F +
                                                               x * (1.0F / 120.0F + x / 720.0F)))));
    return mantissa * std::bit_cast<float>(whole << 23);
}

void to_decibels(std::span<float> power);

/// Moves `average`, in linear power, towards `levels`, in decibels. NaN levels
/// are skipped and NaN averages replaced.
void average_power(std::span<const float> levels, float weight, std::span<float> average);

/// Replaces the bins around `center` with a line between their neighbours,
/// hiding the receiver's own DC offset.
void bridge(std::span<float> power, std::size_t center, std::size_t half_width);

}  // namespace specan
