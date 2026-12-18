#include "lumen/core/effects.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::core {
namespace {
double wrap01(double p) { p = std::fmod(p, 1.0); return p < 0 ? p + 1.0 : p; }
// Deterministic integer hash -> [-1,1], stable across runs/platforms.
double hashNoise(std::uint64_t x, std::uint32_t seed) {
    std::uint64_t h = x * 0x9E3779B97F4A7C15ull + seed * 0xBF58476D1CE4E5B9ull;
    h ^= h >> 30; h *= 0xBF58476D1CE4E5B9ull;
    h ^= h >> 27; h *= 0x94D049BB133111EBull;
    h ^= h >> 31;
    return (static_cast<double>(h % 2000001ull) / 1000000.0) - 1.0;
}
} // namespace

double waveformValue(Waveform wave, double phase01, std::uint32_t seed, double pulseWidth) {
    const double p = wrap01(phase01);
    constexpr double kTwoPi = 6.283185307179586;
    switch (wave) {
        case Waveform::Sine: return std::sin(p * kTwoPi);
        case Waveform::Triangle: return p < 0.5 ? (p * 4.0 - 1.0) : (3.0 - p * 4.0);
        case Waveform::Saw: return p * 2.0 - 1.0;
        case Waveform::Square: return p < 0.5 ? 1.0 : -1.0;
        case Waveform::Pulse: return p < std::clamp(pulseWidth, 0.0, 1.0) ? 1.0 : -1.0;
        case Waveform::Noise: {
            // Smooth value-noise: interpolate hashed steps, still deterministic.
            const double scaled = p * 16.0;
            const double floored = std::floor(scaled);
            const auto step = static_cast<std::uint64_t>(floored);
            const double frac = scaled - floored;
            const double smooth = frac * frac * (3.0 - 2.0 * frac);
            const double a = hashNoise(step, seed);
            const double b = hashNoise((step + 1) % 16, seed);
            return a + (b - a) * smooth;
        }
    }
    return 0.0;
}

double Phaser::evaluate(std::size_t index, std::size_t count, double t) const {
    const double spread = count > 1
        ? phaseSpread * static_cast<double>(index) / static_cast<double>(count)
        : 0.0;
    const double phase = phaseOffset + spread + speedHz * t;
    const double w = waveformValue(waveform, phase, seed, pulseWidth);
    return std::clamp(offset + amplitude * w, 0.0, 1.0);
}
std::vector<double> Phaser::evaluateAll(std::size_t count, double t) const {
    // Sized up front: exactly one allocation (the returned vector itself).
    std::vector<double> out(count);
    for (std::size_t i = 0; i < count; ++i) out[i] = evaluate(i, count, t);
    return out;
}

bool EffectEngine::addEffect(EffectInstance effect) {
    if (effect.id <= 0 || this->effect(effect.id)) return false;
    effects_.push_back(std::move(effect));
    return true;
}
bool EffectEngine::removeEffect(int id) {
    for (auto it = effects_.begin(); it != effects_.end(); ++it)
        if (it->id == id) { effects_.erase(it); return true; }
    return false;
}
bool EffectEngine::setRunning(int id, bool running) {
    for (auto& e : effects_) if (e.id == id) { e.running = running; return true; }
    return false;
}
const EffectInstance* EffectEngine::effect(int id) const {
    for (const auto& e : effects_) if (e.id == id) return &e;
    return nullptr;
}
std::map<int, std::map<std::string, double>> EffectEngine::valuesAt(double t) const {
    // NOTE: the returned nested map inherently allocates one node per
    // fixture plus one per (fixture, attribute) -- that is fixed by this
    // API's return type (effects.hpp). Removing those allocations needs a
    // flat/reused-buffer API (e.g. valuesAtInto into a caller-owned span);
    // here we only avoid the redundant tree searches and key copies of
    // out[id][attribute] when overwriting an existing attribute.
    std::map<int, std::map<std::string, double>> out;
    for (const auto& e : effects_) {
        if (!e.running) continue;
        for (std::size_t i = 0; i < e.fixtureIds.size(); ++i) {
            const double value = e.phaser.evaluate(i, e.fixtureIds.size(), t);
            auto& inner = out.try_emplace(e.fixtureIds[i]).first->second;
            const auto it = inner.find(e.attribute);
            if (it != inner.end())
                it->second = value;  // later effects overwrite, as before
            else
                inner.emplace(e.attribute, value);
        }
    }
    return out;
}

} // namespace lumen::core
