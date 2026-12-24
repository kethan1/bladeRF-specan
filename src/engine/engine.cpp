#include "engine/engine.hpp"

#include <algorithm>
#include <atomic>
#include <exception>
#include <utility>

#include "engine/hop_scheduler.hpp"
#include "engine/realtime_processor.hpp"
#include "engine/sweep_processor.hpp"

namespace specan {
namespace {

using std::chrono::milliseconds;
using std::chrono::seconds;

/// Time between attempts to reach a radio that is missing or failed.
constexpr seconds kRetryInterval(1);
constexpr seconds kFirstBlockTimeout(2);
constexpr milliseconds kHealthCheckInterval(200);

/// Leaves two cores to the receive and display threads.
std::size_t processing_threads() {
    const std::size_t cores = std::thread::hardware_concurrency();
    return std::clamp<std::size_t>(cores, 3, 10) - 2;
}

/// A started radio that is stopped again no matter how the measurement ends.
class RunningRadio {
public:
    explicit RunningRadio(Radio& radio) : radio_(radio), stream_(radio.start()) {
        const auto block = stream_.blocks->pop_for(kFirstBlockTimeout);
        const auto clock =
            block ? SampleClock::calibrate(stream_.format, block->bytes()) : std::nullopt;
        if (!clock) {
            radio_.stop();
            throw_stalled();
        }
        first_ = *block;
        clock_ = clock;
    }

    ~RunningRadio() {
        try {
            stop();
        } catch (const RadioError&) {
            // Already unwinding because of an earlier error.
        }
    }

    RunningRadio(const RunningRadio&) = delete;
    RunningRadio& operator=(const RunningRadio&) = delete;

    void stop() {
        if (std::exchange(running_, false)) {
            radio_.stop();
        }
    }

    /// Reports why no more samples arrive.
    [[noreturn]] void fail() {
        stop();
        throw_stalled();
    }

    const Stream& stream() const { return stream_; }
    const Block& first_block() const { return first_; }
    SampleClock clock() const { return *clock_; }

private:
    [[noreturn]] static void throw_stalled() {
        throw RadioError("the radio stopped delivering samples");
    }

    Radio& radio_;
    Stream stream_;
    Block first_;
    std::optional<SampleClock> clock_;
    bool running_ = true;
};

/// Runs a processor on its own thread and tells when it is done.
class ProcessorThread {
public:
    template <typename Run>
    void start(Run run) {
        thread_ = std::jthread([this, run = std::move(run)] {
            run();
            finished_ = true;
        });
    }

    bool finished() const { return finished_; }

private:
    std::atomic<bool> finished_ = false;
    std::jthread thread_;
};

}  // namespace

Engine::Engine(Settings settings, Connect connect, Notify notify)
    : settings_(std::move(settings)),
      connect_(std::move(connect)),
      notify_(std::move(notify)),
      publisher_(notify_),
      pool_(processing_threads()),
      worker_([this] { run(); }) {}

Engine::~Engine() {
    changes_.close();
}

void Engine::apply(Settings settings) {
    changes_.push(std::move(settings));
}

std::shared_ptr<const Spectrum> Engine::next_spectrum(milliseconds timeout) {
    return publisher_.spectra().pop_for(timeout).value_or(nullptr);
}

void Engine::run() {
    do {
        report(Status::Connecting{});
        try {
            operate();
            return;
        } catch (const std::exception& error) {
            report(Status::Failed{error.what()});
        }
    } while (wait_for_change(kRetryInterval) != Change::kClosed);
}

void Engine::operate() {
    const auto radio = connect_();
    board_.update([&](Status& status) { status.radio = radio->capabilities(); });

    auto flow = Flow::kContinue;
    while (flow == Flow::kContinue) {
        const auto plan = make_plan(settings_, radio->capabilities());
        board_.update([&](Status& status) {
            status.plan = plan ? std::optional(*plan) : std::nullopt;
            status.performance.reset();
        });
        if (!plan) {
            report(Status::Failed{plan.error()});
            auto change = Change::kNone;
            while (change == Change::kNone) {
                change = wait_for_change(kRetryInterval);
            }
            flow = change == Change::kClosed ? Flow::kExit : Flow::kContinue;
        } else if (const auto* realtime = std::get_if<RealtimePlan>(&*plan)) {
            flow = observe(*radio, *realtime);
        } else {
            flow = sweep(*radio, std::get<SweepPlan>(*plan));
        }
    }
}

Engine::Flow Engine::observe(Radio& radio, const RealtimePlan& plan) {
    // Preparing the analysis takes a while, so it has to happen first.
    RealtimeProcessor::Config config(plan, settings_);
    radio.configure(plan.rx, {}, [](std::size_t) {});
    radio.tune(plan.center);
    radio.set_gain(settings_.gain);

    // Declared in this order so that the radio stops before its processor is
    // waited for.
    RealtimeProcessor::Events events;
    std::optional<RealtimeProcessor> processor;
    ProcessorThread thread;
    RunningRadio running(radio);
    const SampleClock clock = running.clock();

    processor.emplace(config, running.stream(), clock, pool_, publisher_, board_);
    thread.start([&, first = running.first_block()] { processor->run(first, events); });
    report(Status::Running{});

    for (;;) {
        switch (wait_for_change(kHealthCheckInterval)) {
            case Change::kClosed:
                running.stop();
                return Flow::kExit;
            case Change::kNone:
                if (thread.finished()) {
                    running.fail();
                }
                continue;
            case Change::kSettings:
                break;
        }

        const auto updated = make_plan(settings_, radio.capabilities());
        const auto* next = updated ? std::get_if<RealtimePlan>(&*updated) : nullptr;
        if (next == nullptr || next->rx != plan.rx) {
            running.stop();
            return Flow::kContinue;
        }
        const std::uint64_t center = config.plan.center;
        const bool gain_changed = settings_.gain != config.settings.gain;
        config = {*next, settings_, config};
        if (gain_changed) {
            radio.set_gain(settings_.gain);
        }
        std::uint64_t resume = 0;
        if (next->center != center) {
            events.push(RealtimeProcessor::Hold{clock.samples(radio.timestamp())});
            radio.tune(next->center);
            resume = clock.samples(radio.timestamp()) + settle_samples(settings_, next->rx);
        }
        events.push(RealtimeProcessor::Resume{resume, config});
        board_.update([&](Status& status) { status.plan = *next; });
    }
}

Engine::Flow Engine::sweep(Radio& radio, const SweepPlan& plan) {
    const SpectrumEstimator estimator(plan.fft_size, settings_.window, full_scale(plan.rx.format));
    std::vector<std::uint64_t> hops;
    hops.reserve(plan.hops.size());
    std::ranges::transform(plan.hops, std::back_inserter(hops), &SweepPlan::Hop::center);

    report(Status::Preparing{0, hops.size()});
    radio.configure(plan.rx, hops,
                    [&](std::size_t done) { report(Status::Preparing{done, hops.size()}); });
    radio.set_gain(settings_.gain);

    Channel<Dwell> dwells;
    std::optional<SweepProcessor> processor;
    ProcessorThread thread;
    RunningRadio running(radio);

    processor.emplace(plan, settings_, estimator, running.stream(), running.clock(), pool_,
                      publisher_, board_);
    thread.start([&, first = running.first_block()] { processor->run(first, dwells); });
    report(Status::Running{});

    HopScheduler scheduler(plan, running.clock(), radio, dwells);
    for (;;) {
        const auto wait = scheduler.advance();
        if (thread.finished()) {
            running.fail();
        }
        const Settings applied = settings_;
        switch (wait_for_change(wait)) {
            case Change::kNone:
                break;
            case Change::kClosed:
                running.stop();
                return Flow::kExit;
            case Change::kSettings:
                if (!settings_.differs_only_in_gain_from(applied)) {
                    running.stop();
                    return Flow::kContinue;
                }
                radio.set_gain(settings_.gain);
        }
    }
}

Engine::Change Engine::wait_for_change(std::chrono::microseconds timeout) {
    auto settings = changes_.pop_for(timeout);
    if (!settings) {
        return changes_.is_closed() ? Change::kClosed : Change::kNone;
    }
    while (auto newer = changes_.try_pop()) {
        settings = std::move(newer);
    }
    settings_ = std::move(*settings);
    return Change::kSettings;
}

void Engine::report(decltype(Status::state) state) {
    board_.update([&](Status& status) { status.state = std::move(state); });
    notify_();
}

}  // namespace specan
