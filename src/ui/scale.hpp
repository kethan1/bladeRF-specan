#pragma once

#include <optional>
#include <span>
#include <vector>

namespace specan {

// Range of levels on display, in dBFS.
struct Levels {
    float top = -20.0F;
    float range = 100.0F;

    [[nodiscard]] float bottom() const {
        return top - range;
    }

    // Frames the noise floor and the strongest signal, on multiples of ten. Fails while levels are
    // missing, since those may be the strongest ones.
    static std::optional<Levels> fitting(std::span<const float> levels);
};

// Maps a quantity onto a stretch of the screen.
class Scale {
  public:
    struct Ticks {
        double step;
        std::vector<double> values;
    };

    Scale(double from, double to, float begin, float end)
        : from_(from), to_(to), begin_(begin), end_(end) {}

    [[nodiscard]] float position(double value) const {
        return begin_ + static_cast<float>((value - from_) / (to_ - from_)) * (end_ - begin_);
    }
    [[nodiscard]] double value(float position) const {
        return from_ + static_cast<double>(position - begin_) * per_pixel();
    }
    // Change in value from one pixel to the next.
    [[nodiscard]] double per_pixel() const {
        return (to_ - from_) / static_cast<double>(end_ - begin_);
    }

    // Round values that are at least `spacing` pixels apart.
    [[nodiscard]] Ticks ticks(float spacing) const;

  private:
    double from_;
    double to_;
    float begin_;
    float end_;
};

} // namespace specan
