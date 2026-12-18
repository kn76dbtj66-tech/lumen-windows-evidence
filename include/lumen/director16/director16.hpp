#pragma once
// Umbrella header + composed director16 pipeline (AI suggest /
// preview / apply-as-virtual-intent hook):
//   director15 preview (vibration / humidity / screen / wardrobe)
//   -> phone-glow guard (lit-phone share / raised share)
//   -> signer guard (interpreter prominence / reliance share)
//   -> aerial guard (airborne share / height share)
//   -> revolve guard (revolve rpm / rider share)
//   -> observe granted look (all four ledgers).
// Dry run only: a "granted" decision is granted to the *virtual*
// output (visualizer / channel monitor). Nothing is output anywhere,
// no phone is counted, no interpreter lit, nobody flown and no
// revolve turned, and no output-enable path exists in this module.
// Camera optional throughout: every director16 fact is
// caller-reported or unknown, never sensed. The final intent never
// exceeds director15's final intent in intensity, strobe, movement
// speed/amplitude, any zone weight, saturation, contrast,
// beamSpread or transitionSec. Emergency and operator blackout pass
// through untouched, house is never dimmed.
#include "lumen/director16/aerial.hpp"
#include "lumen/director16/phoneglow.hpp"
#include "lumen/director16/revolve.hpp"
#include "lumen/director16/signer.hpp"

namespace lumen::director16 {

struct Director16Config {
    d15::Director15Config director15;
    PhoneglowConfig phoneglow;
    SignerConfig signer;
    AerialConfig aerial;
    RevolveConfig revolve;
    bool enablePhoneglow = true;
    bool enableSigner = true;
    bool enableAerial = true;
    bool enableRevolve = true;
    bool valid(std::string* err = nullptr) const;
};

// Per-tick director16 extras. input15 carries vibration/humidity/
// screen/wardrobe plus (through it) minors/reflectance/particulate/
// wildlife, egress/heat/floor/acoustic, spill/crowd/sfx/glare,
// weather/capture/supply/changeover, minute-of-day / ambient / haze
// refill / holdSec; holdSec also drives the director16 ledgers
// (< 0 derives dt from elapsed time, first tick 0).
// phoneglow/signer/aerial/revolve are caller-reported facts for
// this tick; their defaults are "unknown", which every stage labels
// and tightens nothing for. No camera is required to report them.
struct Input16 {
    d15::Input15 input15;
    PhoneglowInput phoneglow;
    SignerInput signer;
    AerialInput aerial;
    RevolveInput revolve;
};

struct Preview16 {
    d15::Preview15 base;  // director15 result, untouched
    PhoneglowState phoneglow;  // after observing this tick
    SignerState signer;
    AerialState aerial;
    RevolveState revolve;
    d2::Intent finalIntent;  // after director16 tightening
    std::vector<std::string> codes;  // every director16 change
    std::string explanation;
    bool grantedVirtual() const { return base.grantedVirtual(); }
};

class Director16 {
public:
    explicit Director16(Director16Config cfg = {});
    const Director16Config& config() const { return cfg_; }
    d15::Director15& director15() { return dir15_; }
    const PhoneglowGuard& phoneglow() const { return phoneglow_; }
    const SignerGuard& signer() const { return signer_; }
    const AerialGuard& aerial() const { return aerial_; }
    const RevolveGuard& revolve() const { return revolve_; }

    // Running order / teach / venue / recovery / rig health / crew
    // phase, forwarded to director15 (and through it to earlier
    // waves).
    bool setPlan(std::vector<d8::PlanCue> cues,
                 std::vector<std::string>* errors = nullptr) {
        return dir15_.setPlan(std::move(cues), errors);
    }
    void clearPlan() { dir15_.clearPlan(); }
    bool teach(d3::Situation19 kind, d7::TeachVerdict verdict,
               std::int64_t nowMs, double magnitude = 1.0) {
        return dir15_.teach(kind, verdict, nowMs, magnitude);
    }
    void setVenue(d9::VenueKind9 v) { dir15_.setVenue(v); }
    bool clearRecovery(std::int64_t nowMs, bool operatorConfirmed) {
        return dir15_.clearRecovery(nowMs, operatorConfirmed);
    }
    bool setZoneHealth(std::vector<d10::ZoneHealth> zones,
                       std::vector<std::string>* errors = nullptr) {
        return dir15_.setZoneHealth(std::move(zones), errors);
    }
    void clearZoneHealth() { dir15_.clearZoneHealth(); }
    bool setChangeoverPhase(d11::ChangeoverPhase p) {
        return dir15_.setChangeoverPhase(p);
    }

    Preview16 preview(const d2::Situation& s, const d3::Signals3& sig,
                      const d2::TasteProfile& taste,
                      const d2::OperatorState& op, std::int64_t nowMs,
                      double songProgress = -1, double showProgress = -1,
                      const d5::SpatialInput& spatial = {},
                      const Input16& input = {});

    void reset();  // director15 + phoneglow/signer/aerial/revolve
                   // ledgers + clock cleared; capture/curfew
                   // config, rig-health table, plan, teach
                   // calibration, crew phase handling and any
                   // severe recovery latch survive via director15
                   // (rig facts, not per-show state)
private:
    Director16Config cfg_;
    d15::Director15 dir15_;
    PhoneglowGuard phoneglow_;
    SignerGuard signer_;
    AerialGuard aerial_;
    RevolveGuard revolve_;
    std::int64_t lastNowMs_ = -1;
};

// Coverage self-report: one line per director16 stage with limits.
std::string coverageReport16();

} // namespace lumen::director16
