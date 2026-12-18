#pragma once
// LUMEN director18 -- Scrim policy.
// Director17 asked who else is carrying the show's light, text and
// music; director18 asks what in the set itself is carrying or
// scattering it: the scrim reveal, on-set practicals, mirrorball
// scatter and the footlight row. ScrimGuard is parametric house
// policy over caller-reported facts (no sensor, meter, camera,
// survey or fixture is read, and no camera is required -- the
// report may come from the show caller or stay unknown):
// as the reported reliance on a scrim or gauze reveal climbs, front
// and overhead wash, contrast and movement cap on a ramp so front
// light does not flatten the gauze or wash out the reveal balance,
// flashing is capped when the reveal is central, and master intensity
// derates mildly with a speech floor. A reported reveal-through share
// adds severity only alongside a non-zero reliance report.
// Unknown primary report is labelled, tightens nothing; the
// modifier alone is not a measurement. Tighten-only means this
// stage never raises backlight through the scrim -- that demand stays with the operator upstream. This is NOT a scenic, textile or reveal-engineering certification and nothing here hangs, lights or reveals through any scrim.
// Demo / virtual only: intents are data for the visualizer and
// channel monitor -- no DMX, network or hardware output, and no
// output-enable path exists here. Every director18 stage only
// tightens what director17 granted. Emergency passes through
// exactly; house is never dimmed (strobe rules still bind); a
// blackout is held.
#include "lumen/director17/director17.hpp"
#include <optional>

namespace lumen::director18 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d5 = lumen::director5;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;
namespace d10 = lumen::director10;
namespace d11 = lumen::director11;
namespace d17 = lumen::director17;

struct ScrimConfig {
    double soft = 0.15;  // primary report: caps begin
    double hard = 0.65;  // at/above: hard caps
    double factorHard = 0.92;  // intensity factor when hard
    double speechFactorFloor = 0.97;
    double frontCapHard = 0.25;
    double overheadCapHard = 0.35;
    double contrastCapHard = 0.5;
    double movementCapHard = 0.4;
    double strobeCapHardHz = 1.0;  // flashing cap when hard
    double modifierBoost = 0.25;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only. Camera optional:
// nothing here reads one.
struct ScrimInput {
    double scrimReliance = -1;  // [0,1] reported share of the look relying on the scrim/gauze reveal
    double revealShare = -1;  // [0,1] share of this moment reported as a reveal through the scrim
};

struct ScrimVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double frontCap = 1.0;
    double overheadCap = 1.0;
    double contrastCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1;  // -1 = no scrim strobe cap
};

// Pure scrim arithmetic for one report (no state).
ScrimVerdict scrimVerdict(const ScrimInput& in, const ScrimConfig& cfg = {});

struct ScrimState {
    double observedSec = 0;
    double scrimSec = 0;
    double severeSec = 0;
    double peakScrimReliance = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class ScrimGuard {
public:
    explicit ScrimGuard(ScrimConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : ScrimConfig{}) {}
    const ScrimConfig& config() const { return cfg_; }
    ScrimState state() const;
    struct Guarded {
        d2::Intent intent;
        ScrimVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const ScrimInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    ScrimState observe(d3::Situation19 kind, double dtSec,
                     const ScrimInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<ScrimGuard> parse(const std::string& text,
                                         ScrimConfig cfg = {},
                                         std::string* err = nullptr);
private:
    ScrimConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    ScrimState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director18
