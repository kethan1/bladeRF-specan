#pragma once

namespace specan {

/// One complex sample as delivered by the hardware.
template <typename T>
struct Iq {
    T i;
    T q;
};

}  // namespace specan
