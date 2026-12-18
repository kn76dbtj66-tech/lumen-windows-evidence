#pragma once
// LUMEN director14 -- Wildlife sensitivity (non-human neighbours) policy.
// Director12's spill guard watches light reaching human
// neighbours; outdoors the neighbours may not be human.
// WildlifeGuard is parametric house policy over a caller-reported
// wildlife sensitivity and distance (no survey, sensor or species
// data is read and this is NOT an ecological assessment): as
// reported sensitivity climbs -- closer reported distance adds
// severity, except when sensitivity is reported as none --
// audience/back/overhead washes, saturation and movement cap on
// a ramp and strobe is removed when sensitivity is severe.
// Master intensity is never dimmed here. Unknown sensitivity is
// labelled, tightens nothing; a distance alone is not a
// measurement.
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

enum class WildlifeSensitivity { Unknown, None, Low, Moderate, High, Critical };
const char* toString(WildlifeSensitivity s);  // stable snake_case id
std::optional<WildlifeSensitivity> parseWildlifeSensitivity(const std::string& id);

struct WildlifeConfig {
    double severeSeverity = 0.85;  // at/above: strobe removed
    double distanceSoftM = 50.0;  // inside: distance adds severity
    double distanceHardM = 10.0;  // at/inside: full distance boost
    double distanceBoost = 0.30;  // max severity added by closeness
    double audienceCapHard = 0.15;
    double backCapHard = 0.20;
    double overheadCapHard = 0.25;
    double saturationCapHard = 0.40;
    double movementCapHard = 0.35;  // speed and amplitude
    double maxDtSec = 60.0;  // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported facts; a field < 0 (or non-finite / out of range)
// means "not reported" for that channel only.
struct WildlifeInput {
    WildlifeSensitivity sensitivity = WildlifeSensitivity::Unknown;  // caller-reported sensitivity
    double distanceM = -1;  // [0,100000] metres when reported
};

struct WildlifeVerdict {
    bool known = false;
    bool sensitive = false;  // severity > 0
    bool severe = false;  // severity >= severeSeverity
    double severity = 0;  // 0 .. 1
    double audienceCap = 1.0;
    double backCap = 1.0;
    double overheadCap = 1.0;
    double saturationCap = 1.0;
    double movementCap = 1.0;
    double strobeCapHz = -1;  // 0 when severe, else -1 = no cap
};

// Pure wildlife arithmetic for one report (no state).
WildlifeVerdict wildlifeVerdict(const WildlifeInput& in, const WildlifeConfig& cfg = {});

struct WildlifeState {
    double observedSec = 0;
    double sensitiveSec = 0;
    double severeSec = 0;
    double peakSeverity = -1 /* -1 = never reported */;
    double minDistanceM = -1 /* -1 = never reported */;
    std::vector<std::string> codes;
};

class WildlifeGuard {
public:
    explicit WildlifeGuard(WildlifeConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : WildlifeConfig{}) {}
    const WildlifeConfig& config() const { return cfg_; }
    WildlifeState state() const;
    struct Guarded {
        d2::Intent intent;
        WildlifeVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one report (does not observe). Emergency
    // exact (verdict still honest); house never dimmed (strobe cap
    // still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const WildlifeInput& in) const;
    // Ledger over a granted look under the reported facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    WildlifeState observe(d3::Situation19 kind, double dtSec,
                     const WildlifeInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<WildlifeGuard> parse(const std::string& text,
                                         WildlifeConfig cfg = {},
                                         std::string* err = nullptr);
private:
    WildlifeConfig cfg_;
    double observedSec_ = 0;
    double sensitiveSec_ = 0, severeSec_ = 0, peakSeverity_ = -1 /* -1 = never reported */, minDistanceM_ = -1 /* -1 = never reported */;
    WildlifeState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director14
