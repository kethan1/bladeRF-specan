#include "engine/precise_timers.hpp"

#ifdef _WIN32
#include <windows.h>

#include <timeapi.h>
#endif

namespace specan {

#ifdef _WIN32

namespace {

constexpr UINT RESOLUTION_MS = 1;

} // namespace

PreciseTimers::PreciseTimers() {
    timeBeginPeriod(RESOLUTION_MS);
}

PreciseTimers::~PreciseTimers() {
    timeEndPeriod(RESOLUTION_MS);
}

#else

PreciseTimers::PreciseTimers() = default;
PreciseTimers::~PreciseTimers() = default;

#endif

} // namespace specan
