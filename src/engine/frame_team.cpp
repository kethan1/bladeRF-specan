#include "engine/frame_team.hpp"

#include <algorithm>

namespace specan {

FrameTeam::FrameTeam(TaskPool& pool, const SpectrumEstimator& estimator, bool density)
    : pool_(&pool) {
    Worker worker{estimator, Detector(estimator.size()), std::nullopt};
    if (density) {
        worker.density.emplace(estimator.size());
    }
    workers_.assign(pool.workers(), worker);
}

void FrameTeam::measure(const History::Run& run, std::uint64_t first, std::uint64_t hop,
                        std::uint64_t frames) {
    // Samples to transform below which waking other threads does not pay.
    constexpr std::uint64_t WORTH_SHARING = 1 << 16;
    // Small portions keep a thread that loses its processor from holding up the others for long.
    constexpr std::uint64_t PORTIONS_PER_WORKER = 8;

    const std::uint64_t size = workers_.front().estimator.size();
    const std::uint64_t portions = frames * size <= WORTH_SHARING
                                       ? 1
                                       : std::min(frames, PORTIONS_PER_WORKER * workers_.size());
    pool_->run(portions, [&](std::size_t worker, std::size_t portion) {
        const std::uint64_t end = (portion + 1) * frames / portions;
        for (std::uint64_t frame = portion * frames / portions; frame < end; ++frame) {
            workers_[worker].measure(run, first + frame * hop);
        }
    });
}

void FrameTeam::take(Detector& detector, Density* density) {
    detector.reset();
    if (density != nullptr) {
        density->clear();
    }
    for (Worker& worker : workers_) {
        if (worker.detector.frames() == 0) {
            continue;
        }
        detector.merge(worker.detector);
        worker.detector.reset();
        if (density != nullptr && worker.density) {
            worker.density->move_into(*density);
        }
    }
}

void FrameTeam::Worker::measure(const History::Run& run, std::uint64_t position) {
    run.load(estimator, position);
    const auto power = estimator.estimate();
    detector.add(power);
    if (density) {
        density->add(power);
    }
}

} // namespace specan
