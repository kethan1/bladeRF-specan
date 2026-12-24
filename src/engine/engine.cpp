#include "engine/engine.hpp"

#include <algorithm>
#include <atomic>
#include <exception>
#include <format>
#include <utility>

#include "engine/realtime_processor.hpp"
#include "engine/sweep_processor.hpp"
#include "engine/tuning_scheduler.hpp"

namespace specan {
namespace {

using std::chrono::milliseconds;
using std::chrono::seconds;

// Time between attempts to reach a radio that is missing or failed.
constexpr seconds RETRY_INTERVAL(1);
constexpr seconds FIRST_BLOCK_TIMEOUT(2);
constexpr milliseconds HEALTH_CHECK_INTERVAL(200);
constexpr std::chrono::hours FOREVER(1);

// Leaves two cores to the receive and display threads.
std::size_t processing_threads() {
    const std::size_t cores = std::thread::hardware_concurrency();
    return std::clamp<std::size_t>(cores, 3, 10) - 2;
}

// A started radio that is stopped again no matter how the measurement ends.
class RunningRadio {
  public:
    explicit RunningRadio(Radio& radio) : radio_(radio), stream_(radio.start()) {
        const auto block = stream_.blocks->pop_for(FIRST_BLOCK_TIMEOUT);
        const auto clock =
            block ? SampleClock::calibrate(stream_.format, block->bytes()) : std::nullopt;
        if (!clock) {
            fail();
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

    // Reports why no more samples arrive.
    [[noreturn]] void fail() {
        stop();
        throw RadioError("The bladeRF stopped delivering samples.");
    }

    [[nodiscard]] const Stream& stream() const {
        return stream_;
    }
    [[nodiscard]] const Block& first_block() const {
        return first_;
    }
    [[nodiscard]] SampleClock clock() const {
        return *clock_;
    }

  private:
    Radio& radio_;
    Stream stream_;
    Block first_;
    std::optional<SampleClock> clock_;
    bool running_ = true;
};

// Runs a processor on its own thread and tells when it is done.
class ProcessorThread {
  public:
    void start(Processor& processor, const Block& first) {
        thread_ = std::jthread([this, &processor, first] {
            try {
                processor.run(first);
            } catch (...) {
                error_ = std::current_exception();
            }
            is_finished_ = true;
        });
    }

    [[nodiscard]] bool is_finished() const {
        return is_finished_;
    }
    // Only once the processor has finished.
    void rethrow_error() const {
        if (error_) {
            std::rethrow_exception(error_);
        }
    }

  private:
    std::exception_ptr error_;
    std::atomic<bool> is_finished_ = false;
    std::jthread thread_;
};

Gain supported(Gain gain, const RadioLimits& radio) {
    return gain ? Gain(std::clamp(*gain, radio.min_gain, radio.max_gain)) : gain;
}

} // namespace

Engine::Engine(Connect connect, SpectrumConsumer& consumer, std::function<void()> on_status_change)
    : connect_(std::move(connect)), consumer_(consumer),
      on_status_change_(std::move(on_status_change)), pool_(processing_threads()) {
    configure({});
    thread_ = std::jthread([this](const std::stop_token& stop) { run(stop); });
}

void Engine::submit(const std::function<void(Request&)>& change) {
    {
        const std::lock_guard lock(mutex_);
        change(request_);
        has_new_request_ = true;
    }
    wake_.notify_one();
}

void Engine::configure(const SweepConfig& config) {
    submit([&config](Request& request) {
        request.plan = std::make_shared<const SweepPlan>(make_sweep_plan(config, request.radio));
        request.config = config;
    });
}

void Engine::set_gain(Gain gain) {
    submit([gain](Request& request) { request.gain = gain; });
}

void Engine::start() {
    submit([](Request& request) { request.running = true; });
}

void Engine::stop() {
    submit([](Request& request) { request.running = false; });
}

void Engine::refresh() {
    {
        const std::lock_guard lock(mutex_);
        must_refresh_ = true;
    }
    wake_.notify_one();
}

std::shared_ptr<const SweepPlan> Engine::plan() const {
    const std::lock_guard lock(mutex_);
    return request_.plan;
}

EngineStatus Engine::status() const {
    const std::lock_guard lock(mutex_);
    return status_;
}

ProcessingStats Engine::take_stats() {
    return stats_.take();
}

void Engine::run(const std::stop_token& stop) {
    std::unique_ptr<Radio> radio;
    while (!stop.stop_requested()) {
        const Request request = take_request();
        if (!request.running) {
            set_status(EngineState::stopped);
            idle(stop, FOREVER);
            continue;
        }
        try {
            if (radio == nullptr) {
                if (status().state != EngineState::searching) {
                    set_status(EngineState::searching, "Looking for a bladeRF.");
                }
                radio = connect_();
            }
            if (request.radio != radio->limits()) {
                plan_for(*radio);
                continue;
            }
            measure(*radio, request, stop);
        } catch (const PlanError& error) {
            set_status(EngineState::searching, error.what());
            idle(stop, FOREVER);
        } catch (const std::exception& error) {
            radio.reset();
            set_status(EngineState::searching, error.what());
            idle(stop, RETRY_INTERVAL);
        }
    }
}

Engine::Request Engine::take_request() {
    const std::lock_guard lock(mutex_);
    has_new_request_ = false;
    return request_;
}

bool Engine::wait_for_request(const std::stop_token& stop, std::chrono::microseconds timeout) {
    std::unique_lock lock(mutex_);
    return wake_.wait_for(lock, stop, timeout, [this] { return has_new_request_; });
}

void Engine::idle(const std::stop_token& stop, milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;) {
        refresh_if_asked();
        std::unique_lock lock(mutex_);
        const bool woken = wake_.wait_until(lock, stop, deadline,
                                            [this] { return has_new_request_ || must_refresh_; });
        if (!woken || has_new_request_) {
            return;
        }
    }
}

void Engine::refresh_if_asked() {
    bool must_refresh = false;
    {
        const std::lock_guard lock(mutex_);
        must_refresh = std::exchange(must_refresh_, false);
    }
    if (must_refresh) {
        consumer_.flush(std::chrono::steady_clock::now());
    }
}

void Engine::set_status(EngineState state, std::string message) {
    {
        const std::lock_guard lock(mutex_);
        status_.state = state;
        status_.message = std::move(message);
    }
    if (on_status_change_) {
        on_status_change_();
    }
}

// The settings stay as they are if the radio does not support them, but it will not be started.
void Engine::plan_for(const Radio& radio) {
    submit([&radio](Request& request) {
        auto plan =
            std::make_shared<const SweepPlan>(make_sweep_plan(request.config, radio.limits()));
        request.plan = std::move(plan);
        request.radio = radio.limits();
    });
}

void Engine::measure(Radio& radio, const Request& request, const std::stop_token& stop) {
    {
        const std::lock_guard lock(mutex_);
        status_.radio = radio.info();
    }
    set_status(EngineState::starting);

    // Takes a while, so it has to happen before the stream starts.
    Analyzer analyzer(*request.plan, pool_);
    prepare(radio, request);
    consumer_.begin(request.plan);

    // Declared in this order so that the radio stops before its processor is waited for.
    Channel<Dwell> dwells;
    std::unique_ptr<Processor> processor;
    std::optional<TuningScheduler> scheduler;
    ProcessorThread thread;
    RunningRadio running(radio);

    const SweepPlan& plan = *request.plan;
    if (plan.is_realtime()) {
        processor = std::make_unique<RealtimeProcessor>(plan, analyzer, running.stream(),
                                                        running.clock(), consumer_, stats_);
    } else {
        processor = std::make_unique<SweepProcessor>(plan, analyzer, running.stream(),
                                                     running.clock(), consumer_, stats_, dwells);
        scheduler.emplace(plan, running.clock(), radio, dwells);
    }
    thread.start(*processor, running.first_block());
    set_status(EngineState::running);

    Gain gain = request.gain;
    while (!stop.stop_requested()) {
        const auto pause = scheduler ? scheduler->advance() : HEALTH_CHECK_INTERVAL;
        if (thread.is_finished()) {
            thread.rethrow_error();
            running.fail();
        }
        if (!wait_for_request(stop, pause)) {
            continue;
        }
        const Request latest = take_request();
        if (!latest.running || latest.plan != request.plan) {
            break;
        }
        if (latest.gain != gain) {
            gain = latest.gain;
            radio.set_gain(supported(gain, radio.limits()));
        }
    }
    running.stop();
}

void Engine::prepare(Radio& radio, const Request& request) {
    const SweepPlan& plan = *request.plan;
    std::vector<std::uint64_t> frequencies;
    if (!plan.is_realtime()) {
        std::ranges::transform(plan.tunings, std::back_inserter(frequencies), &Tuning::center_hz);
    }
    radio.configure(plan.rx, frequencies, [&](std::size_t done) {
        set_status(EngineState::starting,
                   std::format("{} of {} frequencies", done, frequencies.size()));
        refresh_if_asked();
    });
    if (plan.is_realtime()) {
        radio.tune(plan.tunings.front().center_hz);
    }
    radio.set_gain(supported(request.gain, radio.limits()));
}

} // namespace specan
