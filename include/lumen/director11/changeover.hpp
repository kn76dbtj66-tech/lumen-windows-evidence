#pragma once
// Festival changeover / crew-under-rig policy: between acts the
// stage belongs to the crew, not the look. Director8's plan knows
// the running order and director9's venue knows the room; neither
// knows that riggers are under the truss. ChangeoverGuard is
// parametric house policy over a caller-reported phase (no crew
// is sensed and this is not a working-at-height or rigging
// certification): during Changeover/Soundcheck strobe is removed
// and intensity/movement/saturation/audience are capped to a
// work-light picture, LineCheck keeps a higher cap with a small
// strobe allowance for testing, an overrun changeover tightens
// further instead of borrowing from the next act, and house
// weight is never dimmed — if the granted house weight is below
// the work-light floor the shortfall is labelled as unmet demand,
// never raised. Speech (announcements) keeps a higher intensity
// cap. Unknown phase is labelled and tightens nothing.
#include "lumen/director11/weather.hpp"
#include <optional>

namespace lumen::director11 {

enum class ChangeoverPhase {
    Unknown, Show, Changeover, Soundcheck, LineCheck
};
const char* toString(ChangeoverPhase p);  // stable snake_case id
std::optional<ChangeoverPhase> parseChangeoverPhase(
    const std::string& id);

struct ChangeoverConfig {
    double changeoverIntensityCap = 0.45;
    double changeoverMovementCap = 0.20;   // speed and amplitude
    double changeoverSaturationCap = 0.40;
    double changeoverAudienceCap = 0.10;
    double soundcheckIntensityCap = 0.70;
    double soundcheckMovementCap = 0.40;
    double lineCheckIntensityCap = 0.85;
    double lineCheckStrobeCapHz = 1.0;
    double speechCapFloor = 0.70;  // announcement cap floor
    double overrunFactor = 0.70;   // cap multiplier when overrun
    double houseWorkLightFloor = 0.50;  // shortfall label threshold
    double maxDtSec = 300.0;       // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported phase for this tick. phase=Unknown keeps the
// guard's stored phase (set via setPhase / earlier ticks).
// remainingKnown=false means no countdown was reported;
// minutesRemaining < 0 (when known) means overrun by that much.
struct ChangeoverInput {
    ChangeoverPhase phase = ChangeoverPhase::Unknown;
    bool remainingKnown = false;
    double minutesRemaining = 0;
};

struct ChangeoverState {
    ChangeoverPhase phase = ChangeoverPhase::Unknown;
    double showSec = 0;
    double changeoverSec = 0;
    double soundcheckSec = 0;
    double lineCheckSec = 0;
    double overrunSec = 0;
    int transitions = 0;
    std::vector<std::string> codes;
};

class ChangeoverGuard {
public:
    explicit ChangeoverGuard(ChangeoverConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : ChangeoverConfig{}) {}
    const ChangeoverConfig& config() const { return cfg_; }
    ChangeoverPhase phase() const { return phase_; }
    ChangeoverState state() const;
    // Record a phase change (Unknown is ignored: a missing report
    // must not erase a known crew state). Returns true on change.
    bool setPhase(ChangeoverPhase p);
    struct Guarded {
        d2::Intent intent;
        ChangeoverPhase phase = ChangeoverPhase::Unknown;
        bool overrun = false;
        bool unmetWorkLight = false;
        std::vector<std::string> codes;
    };
    // Gate against the effective phase (input phase when given,
    // else the stored one). Does not mutate the stored phase —
    // the pipeline calls setPhase first. Emergency exact; house
    // never dimmed (strobe rules still bind); blackout held, with
    // the work-light shortfall labelled during changeover.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const ChangeoverInput& in) const;
    // Ledger over a granted look in the effective phase.
    // Emergency time is not counted; dt clamped, invalid ignored.
    ChangeoverState observe(d3::Situation19 kind, double dtSec,
                            const ChangeoverInput& in);
    void reset();  // phase back to Unknown, ledger cleared
    std::string summary() const;
    std::string serialize() const;
    static std::optional<ChangeoverGuard> parse(
        const std::string& text, ChangeoverConfig cfg = {},
        std::string* err = nullptr);
private:
    ChangeoverConfig cfg_;
    ChangeoverPhase phase_ = ChangeoverPhase::Unknown;
    double showSec_ = 0, changeoverSec_ = 0, soundcheckSec_ = 0;
    double lineCheckSec_ = 0, overrunSec_ = 0;
    int transitions_ = 0;
    ChangeoverPhase effective(const ChangeoverInput& in) const {
        return in.phase != ChangeoverPhase::Unknown ? in.phase : phase_;
    }
    ChangeoverState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director11
