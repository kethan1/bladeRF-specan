#include <cstdlib>
#include <exception>
#include <format>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

#include "engine/settings.hpp"
#include "radio/bladerf/blade_rf.hpp"
#include "radio/simulator/simulator.hpp"
#include "ui/app.hpp"
#include "ui/main_window.hpp"
#include "ui/units.hpp"

namespace {

constexpr std::string_view kUsage = R"(Usage: bladerf-specan [options]

  --serial <prefix>  Use the bladeRF whose serial number starts with this
  --simulate         Use synthetic signals instead of a bladeRF
  --center <hz>      Center frequency, such as 433.92M (default 98M)
  --span <hz>        Width of the displayed spectrum, such as 6G (default 20M)
  --help             Show this text
)";

struct Options {
    std::string serial;
    bool simulate = false;
    bool help = false;
    double center = 98e6;
    double span = 20e6;
};

double parse_frequency(std::string_view option, std::string_view text) {
    const auto hz = specan::units::parse_frequency(text);
    if (!hz) {
        throw std::invalid_argument(
            std::format("{} expects a frequency such as 2.4G, not {}", option, text));
    }
    return *hz;
}

Options parse_options(std::span<char* const> arguments) {
    Options options;
    for (auto argument = arguments.begin(); argument != arguments.end(); ++argument) {
        const std::string_view option = *argument;
        const auto value = [&]() -> std::string_view {
            if (++argument == arguments.end()) {
                throw std::invalid_argument(std::format("{} expects a value", option));
            }
            return *argument;
        };
        if (option == "--serial") {
            options.serial = value();
        } else if (option == "--simulate") {
            options.simulate = true;
        } else if (option == "--center") {
            options.center = parse_frequency(option, value());
        } else if (option == "--span") {
            options.span = parse_frequency(option, value());
        } else if (option == "--help") {
            options.help = true;
        } else {
            throw std::invalid_argument(std::format("unknown option {}", option));
        }
    }
    return options;
}

void run(const Options& options) {
    specan::Settings settings;
    settings.span = specan::Span::around(options.center, options.span);

    const auto connect = [&options]() -> std::unique_ptr<specan::Radio> {
        if (options.simulate) {
            return std::make_unique<specan::Simulator>();
        }
        return std::make_unique<specan::BladeRf>(options.serial);
    };
    specan::MainWindow window("bladeRF spectrum analyzer", 1280, 800);
    specan::App app(settings, connect, &specan::MainWindow::wake);
    window.run([&](float scale) { app.draw(scale); });
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const Options options =
            parse_options(std::span(argv, static_cast<std::size_t>(argc)).subspan(1));
        if (options.help) {
            std::cout << kUsage;
            return EXIT_SUCCESS;
        }
        run(options);
        return EXIT_SUCCESS;
    } catch (const std::invalid_argument& error) {
        std::cerr << error.what() << "\n\n" << kUsage;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return EXIT_FAILURE;
}
