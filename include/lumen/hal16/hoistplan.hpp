#pragma once
// LUMEN hal16 -- chain-hoist / rigging-point load planning.
//
// hal14 planned getting the rig to the venue and hal15 crossing the
// floor with it; the truss still has to hang. This module plans the
// points: static + dynamic load, derated hoist capacity and
// utilisation per point, bridle-leg tension as a function of leg
// angle, how many hoists a payload needs at a target utilisation,
// whether assigned loads actually account for the payload, and
// whether the rig survives losing its largest point (N-1).
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here
// drives a hoist, energises a motor, opens a device/socket, transmits
// DMX/RF/network traffic, or enables output. Dynamic factors, derates
// and utilisation targets are labelled planning heuristics, not a
// rigging design, a hoist manufacturer's rating or a competent
// rigger's sign-off. An unknown hoist capacity never passes silently.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal16 {

// Tension in one bridle leg: totalKg / (legs * sin(angleFromHorizontal)).
// A shallow angle multiplies tension sharply. Invalid (legs < 1,
// angle outside (0,90], total <= 0, non-finite) -> 0.
[[nodiscard]] double bridleLegTensionKg(double totalKg, int legs,
                                        double angleFromHorizontalDeg);
// Load as a fraction of capacity. Invalid -> 0.
[[nodiscard]] double hoistUtilization(double loadKg, double capacityKg);
// Capacity after a derate fraction in [0, 0.9): capacity*(1-derate).
// Invalid -> 0.
[[nodiscard]] double deratedCapacityKg(double capacityKg, double derateFraction);
// Hoists needed so each stays at/below maxUtilization (0,1]:
// ceil(load / (capacity*maxUtilization)), at least 1. Invalid -> 0.
[[nodiscard]] int requiredHoists(double totalLoadKg, double capacityPerHoistKg,
                                 double maxUtilization = 0.80);
// Dynamic (snatch/accel) load: static * factor, factor clamped to
// [1, 3] (below 1 would understate the load, so it never applies).
// Invalid static -> 0; non-finite factor -> static load.
[[nodiscard]] double hoistDynamicLoadKg(double staticKg, double dynamicFactor);
// Even share of payload+rigging over `points`. Invalid -> 0.
[[nodiscard]] double pointLoadKg(double payloadKg, double riggingKg, int points);
// Left-hand share of a two-point hang whose centre of gravity sits
// cgFromLeftM along a spanM span: total * (1 - cg/span), cg clamped
// to the span. Invalid -> 0.
[[nodiscard]] double twoPointLeftShareKg(double totalKg, double cgFromLeftM,
                                         double spanM);

struct HoistPoint {
    std::string id;
    double capacityKg = 0.0;      // hoist rating, 0 = unknown (never passes)
    double assignedLoadKg = 0.0;  // static load hung on this point
    double derateFraction = 0.0;  // age/temperature/duty derate, [0, 0.9)
    int bridleLegs = 1;           // 1 = dead hang, >= 2 = bridle
    double bridleAngleDeg = 90.0; // leg angle from horizontal
    double slingCapacityKg = 0.0; // per leg, 0 = unknown
    bool critical = false;        // over audience / no fallback point
};

struct RigSpec {
    std::string id;
    double payloadKg = 0.0;       // truss + fixtures, 0 = unknown
    double riggingKg = 0.0;       // hoists, steel, shackles
    double dynamicFactor = 1.10;  // accel/snatch allowance heuristic
    double maxUtilization = 0.80; // planning target per point
    double minBridleAngleDeg = 30.0;
    bool redundancyRequired = false;  // must survive losing largest point
};

enum class HoistVerdict { Ready, Tight, Overloaded, Unsafe };
[[nodiscard]] const char* hoistVerdictName(HoistVerdict v);

struct HoistEvaluation {
    double totalStaticKg = 0.0;    // payload + rigging
    double totalDynamicKg = 0.0;   // static * dynamic factor
    double totalAssignedKg = 0.0;  // sum of point assignments
    double totalDeratedCapacityKg = 0.0;
    double worstUtilization = 0.0;  // dynamic load / derated capacity
    std::string worstPointId;
    double worstLegTensionKg = 0.0;
    int points = 0;
    int requiredHoistsAtWorstCapacity = 0;  // 0 = capacity unknown
    HoistVerdict verdict = HoistVerdict::Ready;
    std::vector<hal2::Issue> issues;
};

class HoistPlan {
public:
    void setRig(const RigSpec& rig) { rig_ = rig; }
    [[nodiscard]] const RigSpec& rig() const { return rig_; }

    bool addPoint(const HoistPoint& point, std::string* error = nullptr);
    bool removePoint(const std::string& id);
    [[nodiscard]] const std::vector<HoistPoint>& points() const { return points_; }
    [[nodiscard]] const HoistPoint* findPoint(const std::string& id) const;

    [[nodiscard]] HoistEvaluation evaluate() const;
    // Dynamic utilisation of one point under this plan, 0 = unknown.
    [[nodiscard]] double pointUtilization(const HoistPoint& point) const;

    // What-ifs (copies): add an unloaded spare point of a capacity,
    // re-plan for a different payload, steepen every bridle to at
    // least an angle, or drop a point.
    [[nodiscard]] HoistPlan withExtraPoint(double capacityKg) const;
    [[nodiscard]] HoistPlan withPayloadKg(double payloadKg) const;
    [[nodiscard]] HoistPlan withMinBridleAngle(double angleDeg) const;
    [[nodiscard]] HoistPlan withoutPoint(const std::string& id) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    RigSpec rig_;
    std::vector<HoistPoint> points_;
};

}  // namespace lumen::hal16
