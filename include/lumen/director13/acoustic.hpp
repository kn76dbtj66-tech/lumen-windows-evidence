#pragma once
// Boundary sound policy: director12's spill guard watches light
// leaving the venue; sound leaves too. AcousticGuard is parametric
// house policy over caller-reported boundary levels (no meter is
// read, nothing here turns a PA down, and this is NOT an acoustic
// or regulatory assessment): when the reported boundary SPL runs
// over the caller's limit, the visual energy that drives a crowd to
// shout and surge — strobe, movement, saturation, audience wash —
// caps on an excess ramp and master intensity derates mildly with a
// speech floor, so the look stops asking for volume the venue
// cannot spend. A bass-heavy report reads as worse at the same
// excess (bass carries). Unknown levels are labelled, tighten
// nothing; a limit alone, with no level, is not a measurement.
#include "lumen/director13/egress.hpp"
#include <optional>

namespace lumen::director13 {

struct AcousticConfig {
    double defaultLimitDb = 85.0;  // used when no limit reported
    double hardExcessDb = 6.0;     // excess at/above: hard caps
    double factorHard = 0.80;      // intensity factor at hard excess
    double speechFactorFloor = 0.95;
    double audienceCapHard = 0.30;
    double movementCapHard = 0.30;    // speed and amplitude
    double saturationCapHard = 0.50;
    double strobeCapHardHz = 1.0;
    double bassAbove = 0.70;          // bass share: extra severity
    double bassSeverityBoost = 0.15;
    double maxDtSec = 60.0;           // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported boundary facts; a field < 0 (or non-finite / out
// of range) means "not reported". limitDb is the caller's own
// boundary limit for this tick (licence, house rule, neighbour
// agreement — the guard does not know or judge its source).
struct AcousticInput {
    double boundarySplDb = -1;  // [0, 140] when reported
    double limitDb = -1;        // [0, 140] when reported
    double bassFraction = -1;   // [0,1] low-frequency share
};

struct AcousticVerdict {
    bool known = false;       // boundary level reported
    bool overLimit = false;   // excess > 0
    bool severe = false;      // excess >= hardExcessDb
    double excessDb = 0;      // boundary - limit (may be negative)
    double severity = 0;      // 0 at limit .. 1 at hard excess
    double factor = 1.0;      // intensity factor from severity
    double audienceCap = 1.0;
    double movementCap = 1.0;
    double saturationCap = 1.0;
    double strobeCapHz = -1;  // -1 = no acoustic strobe cap
};

// Pure acoustic arithmetic for one report (no state).
AcousticVerdict acousticVerdict(const AcousticInput& in,
                                const AcousticConfig& cfg = {});

struct AcousticState {
    double observedSec = 0;
    double overLimitSec = 0;
    double severeSec = 0;
    double peakExcessDb = -999;  // -999 = never reported
    double peakSplDb = -1;       // -1 = never reported
    std::vector<std::string> codes;
};

class AcousticGuard {
public:
    explicit AcousticGuard(AcousticConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : AcousticConfig{}) {}
    const AcousticConfig& config() const { return cfg_; }
    AcousticState state() const;
    struct Guarded {
        d2::Intent intent;
        AcousticVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one boundary report (does not observe).
    // Emergency exact (verdict still honest); house never dimmed
    // (over-limit strobe cap still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const AcousticInput& in) const;
    // Ledger over a granted look under the reported boundary.
    // Emergency time is not counted; dt clamped, invalid ignored.
    AcousticState observe(d3::Situation19 kind, double dtSec,
                          const AcousticInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<AcousticGuard> parse(
        const std::string& text, AcousticConfig cfg = {},
        std::string* err = nullptr);
private:
    AcousticConfig cfg_;
    double observedSec_ = 0, overLimitSec_ = 0, severeSec_ = 0;
    double peakExcessDb_ = -999, peakSplDb_ = -1;
    AcousticState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director13
