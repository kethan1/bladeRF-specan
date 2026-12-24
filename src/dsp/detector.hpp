#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace specan {

// Reduces a series of power spectra in FFT order to their mean and peak.
class Detector {
  public:
    explicit Detector(std::size_t bins) : sum_(bins), peak_(bins) {}

    [[nodiscard]] std::uint32_t frames() const {
        return frames_;
    }

    void add(std::span<const float> power);
    void merge(const Detector& other);
    void reset();

    // Writes mean and peak ordered by frequency, with DC in the middle.
    void read(std::span<float> mean, std::span<float> peak) const;

  private:
    std::vector<float> sum_;
    std::vector<float> peak_;
    std::uint32_t frames_ = 0;
};

} // namespace specan
