#include "ui/radio_settings.hpp"

#include "engine/sweep_plan.hpp"
#include "specan/ui/settings_store.hpp"

namespace specan::ui {
namespace {

constexpr double LONGEST_DWELL_US = 1e6;

SweepConfig read_sweep(const QSettings& store) {
    const SweepConfig defaults;

    SweepConfig config;
    config.ranges = read_ranges(store, "sweep/ranges");
    config.bin_width_hz = read_number(store, "sweep/bin_width_hz", defaults.bin_width_hz, 1.0, 1e7);
    config.dwell = std::chrono::microseconds(static_cast<std::int64_t>(
        read_number(store, "sweep/dwell_us", static_cast<double>(defaults.dwell.count()), 0.0,
                    LONGEST_DWELL_US)));
    config.window = read_enum(store, "sweep/window", defaults.window, WindowType::flat_top);
    config.detector = read_enum(store, "sweep/detector", defaults.detector, Detector::peak);
    config.format = read_enum(store, "sweep/format", defaults.format, SampleFormat::sc8_q7);
    config.reject_spurs = store.value("sweep/reject_spurs", defaults.reject_spurs).toBool();

    try {
        static_cast<void>(make_sweep_plan(config, RadioLimits{}));
        return config;
    } catch (const PlanError&) {
        return defaults;
    }
}

} // namespace

RadioSettings load_radio_settings(const QSettings& store) {
    const RadioSettings defaults;
    const RadioLimits limits;
    return {
        .sweep = read_sweep(store),
        .gain_db = static_cast<int>(
            read_number(store, "gain/gain_db", defaults.gain_db, limits.min_gain, limits.max_gain)),
        .automatic_gain = store.value("gain/automatic", defaults.automatic_gain).toBool(),
    };
}

void save_radio_settings(QSettings& store, const RadioSettings& settings) {
    save_ranges(store, "sweep/ranges", settings.sweep.ranges);
    store.setValue("sweep/bin_width_hz", settings.sweep.bin_width_hz);
    store.setValue("sweep/dwell_us", static_cast<qlonglong>(settings.sweep.dwell.count()));
    store.setValue("sweep/window", static_cast<int>(settings.sweep.window));
    store.setValue("sweep/detector", static_cast<int>(settings.sweep.detector));
    store.setValue("sweep/format", static_cast<int>(settings.sweep.format));
    store.setValue("sweep/reject_spurs", settings.sweep.reject_spurs);

    store.setValue("gain/gain_db", settings.gain_db);
    store.setValue("gain/automatic", settings.automatic_gain);
}

} // namespace specan::ui
