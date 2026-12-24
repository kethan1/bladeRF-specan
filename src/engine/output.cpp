#include "engine/output.hpp"

#include <algorithm>
#include <utility>

namespace specan {

void Publisher::publish(const std::function<void(Spectrum&)>& write) {
    auto spectrum = unused_.take();
    if (spectrum == nullptr) {
        spectrum = std::make_unique<Spectrum>();
    }
    write(*spectrum);
    if (spectra_.push(unused_.lend(std::move(spectrum)))) {
        notify_();
    }
}

void Meter::count_work(Clock::time_point started) {
    constexpr std::chrono::milliseconds kPeriod(500);
    using Seconds = std::chrono::duration<double>;

    const auto now = Clock::now();
    busy_ += now - started;
    if (now - since_ < kPeriod) {
        return;
    }
    const double elapsed = Seconds(now - since_).count();
    const double expected = static_cast<double>(std::max<std::uint64_t>(expected_, 1));
    const Performance performance{
        .coverage = 1.0 - static_cast<double>(lost_) / expected,
        .load = Seconds(busy_).count() / elapsed,
        .spectra_per_second = static_cast<double>(spectra_) / elapsed,
    };
    board_.update([&](Status& status) { status.performance = performance; });

    since_ = now;
    busy_ = {};
    spectra_ = expected_ = lost_ = 0;
}

}  // namespace specan
