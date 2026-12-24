#include "ui/bladerf_receiver.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QLabel>
#include <QSlider>
#include <algorithm>
#include <catch2/catch_test_macros.hpp>

#include "radio/simulator/simulator.hpp"
#include "specan/testing/qt_events.hpp"
#include "specan/ui/session.hpp"
#include "ui/sweep_panel.hpp"

using namespace specan;
using namespace specan::ui;
using test::process_events_until;

namespace {

constexpr std::uint64_t MHZ = 1'000'000;

SweepConfig sweep_of(std::uint64_t start_mhz, std::uint64_t stop_mhz) {
    SweepConfig config;
    config.ranges = {{start_mhz * MHZ, stop_mhz * MHZ}};
    return config;
}

struct Fixture {
    explicit Fixture(const RadioSettings& settings = {})
        : session([&](SpectrumConsumer& consumer) {
              return std::make_unique<BladerfReceiver>([] { return std::make_unique<Simulator>(); },
                                                       settings, consumer);
          }),
          receiver(dynamic_cast<BladerfReceiver&>(session.receiver())) {}

    int argc = 0;
    QApplication app{argc, nullptr};
    Session session;
    BladerfReceiver& receiver;
};

} // namespace

TEST_CASE("frames of the simulated radio reach the GUI thread", "[receiver]") {
    Fixture fixture({.sweep = sweep_of(1080, 1100)});
    const DisplayFrame* frame = nullptr;
    QObject::connect(&fixture.session, &Session::frame_arrived,
                     [&frame](const DisplayFrame* arrived) { frame = arrived; });
    fixture.session.apply({.viewport = {.columns = 400}});
    fixture.receiver.set_running(true);

    REQUIRE(process_events_until([&] { return frame != nullptr && !frame->peaks.empty(); }));
    CHECK(frame->layout == fixture.receiver.layout());
    CHECK(std::abs(frame->peaks.front().frequency_hz - 1090e6) < 50e3);
    CHECK_FALSE(fixture.receiver.sweep_seconds().has_value());
    CHECK(fixture.receiver.status().text.contains("Simulated bladeRF"));

    fixture.receiver.configure(sweep_of(1000, 1200));
    REQUIRE(process_events_until([&] { return frame->layout == fixture.receiver.layout(); }));
    CHECK(fixture.receiver.sweep_seconds().has_value());

    static_cast<void>(fixture.receiver.take_statistics());
    CHECK(process_events_until([&] { return fixture.receiver.take_statistics().sweeps > 0.0; }));
}

TEST_CASE("a request that cannot be met is explained in the panel", "[receiver]") {
    Fixture fixture;
    const std::unique_ptr<QWidget> panel(fixture.receiver.make_sweep_panel());
    const std::unique_ptr<QWidget> gain(fixture.receiver.make_gain_panel());
    panel->show();
    const auto explains = [&panel](const QString& text) {
        return std::ranges::any_of(panel->findChildren<QLabel*>(), [&](const QLabel* label) {
            return label->isVisible() && label->text().contains(text);
        });
    };
    const auto before = fixture.receiver.layout();

    fixture.receiver.set_ranges({{1 * MHZ, 30 * MHZ}});
    CHECK(explains("tunes from 70 MHz to 6 GHz"));
    CHECK(fixture.receiver.layout() == before);

    fixture.receiver.set_ranges({{1000 * MHZ, 1010 * MHZ}});
    CHECK_FALSE(explains("Not applied"));
    CHECK(fixture.receiver.layout() != before);
}

TEST_CASE("the gain cannot be moved while it is automatic", "[receiver]") {
    Fixture fixture;
    const std::unique_ptr<QWidget> panel(fixture.receiver.make_gain_panel());
    int changes = 0;
    QObject::connect(&fixture.receiver, &Receiver::gain_changed, [&changes] { ++changes; });

    auto* slider = panel->findChild<QSlider*>();
    slider->setValue(slider->maximum());
    panel->findChild<QCheckBox*>()->click();
    CHECK_FALSE(slider->isEnabled());
    CHECK(changes == 2);
}
