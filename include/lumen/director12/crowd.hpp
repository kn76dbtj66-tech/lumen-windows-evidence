#pragma once
// Crowd density policy: director8's access/fatigue know the audience
// as people with needs over a night; neither knows how tightly they
// are packed right now. CrowdGuard is parametric house policy over
// caller-reported occupancy/density (no counter is read and this is
// NOT a crowd-safety assessment): as the room fills, the audience
// wash and movement come down on a ramp, strobe is removed when the
// crowd is dense, master intensity derates mildly with a speech
// floor, and if the granted house weight is below the wayfinding
// floor while dense the shortfall is labelled as unmet demand —
// never raised. Unknown occupancy is labelled and tightens nothing.
#include "lumen/director12/spill.hpp"
#include <optional>

namespace lumen::director12 {

struct CrowdConfig {
    double busyOccupancy = 0.85;    // audience/movement caps begin
    double denseOccupancy = 0.98;   // strobe removal + hard caps
    double busyDensityPerM2 = 2.0;
    double denseDensityPerM2 = 3.5;
    double audienceCapDense = 0.10;
    double movementCapDense = 0.30;  // speed and amplitude
    double factorDense = 0.75;       // intensity factor when dense
    double speechFactorFloor = 0.90;
    double houseWayfindingFloor = 0.40;  // shortfall label threshold
    double maxDtSec = 60.0;          // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported crowd facts; a field < 0 (or non-finite) means
// "not reported". occupancyFraction may exceed 1 (over capacity is
// reported, not clamped away). seated=true relaxes the density
// channel only (seated density is not standing density); occupancy
// still binds.
struct CrowdInput {
    double occupancyFraction = -1;
    double densityPerM2 = -1;
    bool seated = false;
};

struct CrowdVerdict {
    bool known = false;
    bool busy = false;
    bool dense = false;
    bool overCapacity = false;  // occupancy > 1 or density > dense*1.5
    double pressure = 0;        // 0 at busy .. 1 at dense (max channel)
    double factor = 1.0;        // intensity factor from pressure
    double audienceCap = 1.0;
    double movementCap = 1.0;
};

// Pure crowd arithmetic for one report (no state).
CrowdVerdict crowdVerdict(const CrowdInput& in,
                          const CrowdConfig& cfg = {});

struct CrowdState {
    double observedSec = 0;
    double busySec = 0;
    double denseSec = 0;
    double peakOccupancy = 0;
    double peakDensityPerM2 = 0;
    std::vector<std::string> codes;
};

class CrowdGuard {
public:
    explicit CrowdGuard(CrowdConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : CrowdConfig{}) {}
    const CrowdConfig& config() const { return cfg_; }
    CrowdState state() const;
    struct Guarded {
        d2::Intent intent;
        CrowdVerdict verdict;
        bool unmetWayfinding = false;
        std::vector<std::string> codes;
    };
    // Pure gate against one crowd report (does not observe).
    // Emergency exact (verdict still honest); house never dimmed
    // (dense strobe removal still binds, shortfall labelled);
    // blackout held, shortfall labelled when dense.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const CrowdInput& in) const;
    // Ledger over a granted look under the reported crowd.
    // Emergency time is not counted; dt clamped, invalid ignored.
    CrowdState observe(d3::Situation19 kind, double dtSec,
                       const CrowdInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<CrowdGuard> parse(const std::string& text,
                                           CrowdConfig cfg = {},
                                           std::string* err = nullptr);
private:
    CrowdConfig cfg_;
    double observedSec_ = 0, busySec_ = 0, denseSec_ = 0;
    double peakOccupancy_ = 0, peakDensityPerM2_ = 0;
    CrowdState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director12
