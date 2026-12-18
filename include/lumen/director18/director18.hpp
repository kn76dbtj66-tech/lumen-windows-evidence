#pragma once
// Umbrella header + composed director18 pipeline (AI suggest /
// preview / apply-as-virtual-intent hook):
//   director17 preview (surtitle / pit / wristband / followspot)
//   -> scrim guard (scrim reliance / reveal share)
//   -> practical guard (practical share / flicker share)
//   -> mirrorball guard (scatter share / rotation share)
//   -> footlight guard (footlight share / apron share)
//   -> observe granted look (all four ledgers).
// Dry run only: a "granted" decision is granted to the *virtual*
// output (visualizer / channel monitor). Nothing is output anywhere,
// no scrim revealed through, no practical switched, no mirrorball
// spun or lit and no footlight raised, and no output-enable path
// exists in this module. Camera optional throughout: every
// director18 fact is caller-reported or unknown, never sensed. The
// final intent never exceeds director17's final intent in
// intensity, strobe, movement speed/amplitude, any zone weight,
// saturation, contrast, beamSpread or transitionSec. Emergency and
// operator blackout pass through untouched, house is never dimmed.
#include "lumen/director18/footlight.hpp"
#include "lumen/director18/mirrorball.hpp"
#include "lumen/director18/practical.hpp"
#include "lumen/director18/scrim.hpp"

namespace lumen::director18 {

struct Director18Config {
    d17::Director17Config director17;
    ScrimConfig scrim;
    PracticalConfig practical;
    MirrorballConfig mirrorball;
    FootlightConfig footlight;
    bool enableScrim = true;
    bool enablePractical = true;
    bool enableMirrorball = true;
    bool enableFootlight = true;
    bool valid(std::string* err = nullptr) const;
};

// Per-tick director18 extras. input17 carries surtitle/pit/
// wristband/followspot plus (through it) phoneglow/signer/aerial/
// revolve, vibration/humidity/screen/wardrobe, minors/reflectance/
// particulate/wildlife, egress/heat/floor/acoustic, spill/crowd/
// sfx/glare, weather/capture/supply/changeover, minute-of-day /
// ambient / haze refill / holdSec; holdSec also drives the
// director18 ledgers (< 0 derives dt from elapsed time, first
// tick 0). scrim/practical/mirrorball/footlight are caller-reported
// facts for this tick; their defaults are "unknown", which every
// stage labels and tightens nothing for. No camera is required.
struct Input18 {
    d17::Input17 input17;
    ScrimInput scrim;
    PracticalInput practical;
    MirrorballInput mirrorball;
    FootlightInput footlight;
};

struct Preview18 {
    d17::Preview17 base;  // director17 result, untouched
    ScrimState scrim;  // after observing this tick
    PracticalState practical;
    MirrorballState mirrorball;
    FootlightState footlight;
    d2::Intent finalIntent;  // after director18 tightening
    std::vector<std::string> codes;  // every director18 change
    std::string explanation;
    bool grantedVirtual() const { return base.grantedVirtual(); }
};

class Director18 {
public:
    explicit Director18(Director18Config cfg = {});
    const Director18Config& config() const { return cfg_; }
    d17::Director17& director17() { return dir17_; }
    const ScrimGuard& scrim() const { return scrim_; }
    const PracticalGuard& practical() const { return practical_; }
    const MirrorballGuard& mirrorball() const { return mirrorball_; }
    const FootlightGuard& footlight() const { return footlight_; }

    // Running order / teach / venue / recovery / rig health / crew
    // phase, forwarded to director17 (and through it to earlier
    // waves).
    bool setPlan(std::vector<d8::PlanCue> cues,
                 std::vector<std::string>* errors = nullptr) {
        return dir17_.setPlan(std::move(cues), errors);
    }
    void clearPlan() { dir17_.clearPlan(); }
    bool teach(d3::Situation19 kind, d7::TeachVerdict verdict,
               std::int64_t nowMs, double magnitude = 1.0) {
        return dir17_.teach(kind, verdict, nowMs, magnitude);
    }
    void setVenue(d9::VenueKind9 v) { dir17_.setVenue(v); }
    bool clearRecovery(std::int64_t nowMs, bool operatorConfirmed) {
        return dir17_.clearRecovery(nowMs, operatorConfirmed);
    }
    bool setZoneHealth(std::vector<d10::ZoneHealth> zones,
                       std::vector<std::string>* errors = nullptr) {
        return dir17_.setZoneHealth(std::move(zones), errors);
    }
    void clearZoneHealth() { dir17_.clearZoneHealth(); }
    bool setChangeoverPhase(d11::ChangeoverPhase p) {
        return dir17_.setChangeoverPhase(p);
    }

    Preview18 preview(const d2::Situation& s, const d3::Signals3& sig,
                      const d2::TasteProfile& taste,
                      const d2::OperatorState& op, std::int64_t nowMs,
                      double songProgress = -1, double showProgress = -1,
                      const d5::SpatialInput& spatial = {},
                      const Input18& input = {});

    void reset();  // director17 + scrim/practical/mirrorball/
                   // footlight ledgers + clock cleared; capture/
                   // curfew config, rig-health table, plan, teach
                   // calibration, crew phase handling and any
                   // severe recovery latch survive via director17
                   // (rig facts, not per-show state)
private:
    Director18Config cfg_;
    d17::Director17 dir17_;
    ScrimGuard scrim_;
    PracticalGuard practical_;
    MirrorballGuard mirrorball_;
    FootlightGuard footlight_;
    std::int64_t lastNowMs_ = -1;
};

// Coverage self-report: one line per director18 stage with limits.
std::string coverageReport18();

} // namespace lumen::director18
