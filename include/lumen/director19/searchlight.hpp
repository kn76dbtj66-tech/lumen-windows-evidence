#pragma once
// LUMEN director19 -- Searchlight beam policy.
// Director18 asked what in the set itself is carrying or scattering
// the light; director19 asks what is shaping the beam itself: gobo
// texture, blacklight fluorescence, audience blinders and
// searchlight beams. SearchlightGuard is parametric house policy
// over caller-reported facts (no sensor, meter, camera, survey or
// fixture is read, and no camera is required -- the report may come
// from the show caller or stay unknown): as the reported share of
// the look carried by searchlight/long-throw beams climbs, overhead
// and audience wash, contrast and movement cap on a ramp so the rig
// does not compete with or multiply the long beams, flashing is
// capped when they dominate, and master intensity derates with a
// speech floor. A reported sweeping share adds severity only
// alongside a non-zero searchlight share. (Aerial in director16 is
// flown performers/scenery, not beams; laser simulation/safety live
// outside the Director and are untouched here.) Unknown primary
// report is labelled, tightens nothing; the modifier alone is not a
// measurement. Tighten-only means this stage never aims, sweeps or
// raises any searchlight -- that demand stays with the operator
// upstream. This is NOT an aviation, sky-beam or exposure
// certification and nothing here lights any searchlight.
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

struct SearchlightConfig {
    double soft = 0.15;  // primary report: caps begin
    double hard = 0.65;  // at/above: hard caps
    double factorHard = 0.9;  // intensity factor when hard
    double speechFactorFloor = 0.96;
    double overheadCapHard = 0.3;
    double audienceCapHard = 0.3;
    double contrastCapHard = 0.5;
    double movementCapHard = 0.35;
    double strobeCapHardHz = 1.0;  // flashing cap when hard
    double modifierBoost = 0.25;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only. Camera optional:
// nothing here reads one.
struct SearchlightInput {
    double searchlightShare = -1;  // [0,1] reported share of the look carried by searchlight/long-throw beams
    double sweepShare = -1;  // [0,1] share of the searchlight look reported sweeping this moment
};

struct SearchlightVerdict {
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
    double strobeCapHz = -1;  // -1 = no searchlight strobe cap
};

// Pure searchlight arithmetic for one report (no state).
SearchlightVerdict searchlightVerdict(const SearchlightInput& in, const SearchlightConfig& cfg = {});

struct SearchlightState {
    double observedSec = 0;
    double searchlightSec = 0;
    double severeSec = 0;
    double peakSearchlightShare = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class SearchlightGuard {
public:
    explicit SearchlightGuard(SearchlightConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : SearchlightConfig{}) {}
    const SearchlightConfig& config() const { return cfg_; }
    SearchlightState state() const;
    struct Guarded {
        d2::Intent intent;
        SearchlightVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const SearchlightInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    SearchlightState observe(d3::Situation19 kind, double dtSec,
                     const SearchlightInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<SearchlightGuard> parse(const std::string& text,
                                         SearchlightConfig cfg = {},
                                         std::string* err = nullptr);
private:
    SearchlightConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    SearchlightState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director19
