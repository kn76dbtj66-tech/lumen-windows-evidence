#pragma once
// LUMEN hal20 -- corrosion / galvanic-couple / coating-life planning.
//
// Earlier layers: hal10 "galvanic" is electrical isolation of a DMX
// port, hal13 is enclosure ingress/condensation, hal18/19 are site
// water loads. None planned metal loss over time. This module plans
// that arithmetic: galvanic-series potential difference between a
// bonded dissimilar pair, cathode:anode area ratio, corrosivity-
// category metal-loss rate, coating life, corrosion-allowance
// remaining life (with a pitting factor) and sacrificial-anode
// mass/life from protection current and anode capacity.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here
// coats, isolates, bonds, anodises or replaces anything, opens a
// device/socket, transmits DMX/RF/network traffic, or enables
// output. Potentials, category rates and capacities are labelled
// planning heuristics (seawater galvanic series / ISO 9223-style
// first-year steel loss midpoints), not a corrosion survey, a
// cathodic-protection design, or a substitute for manufacturer
// data and a competent person's inspection. Unknown areas, coating
// or protection current never pass silently. No wall clock.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal20 {

enum class Metal {
    Magnesium,
    Zinc,
    Aluminium,
    Steel,
    Copper,
    StainlessSteel,  // passive film assumed; active stainless differs
    Titanium,
    Graphite,
};
// Planning galvanic potential vs SCE in seawater (V, more negative =
// more anodic). Unknown enum value -> 0.
[[nodiscard]] double galvanicPotentialV(Metal m);
[[nodiscard]] const char* metalName(Metal m);
// Signed driving voltage cathode - anode (V); positive means the
// first-named "anode" really is the less noble of the pair.
[[nodiscard]] double galvanicDeltaV(Metal anode, Metal cathode);
// Galvanic current from driving voltage / circuit resistance (A).
[[nodiscard]] double galvanicCurrentA(double deltaV, double resistanceOhm);
// Cathode:anode area ratio (>1 concentrates attack on the anode).
[[nodiscard]] double areaRatio(double cathodeAreaM2, double anodeAreaM2);

enum class Corrosivity { C1, C2, C3, C4, C5, CX };
// Planning first-year steel loss rate (um/year), category midpoint
// heuristic. Invalid enum -> 0.
[[nodiscard]] double corrosivityRateUmPerYear(Corrosivity c);
[[nodiscard]] const char* corrosivityName(Corrosivity c);

// Years for a coating film to be consumed at a loss rate; only
// `usableFraction` (0,1] of the film counts. Invalid -> 0.
[[nodiscard]] double coatingLifeYears(double thicknessUm, double rateUmPerYear,
                                      double usableFraction = 1.0);
// Metal wall loss (mm) over years, scaled by pitting factor >= 1.
[[nodiscard]] double wallLossMm(double rateUmPerYear, double years,
                                double pittingFactor = 1.0);
// Years until a corrosion allowance (mm) is consumed. Invalid -> 0.
[[nodiscard]] double remainingLifeYears(double allowanceMm,
                                        double rateUmPerYear,
                                        double pittingFactor = 1.0);
// Sacrificial-anode life: mass*capacity*utilisation / (I*8760).
[[nodiscard]] double anodeLifeYears(double massKg, double currentA,
                                    double capacityAhPerKg,
                                    double utilisation = 0.85);
// Anode mass (kg) needed to protect at `currentA` for `years`.
[[nodiscard]] double anodeMassRequiredKg(double currentA, double years,
                                         double capacityAhPerKg,
                                         double utilisation = 0.85);
// Suggested inspection interval: a fraction of remaining life,
// capped. Invalid -> 0.
[[nodiscard]] double inspectionIntervalYears(double remainingYears,
                                             double fraction = 0.25,
                                             double capYears = 5.0);

struct CorrosionItem {
    std::string id;
    Metal anodeMetal = Metal::Steel;    // less noble / structural part
    Metal cathodeMetal = Metal::Steel;  // mating part (same = no couple)
    double anodeAreaM2 = 0.0;           // exposed, 0 = unknown
    double cathodeAreaM2 = 0.0;         // exposed, 0 = unknown
    bool electricallyBonded = true;     // metallic path between the pair
    bool isolated = false;              // insulating kit planned/fitted
    bool coated = false;
    double coatingThicknessUm = 0.0;    // 0 = unknown when coated
    double corrosionAllowanceMm = 0.0;  // sacrificial wall, 0 = unknown
    double ageYears = 0.0;              // exposure already served
    double pittingFactor = 1.0;         // >= 1, localised attack factor
    double anodeMassKg = 0.0;           // sacrificial anode, 0 = none
    double protectionCurrentA = 0.0;    // 0 = unknown when anode fitted
    double anodeCapacityAhPerKg = 780.0;  // zinc planning value
    bool loadBearing = false;
    bool overPublic = false;
};

struct CorrosionSpec {
    std::string id;
    Corrosivity corrosivity = Corrosivity::C3;
    double requiredRemainingYears = 5.0;  // life that must remain
    double maxAreaRatio = 5.0;            // cathode:anode ceiling
    double maxDeltaV = 0.25;              // bonded-pair driving-voltage cap
    bool publicArea = false;
};

enum class CorrosionVerdict { Sound, Tight, Degraded, Unsafe };
[[nodiscard]] const char* corrosionVerdictName(CorrosionVerdict v);

struct CorrosionEvaluation {
    int items = 0;
    double maxDeltaV = 0.0;
    double maxAreaRatio = 0.0;
    double minCoatingLifeYears = 0.0;  // over coated items, 0 = none
    double worstRemainingYears = 0.0;  // may be negative (consumed)
    CorrosionVerdict verdict = CorrosionVerdict::Sound;
    std::vector<hal2::Issue> issues;
};

class CorrosionPlan {
public:
    void setSpec(const CorrosionSpec& s) { spec_ = s; }
    [[nodiscard]] const CorrosionSpec& spec() const { return spec_; }

    bool addItem(const CorrosionItem& item, std::string* error = nullptr);
    bool removeItem(const std::string& id);
    [[nodiscard]] const std::vector<CorrosionItem>& items() const {
        return items_;
    }
    [[nodiscard]] const CorrosionItem* findItem(const std::string& id) const;

    [[nodiscard]] CorrosionEvaluation evaluate() const;

    // What-ifs (copies): harsher environment, thicker coating,
    // isolating every couple, more anode / more allowance.
    [[nodiscard]] CorrosionPlan withCorrosivity(Corrosivity c) const;
    [[nodiscard]] CorrosionPlan withCoatingScale(double factor) const;
    [[nodiscard]] CorrosionPlan withIsolated() const;
    [[nodiscard]] CorrosionPlan withAnodeScale(double factor) const;
    [[nodiscard]] CorrosionPlan withAddedAllowanceMm(double mm) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    CorrosionSpec spec_;
    std::vector<CorrosionItem> items_;
};

}  // namespace lumen::hal20
