#include "ui/sweep_panel.hpp"

#include <QCheckBox>

#include "radio/radio.hpp"
#include "specan/ui/panels/choice.hpp"

namespace specan::ui {
namespace {

using std::chrono::microseconds;

Choices<microseconds> dwell_choices() {
    Choices<microseconds> choices{{QObject::tr("Shortest"), microseconds(0)}};
    for (const int us : {250, 500, 1'000, 2'000, 4'000, 8'000, 16'000, 32'000}) {
        choices.emplace_back(QObject::tr("%1 ms").arg(us / 1e3), microseconds(us));
    }
    return choices;
}

} // namespace

SweepPanel::SweepPanel(const SweepConfig& config, QWidget* parent)
    : RangePanel(config.ranges, RadioLimits{}.frequency, parent), config_(config) {
    const auto notify = [this] { emit config_changed(config_); };

    auto* bin_width = make_bin_width_choice(config_.bin_width_hz, notify);
    bin_width->setToolTip(tr("Bins get narrower than this if that costs no time."));
    auto* dwell = make_choice(dwell_choices(), config_.dwell, notify);
    auto* window = make_window_choice(config_.window, notify);
    auto* detector = make_detector_choice(config_.detector, notify);
    auto* format = make_choice<SampleFormat>({{tr("12 bits"), SampleFormat::sc16_q11},
                                              {tr("8 bits, twice as fast"), SampleFormat::sc8_q7}},
                                             config_.format, notify);
    format->setToolTip(tr("With 8 bits, a bladeRF 2.0 micro receives up to 98 MHz at once instead "
                          "of 55 MHz, but weak signals next to strong ones get lost."));
    add_row(tr("Bin width"), bin_width);
    add_row(tr("Dwell"), dwell);
    add_row(tr("Window"), window);
    add_row(tr("Detector"), detector);
    add_row(tr("Samples"), format);

    auto* reject_spurs = new QCheckBox(tr("Reject spurs"));
    reject_spurs->setToolTip(
        tr("Removes carriers that the bladeRF produces by itself. Real transmissions that are both "
           "very short and very narrow can disappear too. In real time and in recordings, only "
           "the harmonics of the clock are removed."));
    reject_spurs->setChecked(config_.reject_spurs);
    connect(reject_spurs, &QCheckBox::toggled, this, [this, notify](bool checked) {
        config_.reject_spurs = checked;
        notify();
    });
    add_row(reject_spurs);
    add_error_row();

    require_radio({bin_width, dwell, window, detector, format});
    connect(this, &RangePanel::ranges_changed, this, [this, notify] {
        config_.ranges = ranges();
        notify();
    });
}

} // namespace specan::ui
