#pragma once
// LUMEN director13 — depth wave over director12 (spill / crowd /
// sfx / glare). Director12 asked who else the look reaches;
// director13 asks what else shares the room: the way out (egress),
// the air the audience breathes (heat), the floor performers move
// on (floor) and the sound leaving the building (acoustic).
//
// HONESTY / SAFETY: deterministic rule logic, NOT a trained model,
// NOT an egress, heat-health, slip-resistance or acoustic
// certification — every number is a parametric house-policy estimate
// over caller-supplied inputs; no sensor, meter, counter or fixture
// is read, and nothing here opens a door, cools a room, dries a
// floor or turns a PA down. Demo / virtual only: intents are data
// for the visualizer and channel monitor — no DMX, network or
// hardware output, and no output-enable path exists here. Every
// director13 stage only tightens what director12 granted (intensity
// / strobe / movement speed+amplitude / zone weights / saturation /
// contrast / beamSpread never rise; transitionSec never grows).
// Emergency passes through exactly; house is never dimmed (strobe
// rules still bind); a blackout is held; unmet demand is recorded,
// never invented as a raise.
#include "lumen/director12/director12.hpp"
#include <optional>

namespace lumen::director13 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d5 = lumen::director5;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;
namespace d10 = lumen::director10;
namespace d11 = lumen::director11;
namespace d12 = lumen::director12;

// --- Egress routes --------------------------------------------------------
// Director12's crowd guard knows how tightly people are packed; it
// does not know whether they can leave. EgressGuard is parametric
// house policy over caller-reported route facts (no door switch or
// counter is read and this is NOT an egress assessment): as the
// clear fraction of exit routes falls, aisles obstruct or exits are
// reported blocked, the audience/floor washes that compete with exit
// signage, movement and saturation cap on a ramp, and strobe is
// removed when routes are severe. Master intensity is never dimmed
// here — legibility of the way out is not served by a darker room.
// If the granted house weight is below the wayfinding floor while
// routes are constricted, the shortfall is labelled as unmet demand,
// never raised. Unknown route facts are labelled, tighten nothing.
struct EgressConfig {
    double clearSoft = 0.85;   // below: egress caps begin
    double clearHard = 0.50;   // at/below: hard caps + strobe removal
    double aisleSoft = 0.30;   // obstruction fraction: caps begin
    double aisleHard = 0.75;   // at/above: hard caps
    double audienceCapHard = 0.15;
    double floorCapHard = 0.20;
    double movementCapHard = 0.30;    // speed and amplitude
    double saturationCapHard = 0.45;  // signage stays legible
    double houseWayfindingFloor = 0.40;  // shortfall label threshold
    double maxDtSec = 60.0;           // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported route facts; a field < 0 (or non-finite / out of
// range) means "not reported" for that channel only. blockedExits
// is a count of exits reported blocked/unusable, not a sensor read.
struct EgressInput {
    double exitClearFraction = -1;  // [0,1] share of routes clear
    int blockedExits = -1;          // >= 0 when reported
    double aisleObstruction = -1;   // [0,1] aisle blockage share
};

struct EgressVerdict {
    bool known = false;
    bool constricted = false;  // pressure > 0
    bool severe = false;       // hard channel reached: strobe removed
    double pressure = 0;       // 0 clear .. 1 hard (max channel)
    double audienceCap = 1.0;
    double floorCap = 1.0;
    double movementCap = 1.0;
    double saturationCap = 1.0;
};

// Pure egress arithmetic for one report (no state).
EgressVerdict egressVerdict(const EgressInput& in,
                            const EgressConfig& cfg = {});

struct EgressState {
    double observedSec = 0;
    double constrictedSec = 0;
    double severeSec = 0;
    double minClearFraction = -1;  // -1 = never reported
    int peakBlockedExits = 0;
    std::vector<std::string> codes;
};

class EgressGuard {
public:
    explicit EgressGuard(EgressConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : EgressConfig{}) {}
    const EgressConfig& config() const { return cfg_; }
    EgressState state() const;
    struct Guarded {
        d2::Intent intent;
        EgressVerdict verdict;
        bool unmetWayfinding = false;
        std::vector<std::string> codes;
    };
    // Pure gate against one route report (does not observe).
    // Emergency exact (verdict still honest); house never dimmed
    // (severe strobe removal still binds, shortfall labelled);
    // blackout held, shortfall labelled when constricted. Master
    // intensity is never touched.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const EgressInput& in) const;
    // Ledger over a granted look under the reported routes.
    // Emergency time is not counted; dt clamped, invalid ignored.
    EgressState observe(d3::Situation19 kind, double dtSec,
                        const EgressInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<EgressGuard> parse(const std::string& text,
                                            EgressConfig cfg = {},
                                            std::string* err = nullptr);
private:
    EgressConfig cfg_;
    double observedSec_ = 0, constrictedSec_ = 0, severeSec_ = 0;
    double minClearFraction_ = -1;
    int peakBlockedExits_ = 0;
    EgressState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director13
