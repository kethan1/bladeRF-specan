#pragma once

#include "engine/engine.hpp"
#include "specan/ui/receiver.hpp"
#include "ui/radio_settings.hpp"

namespace specan::ui {

class GainPanel;
class SweepPanel;

class BladerfReceiver final : public Receiver {
    Q_OBJECT

  public:
    BladerfReceiver(Engine::Connect connect, const RadioSettings& settings,
                    SpectrumConsumer& consumer, QObject* parent = nullptr);

    // Changes nothing but the message in the panel if the radio cannot do what is asked for.
    void configure(const SweepConfig& config);

    [[nodiscard]] QString name() const override;
    [[nodiscard]] QWidget* make_sweep_panel() override;
    [[nodiscard]] QWidget* make_gain_panel() override;

    void set_running(bool running) override;
    void set_ranges(std::vector<FrequencyRange> ranges) override;
    void set_available(bool available) override;
    void refresh() override;

    [[nodiscard]] std::shared_ptr<const SpectrumLayout> layout() const override;
    [[nodiscard]] std::optional<double> sweep_seconds() const override;
    [[nodiscard]] bool rejects_spurs() const override;

    [[nodiscard]] ReceiverStatus status() const override;
    [[nodiscard]] ReceiverStatistics take_statistics() override;

    void save_settings(QSettings& store) const override;

  private:
    void set_gain(int gain_db, bool is_automatic);
    void follow_engine();

    RadioSettings settings_;
    SweepPanel* sweep_panel_ = nullptr;
    GainPanel* gain_panel_ = nullptr;
    std::shared_ptr<const SweepPlan> plan_;
    // Its thread announces changes to everything above.
    Engine engine_;
};

} // namespace specan::ui
