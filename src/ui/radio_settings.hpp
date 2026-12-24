#pragma once

#include <QSettings>

#include "engine/sweep_config.hpp"
#include "radio/radio.hpp"

namespace specan::ui {

struct RadioSettings {
    SweepConfig sweep;
    // Kept while the gain is automatic.
    int gain_db = 30;
    bool automatic_gain = false;

    [[nodiscard]] Gain gain() const {
        return automatic_gain ? std::nullopt : Gain(gain_db);
    }

    friend bool operator==(const RadioSettings&, const RadioSettings&) = default;
};

// Values that are missing or that no longer make sense fall back to their defaults.
[[nodiscard]] RadioSettings load_radio_settings(const QSettings& store);
void save_radio_settings(QSettings& store, const RadioSettings& settings);

} // namespace specan::ui
