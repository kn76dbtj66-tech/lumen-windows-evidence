#pragma once
// LUMEN director14 -- Set/scenery reflectance (blowout) policy.
// A white or glossy set returns the look to the room and to any
// camera: front/center washes blow out, contrast collapses and
// saturated colour bounces everywhere. ReflectanceGuard is
// parametric house policy over a caller-reported set reflectance
// (no meter or camera is read and this is NOT a photometric
// assessment): as effective reflectance climbs (a reported glossy
// share adds to it), front/center zones, contrast, saturation and
// beam spread cap on a ramp, master intensity derates with a
// speech floor, and flashing is capped on a severe set. Unknown
// reflectance is labelled, tightens nothing; gloss alone, without
// a reflectance, is not a measurement.
// Demo / virtual only: intents are data for the visualizer and
// channel monitor -- no DMX, network or hardware output, and no
// output-enable path exists here. Every director14 stage only
// tightens what director13 granted. Emergency passes through
// exactly; house is never dimmed (strobe rules still bind); a
// blackout is held.
#include "lumen/director13/director13.hpp"
#include <optional>

namespace lumen::director14 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d5 = lumen::director5;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;
namespace d10 = lumen::director10;
namespace d11 = lumen::director11;
namespace d13 = lumen::director13;

struct ReflectanceConfig {
    double reflectSoft = 0.55;  // effective reflectance: caps begin
    double reflectHard = 0.85;  // at/above: hard caps + strobe cap
    double glossyBoost = 0.15;  // added at glossy share 1
    double factorHard = 0.75;  // intensity factor when hard
    double speechFactorFloor = 0.90;
    double frontCapHard = 0.30;
    double centerCapHard = 0.35;
    double contrastCapHard = 0.45;
    double saturationCapHard = 0.60;
    double beamSpreadCapHard = 0.40;  // wide wash bounces most
    double strobeCapHardHz = 2.0;  // flashing cap when hard
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only.
struct ReflectanceInput {
    double reflectance = -1;  // [0,1] caller-reported set reflectance
    double glossyShare = -1;  // [0,1] glossy share of the set
};

struct ReflectanceVerdict {
    bool known = false;
    bool brightSet = false;  // severity > 0
    bool severe = false;  // effective >= reflectHard
    double effectiveReflectance = 0;  // reflectance + gloss addition
    double severity = 0;  // 0 .. 1
    double factor = 1.0;
    double frontCap = 1.0;
    double centerCap = 1.0;
    double contrastCap = 1.0;
    double saturationCap = 1.0;
    double beamSpreadCap = 1.0;
    double strobeCapHz = -1;  // -1 = no reflectance strobe cap
};

// Pure reflectance arithmetic for one report (no state).
ReflectanceVerdict reflectanceVerdict(const ReflectanceInput& in, const ReflectanceConfig& cfg = {});

struct ReflectanceState {
    double observedSec = 0;
    double brightSec = 0;
    double severeSec = 0;
    double peakEffectiveReflectance = -1 /* -1 = never reported */;
    std::vector<std::string> codes;
};

class ReflectanceGuard {
public:
    explicit ReflectanceGuard(ReflectanceConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : ReflectanceConfig{}) {}
    const ReflectanceConfig& config() const { return cfg_; }
    ReflectanceState state() const;
    struct Guarded {
        d2::Intent intent;
        ReflectanceVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const ReflectanceInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    ReflectanceState observe(d3::Situation19 kind, double dtSec,
                     const ReflectanceInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<ReflectanceGuard> parse(const std::string& text,
                                         ReflectanceConfig cfg = {},
                                         std::string* err = nullptr);
private:
    ReflectanceConfig cfg_;
    double observedSec_ = 0;
    double brightSec_ = 0, severeSec_ = 0, peakEffectiveReflectance_ = -1 /* -1 = never reported */;
    ReflectanceState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director14
