#pragma once
// LUMEN hal18 -- lightning-protection (LPS) planning.
//
// hal10 planned earthing/bonding and hal12 surge (SPD) coordination;
// neither asks whether a strike is intercepted in the first place.
// This module plans that arithmetic: rolling-sphere radius and
// protected radius of an air terminal by protection level,
// down-conductor count from perimeter spacing, separation distance
// to nearby metal/services, strike collection area and expected
// strikes per year, and earth-termination resistance vs a target.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here
// installs an LPS, bonds a service, measures earth resistance,
// opens a device/socket, transmits DMX/RF/network traffic, or
// enables output. Level radii/spacings/factors are labelled
// planning heuristics in the spirit of common LPS practice, not a
// lightning risk assessment, a standards compliance claim, or a
// substitute for a competent LPS designer/installer and test
// certificate. An unknown level, dimension, earth resistance or
// separation never passes silently. No wall clock.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal18 {

// Rolling-sphere radius by protection level 1..4 (m): 20/30/45/60.
// Invalid level -> 0.
[[nodiscard]] double rollingSphereRadiusM(int protectionLevel);
// Protected radius of one air terminal (tip height h) at protected
// height hx under a sphere of radius R:
// sqrt(h(2R-h)) - sqrt(hx(2R-hx)). Invalid / hx >= h -> 0.
[[nodiscard]] double protectedRadiusM(double sphereRadiusM, double tipHeightM,
                                      double protectedHeightM);
// Typical down-conductor spacing by level 1..4 (m): 10/10/15/20.
// Invalid level -> 0.
[[nodiscard]] double downConductorSpacingM(int protectionLevel);
// Down conductors for a perimeter at a spacing (ceil, minimum 2).
// Invalid -> 0.
[[nodiscard]] int downConductorsNeeded(double perimeterM, double spacingM);
// Separation-distance current-sharing factor ki by level 1..4:
// 0.08/0.06/0.04/0.04. Invalid level -> 0.
[[nodiscard]] double separationKi(int protectionLevel);
// Separation distance s = ki * kc * L / km (m): kc current-sharing
// factor in (0,1], km material factor in (0,1] (1 air, 0.5 solid),
// L length along the down conductor to the nearest bond point.
[[nodiscard]] double separationDistanceM(double ki, double kc, double km,
                                         double lengthM);
// Strike collection area of a rectangular structure (m^2):
// L*W + 6H(L+W) + 9*pi*H^2. Invalid -> 0.
[[nodiscard]] double collectionAreaM2(double lengthM, double widthM,
                                      double heightM);
// Expected direct strikes/year: Ng * Ae * 1e-6 * locationFactor,
// Ng in flashes/km^2/year. Invalid -> 0.
[[nodiscard]] double expectedStrikesPerYear(double groundFlashDensity,
                                            double collectionAreaM2Value,
                                            double locationFactor = 1.0);
// Idealised parallel earth electrodes: single / count (ohm).
// Labelled idealisation -- real mutual coupling raises this.
[[nodiscard]] double earthResistanceParallelOhm(double singleOhm, int count);

struct TerminalItem {
    std::string id;
    double tipHeightM = 0.0;        // air-terminal tip, 0 = unknown
    double protectedHeightM = 0.0;  // height of what it must cover
    double coverageNeededM = 0.0;   // farthest point to cover, 0 = unknown
    bool bonded = false;            // connected to down-conductor network
};

struct LightningSpec {
    std::string id;
    int protectionLevel = 0;  // 1..4, 0 = unknown/undecided
    double structureLengthM = 0.0;  // 0 = unknown
    double structureWidthM = 0.0;
    double structureHeightM = 0.0;
    double perimeterM = 0.0;  // 0 = derive as 2(L+W)
    double groundFlashDensity = 0.0;  // Ng flashes/km^2/yr, 0 = unknown
    double locationFactor = 1.0;      // surroundings heuristic, (0,2]
    int downConductorCount = 0;       // planned, 0 = none/unknown
    double earthResistanceOhm = 0.0;  // planned/measured figure, 0 = unknown
    double maxEarthResistanceOhm = 10.0;  // planning target heuristic
    double separationLengthM = 0.0;   // L along down conductor, 0 = unknown
    double currentSharingKc = 0.5;    // (0,1] heuristic
    double materialFactorKm = 1.0;    // (0,1]: 1 air, 0.5 solid material
    double actualSeparationM = 0.0;   // available clearance, 0 = unknown
    bool servicesBonded = false;  // incoming services bonded (+ SPD, hal12)
    bool publicArea = false;      // audience inside/near the structure
};

enum class LightningVerdict { Protected, Tight, Exposed, Unsafe };
[[nodiscard]] const char* lightningVerdictName(LightningVerdict v);

struct LightningEvaluation {
    int terminals = 0;
    double sphereRadiusM = 0.0;
    double perimeterM = 0.0;
    int requiredDownConductors = 0;
    double collectionAreaM2 = 0.0;
    double strikesPerYear = 0.0;
    double separationRequiredM = 0.0;
    double worstCoverageMarginM = 0.0;  // protected radius - needed, worst
    LightningVerdict verdict = LightningVerdict::Protected;
    std::vector<hal2::Issue> issues;
};

class LightningPlan {
public:
    void setSpec(const LightningSpec& s) { spec_ = s; }
    [[nodiscard]] const LightningSpec& spec() const { return spec_; }

    bool addTerminal(const TerminalItem& t, std::string* error = nullptr);
    bool removeTerminal(const std::string& id);
    [[nodiscard]] const std::vector<TerminalItem>& terminals() const {
        return terminals_;
    }
    [[nodiscard]] const TerminalItem* findTerminal(const std::string& id) const;

    [[nodiscard]] LightningEvaluation evaluate() const;

    // What-ifs (copies): choose a stricter/looser level, add
    // down conductors, plan a better earth, raise every terminal.
    [[nodiscard]] LightningPlan withProtectionLevel(int level) const;
    [[nodiscard]] LightningPlan withExtraDownConductors(int extra) const;
    [[nodiscard]] LightningPlan withEarthResistanceOhm(double ohm) const;
    [[nodiscard]] LightningPlan withTallerTerminalsM(double extraM) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    LightningSpec spec_;
    std::vector<TerminalItem> terminals_;
};

}  // namespace lumen::hal18
