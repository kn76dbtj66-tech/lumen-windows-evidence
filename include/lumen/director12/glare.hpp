#pragma once
// Performer eye-line / glare policy: director11's capture guard
// protects the camera's view of the performer; nothing protected
// the performer's view of the rig. Front light thrown at a shallow
// angle sits in the eye line, and a followspot already on the
// performer makes extra front wash pure glare. GlareGuard is
// parametric house policy over caller-reported geometry (no sensor
// is read, NOT an eye-safety assessment): as the front-throw angle
// shallows, front/overhead zone weights and movement amplitude cap
// on a ramp, a followspot tightens the front cap further, and
// shallow-angle strobe is removed while someone is speaking or
// soloing. Master intensity is never dimmed here — glare is a
// geometry problem, answered with geometry caps. Unknown geometry
// is labelled and tightens nothing.
#include "lumen/director12/spill.hpp"
#include <optional>

namespace lumen::director12 {

struct GlareConfig {
    double softAngleDeg = 25.0;  // below: glare caps begin
    double hardAngleDeg = 10.0;  // at/below: hard caps + strobe rule
    double frontCapHard = 0.25;
    double overheadCapHard = 0.35;
    double amplitudeCapHard = 0.30;
    double followspotFrontFactor = 0.60;  // extra front-cap multiplier
    double maxDtSec = 60.0;              // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported eye-line geometry. known=false (or a non-finite /
// out-of-[0,90] angle) means no geometry facts: labelled, nothing
// tightened. followspotOn alone, without a known angle, tightens
// nothing — the angle is the measurement.
struct GlareInput {
    bool known = false;
    double frontAngleDeg = 45.0;  // front throw vs eye line, [0,90]
    bool followspotOn = false;
};

struct GlareVerdict {
    bool known = false;
    bool glare = false;       // angle < softAngleDeg
    bool severeGlare = false; // angle <= hardAngleDeg
    double severity = 0;      // 0 at soft .. 1 at/below hard
    double frontCap = 1.0;
    double overheadCap = 1.0;
    double amplitudeCap = 1.0;
};

// Pure glare arithmetic for one report (no state).
GlareVerdict glareVerdict(const GlareInput& in,
                          const GlareConfig& cfg = {});

struct GlareState {
    double observedSec = 0;
    double glareSec = 0;
    double severeSec = 0;
    double minAngleDeg = -1;  // -1 = never reported
    std::vector<std::string> codes;
};

class GlareGuard {
public:
    explicit GlareGuard(GlareConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : GlareConfig{}) {}
    const GlareConfig& config() const { return cfg_; }
    GlareState state() const;
    struct Guarded {
        d2::Intent intent;
        GlareVerdict verdict;
        std::vector<std::string> codes;
    };
    // Pure gate against one geometry report (does not observe).
    // Emergency exact (verdict still honest); house never dimmed
    // (severe Speech/Solo strobe removal still binds); blackout
    // held. Master intensity/saturation/contrast are never touched.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const GlareInput& in) const;
    // Ledger over a granted look under the reported geometry.
    // Emergency time is not counted; dt clamped, invalid ignored.
    GlareState observe(d3::Situation19 kind, double dtSec,
                       const GlareInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<GlareGuard> parse(const std::string& text,
                                           GlareConfig cfg = {},
                                           std::string* err = nullptr);
private:
    GlareConfig cfg_;
    double observedSec_ = 0, glareSec_ = 0, severeSec_ = 0;
    double minAngleDeg_ = -1;
    GlareState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director12
