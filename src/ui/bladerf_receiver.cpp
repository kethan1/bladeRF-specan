#include "ui/bladerf_receiver.hpp"

#include <QMetaObject>
#include <algorithm>
#include <cmath>
#include <utility>

#include "ui/gain_panel.hpp"
#include "ui/sweep_panel.hpp"

namespace specan::ui {
namespace {

// Samples this large do not leave room for anything stronger.
constexpr float CONVERTER_LIMIT = 0.99F;

} // namespace

BladerfReceiver::BladerfReceiver(Engine::Connect connect, const RadioSettings& settings,
                                 SpectrumConsumer& consumer, QObject* parent)
    : Receiver(parent), settings_(settings), engine_(std::move(connect), consumer, [this] {
          QMetaObject::invokeMethod(this, &BladerfReceiver::follow_engine, Qt::QueuedConnection);
      }) {
    engine_.set_gain(settings_.gain());
    configure(settings_.sweep);
}

void BladerfReceiver::configure(const SweepConfig& config) {
    QString problem;
    try {
        engine_.configure(config);
        settings_.sweep = config;
        plan_ = engine_.plan();
        emit sweep_changed();
    } catch (const PlanError& error) {
        problem = QString::fromStdString(error.what());
    }
    if (sweep_panel_ != nullptr) {
        sweep_panel_->show_error(problem);
    }
}

void BladerfReceiver::set_gain(int gain_db, bool is_automatic) {
    settings_.gain_db = gain_db;
    settings_.automatic_gain = is_automatic;
    engine_.set_gain(settings_.gain());
    emit gain_changed();
}

void BladerfReceiver::follow_engine() {
    if (const auto plan = engine_.plan(); plan != plan_) {
        plan_ = plan;
        emit sweep_changed();
    }
    emit status_changed();
}

QString BladerfReceiver::name() const {
    return "bladeRF";
}

QWidget* BladerfReceiver::make_sweep_panel() {
    sweep_panel_ = new SweepPanel(settings_.sweep);
    connect(sweep_panel_, &SweepPanel::config_changed, this, &BladerfReceiver::configure);
    return sweep_panel_;
}

QWidget* BladerfReceiver::make_gain_panel() {
    gain_panel_ = new GainPanel(settings_.gain_db, settings_.automatic_gain);
    connect(gain_panel_, &GainPanel::gain_changed, this, &BladerfReceiver::set_gain);
    return gain_panel_;
}

void BladerfReceiver::set_running(bool running) {
    running ? engine_.start() : engine_.stop();
}

void BladerfReceiver::set_ranges(std::vector<FrequencyRange> ranges) {
    sweep_panel_->set_ranges(std::move(ranges));
}

void BladerfReceiver::set_available(bool available) {
    sweep_panel_->set_radio_available(available);
    gain_panel_->setEnabled(available);
}

void BladerfReceiver::refresh() {
    engine_.refresh();
}

std::shared_ptr<const SpectrumLayout> BladerfReceiver::layout() const {
    return plan_;
}

std::optional<double> BladerfReceiver::sweep_seconds() const {
    return plan_->is_realtime() ? std::nullopt : std::optional(plan_->sweep_seconds());
}

bool BladerfReceiver::rejects_spurs() const {
    return settings_.sweep.reject_spurs;
}

ReceiverStatus BladerfReceiver::status() const {
    using State = ReceiverStatus::State;
    const EngineStatus status = engine_.status();
    const QString message = QString::fromStdString(status.message);
    const QString radio = status.radio ? tr("%1, serial number %2")
                                             .arg(QString::fromStdString(status.radio->model),
                                                  QString::fromStdString(status.radio->serial))
                                       : QString();
    switch (status.state) {
    case EngineState::stopped:
        break;
    case EngineState::searching:
        return {State::searching, message};
    case EngineState::starting:
        return {State::starting, message.isEmpty() ? radio : radio + ", " + message};
    case EngineState::running:
        return {State::running, radio};
    }
    return {State::stopped, radio};
}

ReceiverStatistics BladerfReceiver::take_statistics() {
    const ProcessingStats stats = engine_.take_stats();
    ReceiverStatistics statistics{
        .sweeps =
            static_cast<double>(stats.results) / static_cast<double>(plan_->tunings_per_sweep()),
        .headroom_db = std::nullopt,
        .is_overloaded = stats.peak >= CONVERTER_LIMIT,
        .loss = {},
    };
    if (stats.peak > 0.0F) {
        statistics.headroom_db = std::max(-20.0 * std::log10(stats.peak), 0.0);
    }
    if (stats.lost > 0) {
        // Lost tunings are among those that were received, lost samples are not.
        const std::uint64_t total =
            plan_->is_realtime() ? stats.received + stats.lost : stats.received;
        const double share = static_cast<double>(stats.lost) / static_cast<double>(total);
        statistics.loss = tr("%1 % of the signal lost").arg(100.0 * share, 0, 'g', 2);
    }
    return statistics;
}

void BladerfReceiver::save_settings(QSettings& store) const {
    save_radio_settings(store, settings_);
}

} // namespace specan::ui
