#pragma once
// LUMEN director18 -- Mirrorball policy.
// Director17 asked who else is carrying the show's light, text and
// music; director18 asks what in the set itself is carrying or
// scattering it: the scrim reveal, on-set practicals, mirrorball
// scatter and the footlight row. MirrorballGuard is parametric house
// policy over caller-reported facts (no sensor, meter, camera,
// survey or fixture is read, and no camera is required -- the
// report may come from the show caller or stay unknown):
// as the reported share of the look carried by mirrorball scatter
// climbs, overhead and audience wash, contrast and movement cap on a
// ramp so moving beams do not compete with or multiply the scattered
// sparkle, flashing is capped when scatter dominates, and master
// intensity derates with a speech floor. A reported rotating share
// adds severity only alongside a non-zero scatter share.
// Unknown primary report is labelled, tightens nothing; the
// modifier alone is not a measurement. Tighten-only means this
// stage never raises, spins or aims at any mirrorball -- that demand stays with the operator upstream. This is NOT a rigging, motor or mirrorball-operation certification and nothing here spins, lights or aims at any mirrorball.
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

struct MirrorballConfig {
    double soft = 0.1;  // primary report: caps begin
    double hard = 0.6;  // at/above: hard caps
    double factorHard = 0.9;  // intensity factor when hard
    double speechFactorFloor = 0.95;
    double overheadCapHard = 0.3;
    double audienceCapHard = 0.25;
    double contrastCapHard = 0.45;
    double movementCapHard = 0.35;
    double strobeCapHardHz = 1.0;  // flashing cap when hard
    double modifierBoost = 0.3;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only. Camera optional:
// nothing here reads one.
struct MirrorballInput {
    double mirrorballShare = -1;  // [0,1] reported share of the look carried by mirrorball scatter
    double rotationShare = -1;  // [0,1] share of this moment reported with the mirrorball rotating
};

struct MirrorballVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double overheadCap = 1.0;
    double audienceCap = 1.0;
    double contrastCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1;  // -1 = no mirrorball strobe cap
};

// Pure mirrorball arithmetic for one report (no state).
MirrorballVerdict mirrorballVerdict(const MirrorballInput& in, const MirrorballConfig& cfg = {});

struct MirrorballState {
    double observedSec = 0;
    double mirrorballSec = 0;
    double severeSec = 0;
    double peakMirrorballShare = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class MirrorballGuard {
public:
    explicit MirrorballGuard(MirrorballConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : MirrorballConfig{}) {}
    const MirrorballConfig& config() const { return cfg_; }
    MirrorballState state() const;
    struct Guarded {
        d2::Intent intent;
        MirrorballVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const MirrorballInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    MirrorballState observe(d3::Situation19 kind, double dtSec,
                     const MirrorballInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<MirrorballGuard> parse(const std::string& text,
                                         MirrorballConfig cfg = {},
                                         std::string* err = nullptr);
private:
    MirrorballConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    MirrorballState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director18
