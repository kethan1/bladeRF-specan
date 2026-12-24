#pragma once

#include <libbladeRF.h>

#include <format>
#include <string_view>

#include "radio/radio.hpp"

namespace specan {

/// Throws if a libbladeRF call failed. Returns the count some calls report.
inline int check(int status, std::string_view operation) {
    if (status < 0) {
        throw RadioError(std::format("could not {}: {}", operation, bladerf_strerror(status)));
    }
    return status;
}

}  // namespace specan
