#include "ui/radio_settings.hpp"

#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>

using namespace specan;
using namespace specan::ui;

TEST_CASE("settings survive being saved", "[settings]") {
    RadioSettings settings;
    settings.sweep.ranges = {{88'000'000, 108'000'000}, {2'400'000'000, 2'500'000'000}};
    settings.sweep.bin_width_hz = 2'500;
    settings.sweep.dwell = std::chrono::milliseconds(4);
    settings.sweep.window = WindowType::flat_top;
    settings.sweep.detector = Detector::peak;
    settings.sweep.format = SampleFormat::sc8_q7;
    settings.sweep.reject_spurs = true;
    settings.gain_db = 12;
    settings.automatic_gain = true;

    const QTemporaryDir directory;
    QSettings store(directory.filePath("settings.ini"), QSettings::IniFormat);
    save_radio_settings(store, settings);
    CHECK(load_radio_settings(store) == settings);
}

TEST_CASE("missing and broken settings fall back to defaults", "[settings]") {
    const QTemporaryDir directory;
    QSettings store(directory.filePath("settings.ini"), QSettings::IniFormat);
    CHECK(load_radio_settings(store) == RadioSettings{});

    store.setValue("sweep/ranges", QStringList{"500:100"});
    store.setValue("sweep/window", 99);
    store.setValue("sweep/dwell_us", -5);
    store.setValue("gain/gain_db", 1000);
    CHECK(load_radio_settings(store) == RadioSettings{});
}
