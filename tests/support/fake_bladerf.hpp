#pragma once

#include <optional>
#include <string>
#include <vector>

// Stands in for libbladeRF and a board that receives a single tone. It insists on the order of
// calls and the limits that the library and the FPGA impose.
namespace fake_bladerf {

inline constexpr double TONE = 1e9;
inline constexpr float TONE_LEVEL = -20.0F;

struct Behavior {
    bool classic = false;
    bool high_speed_usb = false;
    // The version that the tests were built for unless set.
    std::optional<unsigned> library_minor = std::nullopt;
    // Time after which every stream fails, if positive.
    double failure_seconds = 0.0;
};

// Resets everything that was recorded.
void behave_like(const Behavior& behavior);

// Rules that were broken.
std::vector<std::string> violations();

int times_opened();

} // namespace fake_bladerf
