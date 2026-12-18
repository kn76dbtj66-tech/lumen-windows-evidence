#pragma once
// LUMEN hal20 -- column / strut buckling planning.
//
// Earlier layers: hal17 span is a hanging cable in tension, hal18
// anchors resist a static pull, hal19 seismic is whole-structure
// base shear/overturning. None planned a compression member
// buckling. This module plans that arithmetic: radius of gyration,
// slenderness with end-condition effective length (and a mid-point
// brace halving it), Euler critical load for slender members and
// the Johnson parabola for intermediate ones (capped at yield),
// allowable load under a safety factor, utilisation, and the
// inertia / unbraced length a load would need.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here
// braces, props, loads or certifies a member, opens a
// device/socket, transmits DMX/RF/network traffic, or enables
// output. Material constants are labelled planning defaults, not a
// structural design or a substitute for section tables, connection
// eccentricity checks and a competent person's sign-off. Unknown
// geometry, section or load never passes silently. No wall clock.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal20 {

enum class BucklingMaterial { Steel, StainlessSteel, Aluminium, Timber,
                              CarbonFibre };
// Planning defaults; 0 for an unknown enum value.
[[nodiscard]] double materialModulusGPa(BucklingMaterial m);
[[nodiscard]] double materialYieldMPa(BucklingMaterial m);
[[nodiscard]] const char* bucklingMaterialName(BucklingMaterial m);

enum class EndCondition { PinnedPinned, FixedPinned, FixedFixed, FixedFree };
// Effective-length factor K. Invalid enum -> 0.
[[nodiscard]] double endConditionK(EndCondition e);
[[nodiscard]] const char* endConditionName(EndCondition e);

// Radius of gyration sqrt(I/A) (m). Invalid -> 0.
[[nodiscard]] double radiusOfGyrationM(double inertiaM4, double areaM2);
// Effective length K*L (m); a mid-point brace halves the length.
[[nodiscard]] double effectiveLengthM(double k, double lengthM,
                                      bool bracedMidpoint = false);
// Slenderness ratio Le/r. Invalid -> 0.
[[nodiscard]] double slendernessRatio(double effectiveLengthMValue,
                                      double radiusGyrationM);
// Euler critical load pi^2*E*I/Le^2 (N), E in GPa. Invalid -> 0.
[[nodiscard]] double eulerCriticalLoadN(double modulusGPa, double inertiaM4,
                                        double effectiveLengthMValue);
// Critical stress from a critical load (MPa). Invalid -> 0.
[[nodiscard]] double criticalStressMPa(double criticalLoadN, double areaM2);
// Slenderness where Euler and Johnson meet: sqrt(2*pi^2*E/sigma_y).
[[nodiscard]] double transitionSlenderness(double yieldMPa, double modulusGPa);
// Johnson parabola stress (MPa), floored at 0, capped at yield.
[[nodiscard]] double johnsonCriticalStressMPa(double yieldMPa,
                                              double slenderness,
                                              double modulusGPa);
// Governing critical stress (MPa): Johnson below the transition,
// Euler above it, never above yield. Invalid -> 0.
[[nodiscard]] double governingCriticalStressMPa(double yieldMPa,
                                                double slenderness,
                                                double modulusGPa);
// Critical load from governing stress and area (N). Invalid -> 0.
[[nodiscard]] double criticalLoadFromStressN(double stressMPa, double areaM2);
// Allowable load = critical / safety factor. Invalid -> 0.
[[nodiscard]] double allowableLoadN(double criticalLoadN, double safetyFactor);
// Applied / allowable. Invalid -> 0.
[[nodiscard]] double bucklingUtilisation(double appliedLoadN,
                                         double allowableLoadNValue);
// Inertia an Euler member needs for load*safetyFactor (m^4).
[[nodiscard]] double requiredInertiaM4(double appliedLoadN, double safetyFactor,
                                       double modulusGPa,
                                       double effectiveLengthMValue);
// Longest effective length an Euler member may have (m).
[[nodiscard]] double maxEffectiveLengthM(double appliedLoadN,
                                         double safetyFactor, double modulusGPa,
                                         double inertiaM4);

struct BucklingMember {
    std::string id;
    BucklingMaterial material = BucklingMaterial::Steel;
    double lengthM = 0.0;        // unbraced length, 0 = unknown
    double areaM2 = 0.0;         // section area, 0 = unknown
    double inertiaM4 = 0.0;      // weakest-axis I, 0 = unknown
    double radiusGyrationM = 0.0;  // alternative to inertia, 0 = derive
    EndCondition endCondition = EndCondition::PinnedPinned;
    double kOverride = 0.0;      // >0 replaces the end-condition K
    bool bracedMidpoint = false;
    double appliedLoadN = 0.0;   // axial compression, 0 = unknown
    double eccentricityMm = 0.0; // load offset; bending not modelled
    double modulusOverrideGPa = 0.0;  // 0 = material default
    double yieldOverrideMPa = 0.0;    // 0 = material default
    bool overPublic = false;
};

struct BucklingSpec {
    std::string id;
    double safetyFactor = 3.0;
    double maxSlenderness = 200.0;  // planning ceiling for main members
    bool publicArea = false;
};

enum class BucklingVerdict { Stable, Tight, Buckling, Unsafe };
[[nodiscard]] const char* bucklingVerdictName(BucklingVerdict v);

struct BucklingEvaluation {
    int members = 0;
    double totalAppliedLoadN = 0.0;
    double maxUtilisation = 0.0;
    double maxSlenderness = 0.0;
    double minCriticalLoadN = 0.0;  // over known members, 0 = none
    BucklingVerdict verdict = BucklingVerdict::Stable;
    std::vector<hal2::Issue> issues;
};

class BucklingPlan {
public:
    void setSpec(const BucklingSpec& s) { spec_ = s; }
    [[nodiscard]] const BucklingSpec& spec() const { return spec_; }

    bool addMember(const BucklingMember& member, std::string* error = nullptr);
    bool removeMember(const std::string& id);
    [[nodiscard]] const std::vector<BucklingMember>& members() const {
        return members_;
    }
    [[nodiscard]] const BucklingMember* findMember(const std::string& id) const;

    [[nodiscard]] BucklingEvaluation evaluate() const;

    // What-ifs (copies): heavier load, bracing every member at its
    // mid-point, shorter members, a different safety factor.
    [[nodiscard]] BucklingPlan withLoadScale(double factor) const;
    [[nodiscard]] BucklingPlan withBracing() const;
    [[nodiscard]] BucklingPlan withLengthScale(double factor) const;
    [[nodiscard]] BucklingPlan withSafetyFactor(double factor) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    BucklingSpec spec_;
    std::vector<BucklingMember> members_;
};

}  // namespace lumen::hal20
