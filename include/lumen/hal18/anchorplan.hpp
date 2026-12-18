#pragma once
// LUMEN hal18 -- guy-wire / ground-anchor planning.
//
// hal17 held a ground-supported structure down with ballast; where
// ballast alone is not enough (or the footprint forbids it) the same
// structure is guyed to ground anchors. This module plans that
// arithmetic: guy angle/length, tension from the design lateral
// load plus pretension, uplift on the anchor, pullout safety factor
// against the weakest of guy rating and anchor capacity, elastic
// stretch, and how many guys a load needs.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here
// installs, tensions or proof-loads a guy or anchor, tests soil,
// opens a device/socket, transmits DMX/RF/network traffic, or
// enables output. Anchor capacities and safety factors are labelled
// planning heuristics, not a rigging/structural design or a
// substitute for the anchor manufacturer's ratings, a site pull
// test and competent-person sign-off. An unknown load, rating,
// capacity or geometry never passes silently. No wall clock.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal18 {

// Guy angle above horizontal, degrees: atan2(height, distance).
// Invalid (non-positive/non-finite) -> 0.
[[nodiscard]] double guyAngleDeg(double attachHeightM, double anchorDistanceM);
// Straight guy length hypot(height, distance), m. Invalid -> 0.
[[nodiscard]] double guyLengthM(double attachHeightM, double anchorDistanceM);
// Tension carrying a horizontal load share at angleDeg from
// horizontal: H / cos(angle). Angle must be in [0, 85]. Invalid -> 0.
[[nodiscard]] double guyTensionN(double horizontalLoadN, double angleDeg);
// Vertical (uplift) component of a guy tension: T * sin(angle).
[[nodiscard]] double guyUpliftN(double tensionN, double angleDeg);
// Horizontal component of a guy tension: T * cos(angle).
[[nodiscard]] double guyHorizontalN(double tensionN, double angleDeg);
// Anchor capacity needed so capacity/tension reaches the target
// safety factor: tension * SF. Invalid -> 0.
[[nodiscard]] double requiredAnchorCapacityN(double tensionN,
                                             double targetSafetyFactor);
// Achieved safety factor capacity / tension. Invalid -> 0.
[[nodiscard]] double anchorSafetyFactor(double capacityN, double tensionN);
// Elastic stretch T*L/(EA), m; EA = axial stiffness in N.
// Invalid (incl. unknown EA = 0) -> 0.
[[nodiscard]] double guyStretchM(double tensionN, double lengthM,
                                 double axialStiffnessN);
// Horizontal load one guy may carry at the target safety factor,
// limited by the weaker of guy rating and anchor capacity:
// min(rating, capacity)/SF * cos(angle). Invalid -> 0.
[[nodiscard]] double maxHorizontalPerGuyN(double tensionRatingN,
                                          double anchorCapacityN,
                                          double angleDeg,
                                          double targetSafetyFactor);
// Whole guys needed for a total horizontal load (ceil).
// Invalid -> 0.
[[nodiscard]] int guysNeeded(double totalHorizontalN, double perGuyN);

struct GuyItem {
    std::string id;
    double attachHeightM = 0.0;    // guy attach point, 0 = unknown
    double anchorDistanceM = 0.0;  // horizontal distance to anchor
    double tensionRatingN = 0.0;   // weakest guy/hardware rating, 0 = unknown
    double anchorCapacityN = 0.0;  // anchor pullout capacity, 0 = unknown
    double axialStiffnessN = 0.0;  // EA, 0 = unknown (stretch unplanned)
    double pretensionN = 0.0;      // planned initial tension
    bool guarded = false;          // guy guard / flagging / barrier fitted
};

struct AnchorSpec {
    std::string id;
    double horizontalLoadN = 0.0;  // design lateral load, 0 = unknown
    double targetSafetyFactor = 2.0;  // planning heuristic, not a code
    double minGuyAngleDeg = 25.0;  // shallower: footprint/trip hazard
    double maxGuyAngleDeg = 60.0;  // steeper: uplift-dominated, inefficient
    bool publicArea = false;  // audience can reach guys/anchors
};

enum class AnchorVerdict { Secure, Tight, Overloaded, Unsafe };
[[nodiscard]] const char* anchorVerdictName(AnchorVerdict v);

struct AnchorEvaluation {
    int guys = 0;
    double loadSharePerGuyN = 0.0;   // horizontalLoad / guys (equal share)
    double maxTensionN = 0.0;        // pretension + share/cos, worst guy
    double maxUpliftN = 0.0;
    double totalUpliftN = 0.0;
    double minSafetyFactor = 0.0;    // min(rating, capacity)/tension, worst
    double allowableHorizontalN = 0.0;  // sum of per-guy allowances at SF
    double utilisation = 0.0;        // design load / allowable horizontal
    double maxStretchM = 0.0;
    double steepestAngleDeg = 0.0;
    double shallowestAngleDeg = 0.0;
    AnchorVerdict verdict = AnchorVerdict::Secure;
    std::vector<hal2::Issue> issues;
};

class AnchorPlan {
public:
    void setSpec(const AnchorSpec& s) { spec_ = s; }
    [[nodiscard]] const AnchorSpec& spec() const { return spec_; }

    bool addGuy(const GuyItem& guy, std::string* error = nullptr);
    bool removeGuy(const std::string& id);
    [[nodiscard]] const std::vector<GuyItem>& guys() const { return guys_; }
    [[nodiscard]] const GuyItem* findGuy(const std::string& id) const;

    [[nodiscard]] AnchorEvaluation evaluate() const;

    // What-ifs (copies): plan for a different lateral load, demand a
    // higher safety factor, scale every anchor capacity (e.g. a
    // better anchor type), or guard every guy.
    [[nodiscard]] AnchorPlan withHorizontalLoadN(double loadN) const;
    [[nodiscard]] AnchorPlan withTargetSafetyFactor(double sf) const;
    [[nodiscard]] AnchorPlan withAnchorCapacityScale(double factor) const;
    [[nodiscard]] AnchorPlan withAllGuarded() const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    AnchorSpec spec_;
    std::vector<GuyItem> guys_;
};

}  // namespace lumen::hal18
