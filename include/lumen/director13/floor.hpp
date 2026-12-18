#pragma once
// Stage-floor condition policy: director12's glare guard protects
// the performer's eyes; nothing protected their footing. FloorGuard
// is parametric house policy over caller-reported floor facts (no
// friction tester is read and this is NOT a slip-resistance
// assessment): a damp/wet/icy/confetti-covered floor, or a low
// reported friction coefficient, caps the floor/center washes that
// hide the surface, movement speed/amplitude that asks performers
// to travel, and contrast that turns reflections into glare patches;
// severe footing caps flashing too, and a dance-heavy number
// tightens movement further. Master intensity is never dimmed —
// seeing the floor is the point. Unknown floor facts are labelled
// and tighten nothing; danceHeavy alone is not a measurement.
#include "lumen/director13/egress.hpp"
#include <optional>

namespace lumen::director13 {

enum class FloorCondition {
    Unknown, Dry, Damp, Wet, Icy, ConfettiCovered
};
const char* toString(FloorCondition f);  // stable snake_case id
std::optional<FloorCondition> parseFloorCondition(const std::string& id);

struct FloorConfig {
    double frictionSoft = 0.50;  // below: friction caps begin
    double frictionHard = 0.20;  // at/below: hard caps
    double severeSeverity = 0.70;  // at/above: strobe cap binds
    double floorCapHard = 0.15;
    double centerCapHard = 0.20;
    double movementSpeedCapHard = 0.35;
    double movementAmplitudeCapHard = 0.25;
    double contrastCapHard = 0.50;
    double strobeCapSevereHz = 1.0;
    double danceMovementFactor = 0.70;  // extra movement multiplier
    double maxDtSec = 60.0;             // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported floor facts; frictionCoefficient < 0 (or
// non-finite / out of [0, 1.5]) means "not reported".
// condition=Unknown with no friction is no measurement at all.
struct FloorInput {
    FloorCondition condition = FloorCondition::Unknown;
    double frictionCoefficient = -1;
    bool danceHeavy = false;  // choreography travels a lot
};

struct FloorVerdict {
    bool known = false;
    bool slippery = false;   // severity > 0
    bool severe = false;     // severity >= severeSeverity
    double severity = 0;     // max(condition, friction) channel
    double floorCap = 1.0;
    double centerCap = 1.0;
    double movementSpeedCap = 1.0;
    double movementAmplitudeCap = 1.0;
    double contrastCap = 1.0;
    double strobeCapHz = -1;  // -1 = no floor strobe cap
};

// Pure floor arithmetic for one report (no state). Condition
// severities are house policy: dry 0, damp 0.35, confetti 0.55,
// wet 0.70, icy 1.
FloorVerdict floorVerdict(const FloorInput& in,
                          const FloorConfig& cfg = {});

struct FloorState {
    double observedSec = 0;
    double slipperySec = 0;
    double severeSec = 0;
    double minFriction = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class FloorGuard {
public:
    explicit FloorGuard(FloorConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : FloorConfig{}) {}
    const FloorConfig& config() const { return cfg_; }
    FloorState state() const;
    struct Guarded {
        d2::Intent intent;
        FloorVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one floor report (does not observe).
    // Emergency exact (verdict still honest); house never dimmed
    // (severe strobe cap still binds); blackout held. Master
    // intensity/saturation are never touched.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const FloorInput& in) const;
    // Ledger over a granted look under the reported floor.
    // Emergency time is not counted; dt clamped, invalid ignored.
    FloorState observe(d3::Situation19 kind, double dtSec,
                       const FloorInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<FloorGuard> parse(const std::string& text,
                                           FloorConfig cfg = {},
                                           std::string* err = nullptr);
private:
    FloorConfig cfg_;
    double observedSec_ = 0, slipperySec_ = 0, severeSec_ = 0;
    double minFriction_ = -1;
    FloorState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director13
