#pragma once
// LUMEN director2 — situation-conditioned Director intents, a stateful
// safety envelope, and a zone-aware Stage Adapter. Depth wave over
// audio::NeuralDirector / StageAdapter / SafetyGuards (director.h) and
// safety2 (flash budgets): director2 adds *context* (what situation the
// show is in), *time* (slew limits, strobe budgets, stale-input
// fail-safe) and *space* (named stage zones with per-zone caps).
//
// HONESTY / SAFETY: deterministic rule-based conditioning, NOT a trained
// model and no such claim (provenance says so on every intent). Demo /
// virtual only: intents and fixture commands are data for the visualizer
// and channel monitor — no DMX/network/hardware output, no output-enable
// path exists in this module. Human override and blackout always win;
// the envelope is last and cannot be bypassed by an intent producer.
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::director2 {

struct Result {
    bool ok = false;
    std::string error;
    std::vector<std::string> warnings;
    static Result success(std::vector<std::string> w = {}) {
        Result r; r.ok = true; r.warnings = std::move(w); return r;
    }
    static Result fail(std::string e) { Result r; r.error = std::move(e); return r; }
    explicit operator bool() const { return ok; }
};

// Finite-safe clamp: NaN -> lo (fail dim / fail closed, never propagate).
double clampd(double v, double lo, double hi);
double clamp01(double v);
bool finite01(double v);            // finite and within [0,1]
double lerp(double a, double b, double t);       // t clamped, NaN-safe
double hueLerp(double a, double b, double t);    // shortest arc, [0,1)
double hueDistance(double a, double b);          // [0,0.5]
std::string join(const std::vector<std::string>& parts, const std::string& sep);
bool containsCode(const std::vector<std::string>& codes, const std::string& code);

struct Rgb { double r = 0, g = 0, b = 0; };
// h in [0,1), s/v in [0,1]. Non-finite input -> black (fail dim).
Rgb hsvToRgb(double h, double s, double v);
// Saturated-red share used by the red-flash rule: r / (r+g+b), 0 if black.
double redRatio(const Rgb& c);

} // namespace lumen::director2
