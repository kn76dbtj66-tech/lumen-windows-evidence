#pragma once
// Disturbance recovery: when something goes wrong in the room — a
// crowd surge, a medical incident, a technical fault, weather over
// an outdoor rig, a security call — the Director should fall to a
// calm, legible holding look and stay there until a human says
// otherwise, instead of resuming the drop on the next tick.
// Timed disturbances (fault/weather/surge) hold, then ramp back;
// severe ones (medical/security) latch until an operator explicitly
// clears them — reset() does not clear a severe latch. This is
// parametric house policy for the virtual look, NOT a crowd-safety
// system: it senses nothing and controls no real output.
#include "lumen/director9/continuity.hpp"
#include <optional>

namespace lumen::director9 {

enum class Disturbance {
    None, CrowdSurge, Medical, TechnicalFault, Weather, Security
};
const char* toString(Disturbance d);  // stable snake_case id
std::optional<Disturbance> parseDisturbance(const std::string& id);
bool isSevere(Disturbance d);  // Medical / Security: operator clear

struct RecoveryConfig {
    double calmFactor = 0.45;        // intensity factor while held
    double movementFactor = 0.30;
    double audienceCap = 0.10;
    double minTransitionSec = 2.0;   // lit non-house looks only
    std::int64_t timedHoldMs = 120000;  // timed disturbances
    std::int64_t rampMs = 30000;        // factor ramp back to 1
    bool valid(std::string* err = nullptr) const;
};

struct RecoveryState {
    bool active = false;
    Disturbance disturbance = Disturbance::None;
    bool severe = false;
    bool ramping = false;        // timed hold over, factor returning
    double factor = 1.0;         // intensity factor in force now
    std::int64_t sinceMs = -1;
    int reportCount = 0;
    int clearCount = 0;
    std::vector<std::string> codes;
};

class RecoveryGuard {
public:
    explicit RecoveryGuard(RecoveryConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : RecoveryConfig{}) {}
    const RecoveryConfig& config() const { return cfg_; }
    RecoveryState state(std::int64_t nowMs) const;
    // Report (or escalate/extend) a disturbance. None is ignored.
    // A severe report over a timed one escalates; a timed report
    // never downgrades a severe latch. Returns stable codes.
    std::vector<std::string> report(Disturbance d, std::int64_t nowMs);
    // Operator clear. Severe latches require operatorConfirmed;
    // timed holds may be cleared early by any explicit clear call.
    bool clear(std::int64_t nowMs, bool operatorConfirmed,
               std::vector<std::string>* codes = nullptr);
    struct Guarded {
        d2::Intent intent;
        RecoveryState state;
        std::vector<std::string> codes;
    };
    // Emergency exact; house never dimmed (strobe removed while
    // held); blackout held. Otherwise factor/audience/movement caps
    // and strobe removal while active or ramping.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 std::int64_t nowMs) const;
    // Clears a timed hold only; a severe latch survives reset.
    void resetNonSevere();
    void resetAll();  // explicit, for a fresh show / tests
    std::string serialize() const;
    static std::optional<RecoveryGuard> parse(const std::string& text,
                                              RecoveryConfig cfg = {},
                                              std::string* err = nullptr);
private:
    RecoveryConfig cfg_;
    Disturbance disturbance_ = Disturbance::None;
    std::int64_t sinceMs_ = -1;
    int reports_ = 0, clears_ = 0;
    double factorAt(std::int64_t nowMs, bool* ramping) const;
};

} // namespace lumen::director9
