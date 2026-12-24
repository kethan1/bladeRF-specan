#include "radio/bladerf/blade_rf.hpp"
#include "radio/simulator/simulator.hpp"
#include "specan/ui/application.hpp"
#include "ui/bladerf_receiver.hpp"

int main(int argc, char* argv[]) {
    using namespace specan;

    const QCommandLineOption serial("serial", "Use the bladeRF whose serial number starts so.",
                                    "digits");
    const auto make_receiver = [&serial](SpectrumConsumer& consumer, const QSettings& store,
                                         const QCommandLineParser& arguments) {
        const bool simulate = arguments.isSet(ui::SIMULATE_OPTION);
        const auto connect = [simulate, digits = arguments.value(serial).toStdString()] {
            return simulate ? std::unique_ptr<Radio>(std::make_unique<Simulator>())
                            : std::make_unique<BladeRf>(digits);
        };
        return std::make_unique<ui::BladerfReceiver>(connect, ui::load_radio_settings(store),
                                                     consumer);
    };
    return ui::run(argc, argv,
                   {.name = "bladerf-specan",
                    .title = "bladeRF Specan",
                    .version = SPECAN_VERSION,
                    .description = "Spectrum analyzer for the bladeRF.",
                    .options = {serial},
                    .make_receiver = make_receiver});
}
