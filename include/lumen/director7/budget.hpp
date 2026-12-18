#pragma once
// Show-long multi-resource budget. director4's exposure ledger
// tracked one cumulative quantity; a whole show spends several:
// strobe-seconds, high-intensity seconds, audience exposure
// (intensity x audience weight x time) and movement energy
// (speed x amplitude x intensity x time). ShowBudget integrates the
// *granted virtual* looks actually shown, gates the next look with a
// soft ramp as any resource approaches its budget (no cliff-edge
// blackout at 100%), and hard-removes strobe once the strobe budget
// is projected exhausted. Advisory planning aid only — parametric
// budgets, NOT a photosafety certification (flash limits live in
// the safety envelope / safety2). Emergency and house looks are
// exempt from debit and dimming: egress light is not spent from the
// show budget.
#include "lumen/director7/consensus.hpp"
#include <optional>

namespace lumen::director7 {

struct BudgetConfig {
    double strobeSecBudget = 120.0;        // seconds with strobeHz > 0
    double highIntensitySecBudget = 1800.0;
    double audienceExposureBudget = 900.0; // sum intensity*audW*dt
    double movementEnergyBudget = 1200.0;  // sum speed*amp*intensity*dt
    double highThreshold = 0.75;           // intensity counted "high"
    double softStart = 0.8;                // ramp begins at this ratio
    double minFactor = 0.35;               // factor at/over budget
    double speechFactorFloor = 0.7;        // faces stay lit when spent
    double maxDtSec = 10.0;                // per-tick integration clamp
    double recoveryPerSec = 0.0;           // rolling decay, 0 = whole show
    bool valid(std::string* err = nullptr) const;
};

struct BudgetState {
    double strobeSec = 0, highIntensitySec = 0;
    double audienceExposure = 0, movementEnergy = 0;
    double worstRatio = 0;          // max used/budget over resources
    bool exhausted = false;         // any ratio >= 1
    bool strobeExhausted = false;
    std::vector<std::string> codes;
};

struct GuardedBudget {
    d2::Intent intent;
    BudgetState projected;          // state if this look is shown dtSec
    std::vector<std::string> codes;
    double appliedFactor = 1.0;
};

class ShowBudget {
public:
    explicit ShowBudget(BudgetConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : BudgetConfig{}) {}
    const BudgetConfig& config() const { return cfg_; }
    BudgetState state() const;
    // Gate one look for a planned hold of dtSec (clamped, NaN-safe).
    // Pure: does not debit. Emergency/house passthrough (house strobe
    // still removed); speech keeps its factor floor.
    GuardedBudget gate(const d2::Intent& granted, d3::Situation19 kind,
                       double dtSec) const;
    // Debit a look actually granted to the virtual output. Returns
    // the new state; exempt/invalid dt are labelled in codes.
    BudgetState debit(const d2::Intent& shown, d3::Situation19 kind,
                      double dtSec);
    void reset();
    std::string summary() const;    // deterministic one-block report
    // Exact round-trip of the four counters (config not included).
    std::string serialize() const;
    static std::optional<ShowBudget> parse(const std::string& text,
                                           BudgetConfig cfg = {},
                                           std::string* err = nullptr);
private:
    BudgetConfig cfg_;
    double strobeSec_ = 0, highSec_ = 0, audience_ = 0, movement_ = 0;
    BudgetState makeState(double s, double h, double a, double m) const;
    double cleanDt(double dtSec, std::vector<std::string>* codes) const;
};

} // namespace lumen::director7
