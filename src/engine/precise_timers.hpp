#pragma once

namespace specan {

// While one of these exists, waiting threads wake up within about a millisecond. Windows takes up
// to 16 ms otherwise.
class PreciseTimers {
  public:
    PreciseTimers();
    ~PreciseTimers();

    PreciseTimers(const PreciseTimers&) = delete;
    PreciseTimers& operator=(const PreciseTimers&) = delete;
};

} // namespace specan
