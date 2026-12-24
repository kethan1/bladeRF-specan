#include "ui/gain_panel.hpp"

#include <QCheckBox>

#include "specan/ui/panels/gain_slider.hpp"

namespace specan::ui {

GainPanel::GainPanel(int gain_db, bool is_automatic, QWidget* parent)
    : Section(tr("Gain"), parent), gain_db_(gain_db) {
    auto* automatic = new QCheckBox(tr("Automatic"));
    automatic->setToolTip(tr("Lets the radio follow the strength of the signal. Levels are only "
                             "comparable while the gain stays the same."));
    automatic->setChecked(is_automatic);
    set_header_widget(automatic);

    const RadioLimits limits;
    auto* slider = make_gain_slider(
        {.lowest_db = limits.min_gain, .highest_db = limits.max_gain, .step_db = 1}, gain_db_,
        [this] { emit gain_changed(gain_db_, false); });
    slider->setEnabled(!is_automatic);
    add_row(tr("Receiver"), slider);

    connect(automatic, &QCheckBox::toggled, this, [this, slider](bool checked) {
        slider->setEnabled(!checked);
        emit gain_changed(gain_db_, checked);
    });
}

} // namespace specan::ui
