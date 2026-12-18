#pragma once
// LUMEN director18 -- Footlight policy.
// Director17 asked who else is carrying the show's light, text and
// music; director18 asks what in the set itself is carrying or
// scattering it: the scrim reveal, on-set practicals, mirrorball
// scatter and the footlight row. FootlightGuard is parametric house
// policy over caller-reported facts (no sensor, meter, camera,
// survey or fixture is read, and no camera is required -- the
// report may come from the show caller or stay unknown):
// as the reported share of the look carried by the footlight row
// climbs, front and floor wash, contrast and movement cap on a ramp so
// low front light is not doubled into flat uplight glare, flashing is
// capped when the row dominates, and master intensity derates mildly
// with a high speech floor. A reported apron-edge performer share adds
// severity only alongside a non-zero footlight share.
// Unknown primary report is labelled, tightens nothing; the
// modifier alone is not a measurement. Tighten-only means this
// stage never raises the footlight row -- that demand stays with the operator upstream. This is NOT a stage-edge, electrical or performer-welfare certification and nothing here lights any footlight.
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

struct FootlightConfig {
    double soft = 0.2;  // primary report: caps begin
    double hard = 0.75;  // at/above: hard caps
    double factorHard = 0.93;  // intensity factor when hard
    double speechFactorFloor = 0.98;
    double frontCapHard = 0.3;
    double floorCapHard = 0.25;
    double contrastCapHard = 0.5;
    double movementCapHard = 0.4;
    double strobeCapHardHz = 1.5;  // flashing cap when hard
    double modifierBoost = 0.2;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only. Camera optional:
// nothing here reads one.
struct FootlightInput {
    double footlightShare = -1;  // [0,1] reported share of the look carried by the footlight row
    double apronShare = -1;  // [0,1] share of performers reported downstage at the apron edge this moment
};

struct FootlightVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double frontCap = 1.0;
    double floorCap = 1.0;
    double contrastCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1;  // -1 = no footlight strobe cap
};

// Pure footlight arithmetic for one report (no state).
FootlightVerdict footlightVerdict(const FootlightInput& in, const FootlightConfig& cfg = {});

struct FootlightState {
    double observedSec = 0;
    double footlightSec = 0;
    double severeSec = 0;
    double peakFootlightShare = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class FootlightGuard {
public:
    explicit FootlightGuard(FootlightConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : FootlightConfig{}) {}
    const FootlightConfig& config() const { return cfg_; }
    FootlightState state() const;
    struct Guarded {
        d2::Intent intent;
        FootlightVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const FootlightInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    FootlightState observe(d3::Situation19 kind, double dtSec,
                     const FootlightInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<FootlightGuard> parse(const std::string& text,
                                         FootlightConfig cfg = {},
                                         std::string* err = nullptr);
private:
    FootlightConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    FootlightState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director18
