#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "dsp/density.hpp"
#include "dsp/detector.hpp"
#include "dsp/spectrum_estimator.hpp"
#include "engine/history.hpp"
#include "engine/task_pool.hpp"

namespace specan {

// Shares the frames of a spectrum between the threads of a pool.
class FrameTeam {
  public:
    FrameTeam(TaskPool& pool, const SpectrumEstimator& estimator, bool density);

    // Measures `frames` consecutive frames, `hop` samples apart.
    void measure(const History::Run& run, std::uint64_t first, std::uint64_t hop,
                 std::uint64_t frames);

    // Combines and resets everything measured since the last call.
    void take(Detector& detector, Density* density);

  private:
    struct Worker {
        SpectrumEstimator estimator;
        Detector detector;
        std::optional<DensityCounter> density;

        void measure(const History::Run& run, std::uint64_t position);
    };

    TaskPool* pool_;
    std::vector<Worker> workers_;
};

} // namespace specan
