#pragma once
// LUMEN director12 — depth wave over director11 (weather / capture /
// supply / changeover). Director11 asked what sits outside the look;
// director12 asks who else the look reaches: neighbours beyond the
// fence (spill), the crowd inside it (crowd), stage effects sharing
// the air with the beams (sfx) and the performers looking into the
// front light (glare).
//
// HONESTY / SAFETY: deterministic rule logic, NOT a trained model,
// NOT a light-pollution, crowd-safety, pyrotechnic or eye-safety
// certification — every number is a parametric house-policy estimate
// over caller-supplied inputs; no sensor, meter, counter, effect
// controller or fixture is read, and sfx in particular never fires,
// arms or controls any effect. Demo / virtual only: intents are data
// for the visualizer and channel monitor — no DMX, network or
// hardware output, and no output-enable path exists here. Every
// director12 stage only tightens what director11 granted (intensity
// / strobe / movement speed+amplitude / zone weights / saturation /
// contrast / beamSpread never rise; transitionSec never grows).
// Emergency passes through exactly; house is never dimmed (strobe
// rules still bind); a blackout is held; unmet demand is recorded,
// never invented as a raise.
#include "lumen/director11/director11.hpp"
#include <optional>

namespace lumen::director12 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d5 = lumen::director5;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;
namespace d10 = lumen::director10;
namespace d11 = lumen::director11;

// --- Neighbour spill / light trespass ------------------------------------
// Director10's curfew knows *when* the night ends and director9's
// venue knows the room; neither knows how far the nearest window is.
// SpillGuard is parametric house policy over caller-reported receptor
// facts: as the nearest sensitive receptor gets closer, the zones
// that throw light outward (audience / back / overhead) and the beam
// spread are capped on a ramp, master intensity derates to a floor
// (speech keeps its floor, announcements stay legible), and flashing
// toward a near receptor is capped. A caller-reported upward-beam
// fraction (sky glow share) tightens overhead/beam further. Unknown
// receptor facts are labelled and tighten nothing.
enum class ReceptorKind {
    Unknown, Residence, Hospital, NatureReserve, Road
};
const char* toString(ReceptorKind r);  // stable snake_case id
std::optional<ReceptorKind> parseReceptorKind(const std::string& id);

struct SpillConfig {
    double farM = 300.0;        // at/above: no distance tightening
    double nearM = 50.0;        // at/below: hard caps reached
    double zoneCapNear = 0.10;  // audience/back/overhead cap at nearM
    double beamCapNear = 0.25;  // beamSpread cap at nearM
    double factorNear = 0.55;   // intensity factor at nearM
    double speechFactorFloor = 0.80;
    double strobeCapNearHz = 1.0;  // flashing cap at nearM
    double skyGlowAbove = 0.50;    // upward fraction: extra caps
    double skyGlowOverheadCap = 0.20;
    double skyGlowBeamCap = 0.35;
    double maxDtSec = 60.0;     // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported receptor facts; a field < 0 (or non-finite) means
// "not reported" for that channel only. kind=Unknown alone is not a
// measurement and tightens nothing by itself.
struct SpillInput {
    ReceptorKind kind = ReceptorKind::Unknown;
    double receptorDistanceM = -1;
    double upwardFraction = -1;  // [0,1] share of beams aimed up
};

struct SpillVerdict {
    bool known = false;       // distance or upward fraction reported
    bool near = false;        // distance < farM
    bool veryNear = false;    // distance <= nearM
    bool skyGlow = false;     // upwardFraction > skyGlowAbove
    double proximity = 0;     // 0 at farM .. 1 at/below nearM
    double factor = 1.0;      // intensity factor from distance
    double zoneCap = 1.0;     // outward-zone ceiling
    double beamCap = 1.0;     // beamSpread ceiling
    double strobeCapHz = -1;  // -1 = no spill strobe cap
};

// Pure spill arithmetic for one report (no state). Sensitive kinds
// (hospital / nature reserve) read the same distance as closer.
SpillVerdict spillVerdict(const SpillInput& in,
                          const SpillConfig& cfg = {});

struct SpillState {
    double observedSec = 0;
    double nearSec = 0;
    double veryNearSec = 0;
    double skyGlowSec = 0;
    double minDistanceM = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class SpillGuard {
public:
    explicit SpillGuard(SpillConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : SpillConfig{}) {}
    const SpillConfig& config() const { return cfg_; }
    SpillState state() const;
    struct Guarded {
        d2::Intent intent;
        SpillVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one spill report (does not observe).
    // Emergency exact (verdict still honest); house never dimmed
    // (near-receptor strobe cap still binds); blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const SpillInput& in) const;
    // Ledger over a granted look under the reported spill facts.
    // Emergency time is not counted; dt clamped, invalid ignored.
    SpillState observe(d3::Situation19 kind, double dtSec,
                       const SpillInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<SpillGuard> parse(const std::string& text,
                                           SpillConfig cfg = {},
                                           std::string* err = nullptr);
private:
    SpillConfig cfg_;
    double observedSec_ = 0, nearSec_ = 0, veryNearSec_ = 0;
    double skyGlowSec_ = 0, minDistanceM_ = -1;
    SpillState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director12
