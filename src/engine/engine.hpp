#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <thread>

#include "engine/output.hpp"
#include "engine/settings.hpp"
#include "engine/task_pool.hpp"
#include "radio/radio.hpp"

namespace specan {

// Runs a radio in the background and turns its signal into spectra.
//
// Destroying the engine stops the radio.
class Engine {
  public:
    using Connect = std::function<std::unique_ptr<Radio>()>;

    // `connect` is called again whenever the radio is lost, and `notify` whenever there is
    // something new to show. Both run on other threads.
    Engine(Settings settings, Connect connect, Notify notify);
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Changes the measurement, disturbing it as little as possible.
    void apply(Settings settings);

    // The next spectrum in order, or null if there is none within `timeout`.
    std::shared_ptr<const Spectrum> next_spectrum(std::chrono::milliseconds timeout = {});

    [[nodiscard]] Status status() const {
        return board_.read();
    }

  private:
    enum class Flow { proceed, exit };
    enum class Change { none, settings, closed };

    void run();
    // Runs a radio until it fails or the engine is destroyed.
    void operate();
    // Applies changes for as long as they do not require restarting the stream.
    Flow observe(Radio& radio, const RealtimePlan& plan);
    Flow sweep(Radio& radio, const SweepPlan& plan);

    // Waits for new settings, skipping all but the latest.
    Change wait_for_change(std::chrono::microseconds timeout);
    void report(decltype(Status::state) state);

    Settings settings_;
    Connect connect_;
    Notify notify_;
    Channel<Settings> changes_;
    StatusBoard board_;
    Publisher publisher_;
    TaskPool pool_;
    std::jthread worker_;
};

} // namespace specan
