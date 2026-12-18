#pragma once
// LUMEN director19 -- Gobo pattern/texture policy.
// Director18 asked what in the set itself is carrying or scattering
// the light (scrim, practicals, mirrorball, footlights); director19
// asks what is shaping the beam itself: gobo texture, blacklight
// fluorescence, audience blinders and searchlight beams. GoboGuard
// is parametric house policy over caller-reported facts (no sensor,
// meter, camera, survey or fixture is read, and no camera is
// required -- the report may come from the show caller or stay
// unknown): as the reported share of the look carried by gobo
// pattern climbs, center and floor wash, contrast and movement cap
// on a ramp so flat wash does not erase the texture the look is
// built on, flashing is capped when pattern dominates, and master
// intensity derates mildly with a speech floor. A reported animated
// (rotating/indexing breakup) share adds severity only alongside a
// non-zero gobo share. Unknown primary report is labelled,
// tightens nothing; the modifier alone is not a measurement.
// Tighten-only means this stage never inserts, rotates or raises
// any gobo -- that demand stays with the operator upstream. This is
// NOT a fixture, optics or pattern certification and nothing here
// moves any gobo wheel.
// Demo / virtual only: intents are data for the visualizer and
// channel monitor -- no DMX, network or hardware output, and no
// output-enable path exists here. Every director19 stage only
// tightens what director18 granted. Emergency passes through
// exactly; house is never dimmed (strobe rules still bind); a
// blackout is held.
#include "lumen/director18/director18.hpp"
#include <optional>

namespace lumen::director19 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d5 = lumen::director5;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;
namespace d10 = lumen::director10;
namespace d11 = lumen::director11;
namespace d18 = lumen::director18;

struct GoboConfig {
    double soft = 0.15;  // primary report: caps begin
    double hard = 0.7;  // at/above: hard caps
    double factorHard = 0.93;  // intensity factor when hard
    double speechFactorFloor = 0.97;
    double centerCapHard = 0.35;
    double floorCapHard = 0.3;
    double contrastCapHard = 0.55;
    double movementCapHard = 0.4;
    double strobeCapHardHz = 1.5;  // flashing cap when hard
    double modifierBoost = 0.25;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only. Camera optional:
// nothing here reads one.
struct GoboInput {
    double goboShare = -1;  // [0,1] reported share of the look carried by gobo pattern/texture
    double animatedShare = -1;  // [0,1] share of the gobo look reported animated (rotating/indexing breakup) this moment
};

struct GoboVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double centerCap = 1.0;
    double floorCap = 1.0;
    double contrastCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1;  // -1 = no gobo strobe cap
};

// Pure gobo arithmetic for one report (no state).
GoboVerdict goboVerdict(const GoboInput& in, const GoboConfig& cfg = {});

struct GoboState {
    double observedSec = 0;
    double goboSec = 0;
    double severeSec = 0;
    double peakGoboShare = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class GoboGuard {
public:
    explicit GoboGuard(GoboConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : GoboConfig{}) {}
    const GoboConfig& config() const { return cfg_; }
    GoboState state() const;
    struct Guarded {
        d2::Intent intent;
        GoboVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const GoboInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    GoboState observe(d3::Situation19 kind, double dtSec,
                     const GoboInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<GoboGuard> parse(const std::string& text,
                                         GoboConfig cfg = {},
                                         std::string* err = nullptr);
private:
    GoboConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    GoboState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director19
