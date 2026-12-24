#include "radio/simulator/scene.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <variant>

#include "specan/core/dsp/fft.hpp"

namespace specan {
namespace {

// Gain at which the levels below apply.
constexpr int REFERENCE_GAIN = 30;
// Receiver noise in dBFS per hertz.
constexpr double NOISE_DENSITY = -148.0;
constexpr float DISTURBANCE = 100.0F;
constexpr std::size_t NOISE_SIZE = 1 << 16;
// Length of the repeating waveform behind each modulated signal.
constexpr std::size_t LOOP_SIZE = 1 << 15;
constexpr std::size_t MAX_VIEWS = 512;

struct Constant {};

struct Bursts {
    double period;
    double duty;
};

// Jumps to a random megahertz channel every slot.
struct Hopping {
    std::uint64_t channels;
    double slot;
};

using Activity = std::variant<Constant, Bursts, Hopping>;

float amplitude(double db) {
    return static_cast<float>(std::pow(10.0, db / 20.0));
}

void add_loop(std::span<std::complex<float>> signal, std::span<const std::complex<float>> loop,
              std::uint64_t position) {
    std::size_t offset = position % loop.size();
    for (std::size_t done = 0; done < signal.size(); offset = 0) {
        const std::size_t count = std::min(signal.size() - done, loop.size() - offset);
        for (std::size_t n = 0; n < count; ++n) {
            signal[done + n] += loop[offset + n];
        }
        done += count;
    }
}

// Advances several phasors in parallel so that the loop can be vectorized.
void add_tone(std::span<std::complex<float>> signal, float level, double cycles_per_sample,
              std::uint64_t position) {
    constexpr std::size_t LANES = 8;
    const auto phase = [&](double samples) {
        double whole = 0.0;
        return 2.0 * std::numbers::pi * std::modf(cycles_per_sample * samples, &whole);
    };
    std::array<float, LANES> re{};
    std::array<float, LANES> im{};
    for (std::size_t lane = 0; lane < LANES; ++lane) {
        const double start = phase(static_cast<double>(position + lane));
        re[lane] = level * static_cast<float>(std::cos(start));
        im[lane] = level * static_cast<float>(std::sin(start));
    }
    const auto step_re = static_cast<float>(std::cos(phase(LANES)));
    const auto step_im = static_cast<float>(std::sin(phase(LANES)));

    auto* out = reinterpret_cast<float*>(signal.data());
    for (std::size_t n = 0; n < signal.size(); n += LANES) {
        const std::size_t count = std::min(LANES, signal.size() - n);
        for (std::size_t lane = 0; lane < count; ++lane) {
            out[2 * (n + lane)] += re[lane];
            out[2 * (n + lane) + 1] += im[lane];
        }
        for (std::size_t lane = 0; lane < LANES; ++lane) {
            const float next = re[lane] * step_re - im[lane] * step_im;
            im[lane] = re[lane] * step_im + im[lane] * step_re;
            re[lane] = next;
        }
    }
}

} // namespace

struct Scene::Emitter {
    double megahertz;
    // Zero for a plain carrier.
    double bandwidth_megahertz;
    // Total power in dBFS.
    double level;
    Activity activity = Constant{};

    double center() const {
        return megahertz * 1e6;
    }
    double bandwidth() const {
        return bandwidth_megahertz * 1e6;
    }
    // Largest distance from the center at which the emitter transmits.
    double reach() const {
        const auto* hopping = std::get_if<Hopping>(&activity);
        return hopping != nullptr ? static_cast<double>(hopping->channels) * 0.5e6
                                  : bandwidth() / 2.0;
    }
};

// Signals visible at one tuning.
struct Scene::View {
    struct Tone {
        float level;
        double offset;
        Activity activity;
    };
    struct Intermittent {
        std::vector<std::complex<float>> loop;
        Activity activity;
    };

    // Sum of all modulated signals that are always on.
    std::vector<std::complex<float>> constant;
    std::vector<Tone> tones;
    std::vector<Intermittent> intermittent;
};

namespace {

const std::vector<Scene::Emitter>& emitters() {
    static const std::vector<Scene::Emitter> EMITTERS = {
        // FM broadcast
        {88.5, 0.18, -58.0},
        {90.3, 0.18, -66.0},
        {91.7, 0.18, -52.0},
        {94.1, 0.18, -61.0},
        {96.5, 0.18, -47.0},
        {98.9, 0.18, -55.0},
        {101.1, 0.18, -42.0},
        {103.7, 0.18, -63.0},
        {105.3, 0.18, -50.0},
        {107.1, 0.18, -59.0},
        // Airband, marine and ISM
        {121.5, 0.0, -72.0},
        {162.4, 0.0, -64.0},
        {433.92, 0.05, -45.0, Bursts{0.120, 0.25}},
        // Television and cellular
        {575.0, 5.6, -52.0},
        {751.0, 9.0, -48.0},
        {881.0, 9.0, -51.0},
        {915.0, 0.5, -46.0, Bursts{0.035, 0.15}},
        {1090.0, 0.0, -58.0},
        {1960.0, 18.0, -44.0},
        {2132.5, 13.5, -49.0},
        // Wi-Fi and Bluetooth
        {2412.0, 17.0, -46.0, Bursts{0.0041, 0.30}},
        {2437.0, 17.0, -40.0, Bursts{0.0027, 0.45}},
        {2462.0, 17.0, -52.0, Bursts{0.0073, 0.15}},
        {2441.0, 0.0, -43.0, Hopping{79, 625e-6}},
        {3600.0, 38.0, -45.0, Bursts{0.0050, 0.70}},
        {5210.0, 76.0, -47.0, Bursts{0.0033, 0.35}},
        {5785.0, 36.0, -50.0, Bursts{0.0061, 0.40}},
    };
    return EMITTERS;
}

// Noise confined to the part of the emitter's band that is in view.
std::vector<std::complex<float>> modulated(const Scene::Emitter& emitter, double offset,
                                           double sample_rate, Random& random) {
    Fft fft(LOOP_SIZE, FftDirection::inverse);
    const auto spectrum = fft.input();

    const double bin = sample_rate / LOOP_SIZE;
    const double occupied = std::max(emitter.bandwidth() / bin, 1.0);
    const float level = amplitude(emitter.level) / static_cast<float>(std::sqrt(occupied));

    // Since the waveform repeats, a component at DC would pass for an offset of the receiver.
    spectrum[0] = 0.0F;
    for (std::size_t n = 1; n < LOOP_SIZE; ++n) {
        const double index = static_cast<double>(n) - (n < LOOP_SIZE / 2 ? 0.0 : LOOP_SIZE);
        const bool occupied_bin = std::abs(index * bin - offset) <= emitter.bandwidth() / 2.0;
        spectrum[n] = occupied_bin ? random.normal() * level : 0.0F;
    }
    fft.execute();
    const auto loop = fft.output();
    return {loop.begin(), loop.end()};
}

bool is_active(const Activity& activity, double time) {
    const auto* bursts = std::get_if<Bursts>(&activity);
    return bursts == nullptr || std::fmod(time, bursts->period) < bursts->duty * bursts->period;
}

double hopping_shift(const Activity& activity, double time) {
    const auto* hopping = std::get_if<Hopping>(&activity);
    if (hopping == nullptr) {
        return 0.0;
    }
    const auto slot = static_cast<std::uint64_t>(time / hopping->slot);
    const auto channel = static_cast<double>(Random(slot).below(hopping->channels));
    return (channel - static_cast<double>(hopping->channels / 2)) * 1e6;
}

} // namespace

std::uint64_t Random::next() {
    state_ += 0x9e3779b97f4a7c15U;
    std::uint64_t z = state_;
    z = (z ^ (z >> 30U)) * 0xbf58476d1ce4e5b9U;
    z = (z ^ (z >> 27U)) * 0x94d049bb133111ebU;
    return z ^ (z >> 31U);
}

float Random::uniform() {
    return static_cast<float>(next() >> 40U) / static_cast<float>(1U << 24U);
}

std::complex<float> Random::normal() {
    const float magnitude = std::sqrt(-std::log(1.0F - uniform()));
    return std::polar(magnitude, uniform() * 2.0F * std::numbers::pi_v<float>);
}

Scene::Scene(std::uint32_t sample_rate) : sample_rate_(sample_rate), noise_(NOISE_SIZE) {
    const float level = amplitude(NOISE_DENSITY + 10.0 * std::log10(sample_rate_));
    std::ranges::generate(noise_, [&] { return random_.normal() * level; });
}

Scene::~Scene() = default;

std::span<const std::complex<float>> Scene::render(std::uint64_t center, int gain, bool settled,
                                                   std::uint64_t position, std::size_t size) {
    const auto noise = std::span(noise_).subspan(random_.below(NOISE_SIZE - size), size);
    signal_.assign(noise.begin(), noise.end());

    float scale = amplitude(gain - REFERENCE_GAIN);
    if (settled) {
        const View& visible = view(center);
        const double time = static_cast<double>(position) / sample_rate_;
        add_loop(signal_, visible.constant, position);
        for (const auto& [loop, activity] : visible.intermittent) {
            if (is_active(activity, time)) {
                add_loop(signal_, loop, position);
            }
        }
        for (const auto& [level, offset, activity] : visible.tones) {
            const double cycles = (offset + hopping_shift(activity, time)) / sample_rate_;
            if (std::abs(cycles) < 0.5) {
                add_tone(signal_, level, cycles, position);
            }
        }
    } else {
        scale *= DISTURBANCE;
    }
    for (auto& sample : signal_) {
        sample *= scale;
    }
    return signal_;
}

const Scene::View& Scene::view(std::uint64_t center) {
    if (const auto known = views_.find(center); known != views_.end()) {
        return *known->second;
    }
    if (views_.size() >= MAX_VIEWS) {
        views_.clear();
    }
    auto view = std::make_unique<View>();
    view->constant.resize(LOOP_SIZE);
    for (const Emitter& emitter : emitters()) {
        const double offset = emitter.center() - static_cast<double>(center);
        if (std::abs(offset) - emitter.reach() >= sample_rate_ / 2.0) {
            continue;
        }
        if (emitter.bandwidth() == 0.0) {
            view->tones.push_back({amplitude(emitter.level), offset, emitter.activity});
            continue;
        }
        auto loop = modulated(emitter, offset, sample_rate_, random_);
        if (std::holds_alternative<Constant>(emitter.activity)) {
            add_loop(view->constant, loop, 0);
        } else {
            view->intermittent.push_back({std::move(loop), emitter.activity});
        }
    }
    return *views_.emplace(center, std::move(view)).first->second;
}

} // namespace specan
