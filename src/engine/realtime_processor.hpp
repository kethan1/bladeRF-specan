#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <variant>

#include "engine/frame_team.hpp"
#include "engine/history.hpp"
#include "engine/output.hpp"
#include "engine/plan.hpp"
#include "engine/settings.hpp"

namespace specan {

// Turns every received sample into spectra.
class RealtimeProcessor {
  public:
    struct Config {
        Config(const RealtimePlan& new_plan, const Settings& new_settings);
        // Shares what the configurations have in common.
        Config(const RealtimePlan& new_plan, const Settings& new_settings, const Config& previous);

        RealtimePlan plan;
        Settings settings;
        std::shared_ptr<const SpectrumEstimator> estimator;
    };

    // The radio is being retuned from this position on.
    struct Hold {
        std::uint64_t position;
    };
    // Samples from this position on are valid under a new configuration.
    struct Resume {
        std::uint64_t position;
        Config config;
    };
    using Events = Channel<std::variant<Hold, Resume>>;

    RealtimeProcessor(Config config, const Stream& stream, SampleClock clock, TaskPool& pool,
                      Publisher& publisher, StatusBoard& board);

    // Runs until the stream ends or stalls, beginning with a received block.
    void run(const Block& first, Events& events);

  private:
    void handle(const Hold& hold);
    void handle(Resume& resume);
    void process();
    void process(const History::Run& run, std::uint64_t batch);
    void publish();

    // Frames needed to cover a duration, at least one.
    [[nodiscard]] std::uint64_t frames_in(std::chrono::duration<double> duration) const;
    [[nodiscard]] std::uint64_t hop() const;

    Config config_;
    std::shared_ptr<Channel<Block>> blocks_;
    TaskPool& pool_;
    FrameTeam team_;
    History history_;
    // Position of the next frame.
    std::uint64_t cursor_ = 0;
    std::optional<std::uint64_t> held_from_;
    // Frames that went into the current spectrum so far.
    std::uint64_t frames_ = 0;
    Publisher& publisher_;
    Meter meter_;
};

} // namespace specan
