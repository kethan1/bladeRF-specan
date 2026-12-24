#include "engine/realtime_processor.hpp"

#include <algorithm>
#include <limits>
#include <utility>

#include "dsp/decibel.hpp"

namespace specan {
namespace {

constexpr std::chrono::seconds kStallTimeout(1);

std::shared_ptr<const SpectrumEstimator> make_estimator(const RealtimePlan& plan,
                                                        const Settings& settings) {
    return std::make_shared<const SpectrumEstimator>(plan.fft_size, settings.window,
                                                     full_scale(plan.rx.format));
}

FrameTeam make_team(TaskPool& pool, const RealtimeProcessor::Config& config) {
    return {pool, *config.estimator, config.settings.density};
}

/// Reduces a spectrum to its visible part and converts it to decibels.
void finish(std::vector<float>& power, const RealtimeProcessor::Config& config) {
    const RealtimePlan& plan = config.plan;
    if (config.settings.hide_dc) {
        bridge(power, plan.fft_size / 2, main_lobe_half_width(config.settings.window));
    }
    const auto visible = power.begin() + static_cast<std::ptrdiff_t>(plan.first_visible);
    std::copy_n(visible, plan.visible_bins, power.begin());
    power.resize(plan.visible_bins);
    to_decibels(power);
}

}  // namespace

RealtimeProcessor::Config::Config(const RealtimePlan& new_plan, const Settings& new_settings)
    : plan(new_plan), settings(new_settings), estimator(make_estimator(plan, settings)) {}

RealtimeProcessor::Config::Config(const RealtimePlan& new_plan, const Settings& new_settings,
                                  const Config& previous)
    : plan(new_plan), settings(new_settings) {
    const bool same = plan.rx.format == previous.plan.rx.format &&
                      plan.fft_size == previous.plan.fft_size &&
                      settings.window == previous.settings.window;
    estimator = same ? previous.estimator : make_estimator(plan, settings);
}

RealtimeProcessor::RealtimeProcessor(Config config, const Stream& stream, SampleClock clock,
                                     TaskPool& pool, Publisher& publisher, StatusBoard& board)
    : config_(std::move(config)),
      blocks_(stream.blocks),
      pool_(pool),
      team_(make_team(pool, config_)),
      history_(stream.format, clock),
      publisher_(publisher),
      meter_(board) {}

void RealtimeProcessor::run(const Block& first, Events& events) {
    history_.push(first);
    while (const auto block = blocks_->pop_for(kStallTimeout)) {
        const auto started = std::chrono::steady_clock::now();
        const std::uint64_t end = history_.end();
        history_.push(*block);
        meter_.count_signal(history_.end() - end, history_.take_lost());

        // Retuning is announced before it happens, so looking for events after
        // receiving samples never misses one that affects them.
        while (auto event = events.try_pop()) {
            std::visit([this](auto& e) { handle(e); }, *event);
        }
        process();
        meter_.count_work(started);
    }
}

void RealtimeProcessor::handle(const Hold& hold) {
    held_from_ = hold.position;
    process();
    publish();
}

void RealtimeProcessor::handle(Resume& resume) {
    publish();
    held_from_.reset();
    cursor_ = std::max(cursor_, resume.position);
    if (config_.estimator != resume.config.estimator ||
        config_.settings.density != resume.config.settings.density) {
        team_ = make_team(pool_, resume.config);
    }
    config_ = std::move(resume.config);
}

void RealtimeProcessor::process() {
    // Signal time worth waking other threads for.
    constexpr std::chrono::milliseconds kBatch(2);

    const std::uint64_t newest = history_.end();
    for (const History::Run& run : history_.runs()) {
        // Only the newest run can still grow into a full batch.
        const bool growing = run.end() == newest && !held_from_;
        process(run, growing ? frames_in(kBatch) : 1);
    }
    history_.discard_before(held_from_ ? newest : cursor_);
}

void RealtimeProcessor::process(const History::Run& run, std::uint64_t batch) {
    const std::uint64_t size = config_.plan.fft_size;
    const std::uint64_t frames_per_spectrum = frames_in(config_.settings.interval);
    const std::uint64_t end = std::min(run.end(), held_from_.value_or(run.end()));

    for (;;) {
        const std::uint64_t first = std::max(cursor_, run.start());
        if (first + size > end) {
            return;
        }
        const std::uint64_t available = (end - first - size) / hop() + 1;
        const std::uint64_t wanted = frames_per_spectrum - frames_;
        if (available < std::min(wanted, batch)) {
            return;
        }
        const std::uint64_t frames = std::min(available, wanted);
        team_.measure(run, first, hop(), frames);
        cursor_ = first + frames * hop();
        frames_ += frames;
        if (frames_ == frames_per_spectrum) {
            publish();
        }
    }
}

void RealtimeProcessor::publish() {
    if (frames_ == 0) {
        return;
    }
    const RealtimePlan& plan = config_.plan;
    const double width = bin_width(plan.rx, plan.fft_size);
    const double lowest =
        static_cast<double>(plan.center) - static_cast<double>(plan.fft_size / 2) * width;

    publisher_.publish([&](Spectrum& spectrum) {
        const std::size_t columns = Density::columns_for(plan.fft_size);
        if (!config_.settings.density) {
            spectrum.density.reset();
        } else if (!spectrum.density || spectrum.density->density.columns() != columns) {
            spectrum.density.emplace(Density(plan.fft_size));
        }
        Detector detector(plan.fft_size);
        team_.take(detector, spectrum.density ? &spectrum.density->density : nullptr);

        spectrum.start = lowest + static_cast<double>(plan.first_visible) * width;
        spectrum.bin_width = width;
        spectrum.complete = true;
        spectrum.mean.resize(plan.fft_size);
        spectrum.peak.resize(plan.fft_size);
        detector.read(spectrum.mean, spectrum.peak);
        finish(spectrum.mean, config_);
        finish(spectrum.peak, config_);

        if (spectrum.density) {
            spectrum.density->start = lowest - width / 2.0;
            spectrum.density->width = plan.rx.sample_rate;
            spectrum.density->samples_per_column =
                detector.frames() * static_cast<std::uint32_t>(plan.fft_size / columns);
        }
    });
    meter_.count_spectrum();
    frames_ = 0;
}

std::uint64_t RealtimeProcessor::frames_in(std::chrono::duration<double> duration) const {
    const double samples = duration.count() * config_.plan.rx.sample_rate;
    return static_cast<std::uint64_t>(std::max(samples / static_cast<double>(hop()), 1.0));
}

std::uint64_t RealtimeProcessor::hop() const {
    const auto unshared = static_cast<std::size_t>(100 - percent(config_.settings.overlap));
    return config_.plan.fft_size * unshared / 100;
}

}  // namespace specan
