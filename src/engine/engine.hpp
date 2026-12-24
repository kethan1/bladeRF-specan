#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>

#include "engine/processor.hpp"
#include "engine/sweep_plan.hpp"
#include "engine/task_pool.hpp"
#include "radio/radio.hpp"
#include "specan/core/spectrum/spectrum_consumer.hpp"

namespace specan {

enum class EngineState {
    stopped,
    // Waiting for a radio that can be used. The message says what is missing.
    searching,
    // The message says how far it is.
    starting,
    running,
};

struct EngineStatus {
    EngineState state = EngineState::stopped;
    std::string message;
    std::optional<RadioInfo> radio;
};

// Runs a radio and feeds a consumer with its spectrum. No function waits for the hardware.
class Engine {
  public:
    using Connect = std::function<std::unique_ptr<Radio>()>;

    // `connect` is called again whenever the radio is lost. Both functions run on a thread of the
    // engine.
    Engine(Connect connect, SpectrumConsumer& consumer,
           std::function<void()> on_status_change = {});

    // Throws PlanError, and changes nothing, if the radio cannot do what is asked for.
    void configure(const SweepConfig& config);
    void set_gain(Gain gain);

    void start();
    void stop();

    // Calls the consumer's flush() although nothing may have been received.
    void refresh();

    // The plan is replaced if a radio turns up that differs from the one it was made for. That is a
    // change of status.
    [[nodiscard]] std::shared_ptr<const SweepPlan> plan() const;
    [[nodiscard]] EngineStatus status() const;
    // What happened since the last call.
    [[nodiscard]] ProcessingStats take_stats();

  private:
    struct Request {
        SweepConfig config;
        // What the plan was made for.
        RadioLimits radio;
        std::shared_ptr<const SweepPlan> plan;
        Gain gain = 30;
        bool running = false;
    };

    void submit(const std::function<void(Request&)>& change);

    // Everything below runs on the thread of the engine.
    void run(const std::stop_token& stop);
    [[nodiscard]] Request take_request();
    // Returns whether there is a new request.
    bool wait_for_request(const std::stop_token& stop, std::chrono::microseconds timeout);
    // The same, but passes on calls of refresh() in the meantime.
    void idle(const std::stop_token& stop, std::chrono::milliseconds timeout);
    void refresh_if_asked();
    void set_status(EngineState state, std::string message = {});

    void plan_for(const Radio& radio);
    // Returns once a request needs the radio to be started in another way.
    void measure(Radio& radio, const Request& request, const std::stop_token& stop);
    void prepare(Radio& radio, const Request& request);

    Connect connect_;
    SpectrumConsumer& consumer_;
    std::function<void()> on_status_change_;
    TaskPool pool_;
    StatsBoard stats_;

    mutable std::mutex mutex_;
    std::condition_variable_any wake_;
    Request request_;
    bool has_new_request_ = false;
    bool must_refresh_ = false;
    EngineStatus status_;

    std::jthread thread_;
};

} // namespace specan
