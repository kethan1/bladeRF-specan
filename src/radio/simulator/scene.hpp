#pragma once

#include <complex>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

namespace specan {

// SplitMix64.
class Random {
  public:
    explicit Random(std::uint64_t seed) : state_(seed) {}

    std::uint64_t next();
    std::uint64_t below(std::uint64_t limit) {
        return next() % limit;
    }
    // Complex Gaussian with unit power.
    std::complex<float> normal();

  private:
    float uniform();

    std::uint64_t state_;
};

// Synthesizes the signals found around a set of well-known frequencies.
class Scene {
  public:
    struct Emitter;
    struct View;

    explicit Scene(std::uint32_t sample_rate);
    ~Scene();

    // Signal received at a position while tuned to `center`. An unsettled receiver only sees a
    // strong disturbance.
    std::span<const std::complex<float>> render(std::uint64_t center, int gain, bool settled,
                                                std::uint64_t position, std::size_t size);

  private:
    const View& view(std::uint64_t center);

    double sample_rate_;
    Random random_{1};
    std::vector<std::complex<float>> noise_;
    std::vector<std::complex<float>> signal_;
    std::unordered_map<std::uint64_t, std::unique_ptr<const View>> views_;
};

} // namespace specan
