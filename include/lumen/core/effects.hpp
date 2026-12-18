#pragma once
// Phaser / effects engine: deterministic waveforms, phase distribution,
// frame-rate independent (pure function of absolute time).
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lumen::core {

enum class Waveform { Sine, Triangle, Saw, Square, Pulse, Noise };

// phase01 wraps to [0,1). Output in [-1,1] except Pulse/Square in { -1, +1 }.
// Noise is deterministic: same (phase step, seed) -> same value, always.
double waveformValue(Waveform wave, double phase01, std::uint32_t seed = 1,
                     double pulseWidth = 0.5);

struct Phaser {
    Waveform waveform = Waveform::Sine;
    double speedHz = 1.0;        // cycles per second (may be negative = reverse)
    double amplitude = 0.5;      // normalized swing around offset
    double offset = 0.5;         // centre value 0..1
    double phaseSpread = 1.0;    // total phase cycles spread across the selection
    double phaseOffset = 0.0;    // cycles
    double pulseWidth = 0.5;     // for Pulse/Square duty
    std::uint32_t seed = 1;      // for Noise

    // Value for fixture `index` of `count` at absolute time `t` (seconds).
    // Clamped to 0..1. Frame-rate independent: depends only on t.
    [[nodiscard]] double evaluate(std::size_t index, std::size_t count, double t) const;
    [[nodiscard]] std::vector<double> evaluateAll(std::size_t count, double t) const;
};

struct EffectInstance {
    int id = 0;
    std::string name;
    std::string attribute = "DIMMER";
    Phaser phaser;
    std::vector<int> fixtureIds; // ordered selection the phase spreads over
    bool running = true;
};

class EffectEngine {
public:
    bool addEffect(EffectInstance effect);       // false if id taken
    bool removeEffect(int id);
    bool setRunning(int id, bool running);
    [[nodiscard]] const EffectInstance* effect(int id) const;
    [[nodiscard]] std::size_t effectCount() const { return effects_.size(); }
    void clear() { effects_.clear(); }

    // fixtureId -> attribute -> value, for all running effects at time t.
    // Later-added effects overwrite earlier ones for the same attribute.
    [[nodiscard]] std::map<int, std::map<std::string, double>> valuesAt(double t) const;

private:
    std::vector<EffectInstance> effects_;
};

} // namespace lumen::core
