#pragma once
// LUMEN director17 -- Surtitle / caption-text prominence policy.
// Director16 asked who and what else is moving in the frame;
// director17 asks who else is carrying the show's light, text and
// music: surtitle text, the orchestra pit, audience wristbands and
// the followspot. SurtitleGuard is parametric house policy over
// caller-reported facts (no sensor, meter, camera, survey or fixture
// is read, and no camera is required -- the report may come from the
// show caller or stay unknown):
// as the reported prominence of the surtitle or caption text climbs,
// overhead and back wash, contrast and movement cap on a ramp so
// nothing sweeps, flashes or saturates across text the audience is
// trying to read, flashing is capped when the text is central, and
// master intensity derates mildly with a speech floor. A reported
// audience-reading share adds severity only alongside a non-zero
// prominence report. Unknown prominence is labelled, tightens nothing;
// reading share alone is not a measurement. Tighten-only means this
// stage never raises light on the text surface -- that demand stays
// with the operator upstream. This is NOT an accessibility,
// translation or caption-quality certification and nothing here
// writes, translates, times or displays any text.
// Demo / virtual only: intents are data for the visualizer and
// channel monitor -- no DMX, network or hardware output, and no
// output-enable path exists here. Every director17 stage only
// tightens what director16 granted. Emergency passes through
// exactly; house is never dimmed (strobe rules still bind); a
// blackout is held.
#include "lumen/director16/director16.hpp"
#include <optional>

namespace lumen::director17 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d5 = lumen::director5;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;
namespace d10 = lumen::director10;
namespace d11 = lumen::director11;
namespace d16 = lumen::director16;

struct SurtitleConfig {
    double soft = 0.1;  // primary report: caps begin
    double hard = 0.6;  // at/above: hard caps
    double factorHard = 0.93;  // intensity factor when hard
    double speechFactorFloor = 0.97;
    double overheadCapHard = 0.2;
    double backCapHard = 0.3;
    double contrastCapHard = 0.5;
    double movementCapHard = 0.4;
    double strobeCapHardHz = 1.0;  // flashing cap when hard
    double modifierBoost = 0.3;  // max severity added by modifier
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only. Camera optional:
// nothing here reads one.
struct SurtitleInput {
    double surtitleProminence = -1;  // [0,1] reported prominence of the surtitle/caption text in this moment
    double readingShare = -1;  // [0,1] share of audience reported reading the text
};

struct SurtitleVerdict {
    bool known = false;
    bool active = false;  // severity > 0
    bool severe = false;  // severity reached 1
    bool modifierApplied = false;  // modifier added severity
    double severity = 0;  // 0 .. 1
    double factor = 1.0;  // intensity factor
    double overheadCap = 1.0;
    double backCap = 1.0;
    double contrastCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1;  // -1 = no surtitle strobe cap
};

// Pure surtitle arithmetic for one report (no state).
SurtitleVerdict surtitleVerdict(const SurtitleInput& in, const SurtitleConfig& cfg = {});

struct SurtitleState {
    double observedSec = 0;
    double surtitleSec = 0;
    double severeSec = 0;
    double peakSurtitleProminence = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class SurtitleGuard {
public:
    explicit SurtitleGuard(SurtitleConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : SurtitleConfig{}) {}
    const SurtitleConfig& config() const { return cfg_; }
    SurtitleState state() const;
    struct Guarded {
        d2::Intent intent;
        SurtitleVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const SurtitleInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    SurtitleState observe(d3::Situation19 kind, double dtSec,
                     const SurtitleInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<SurtitleGuard> parse(const std::string& text,
                                         SurtitleConfig cfg = {},
                                         std::string* err = nullptr);
private:
    SurtitleConfig cfg_;
    double observedSec_ = 0;
    double activeSec_ = 0, severeSec_ = 0, peak_ = -1;
    SurtitleState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director17
