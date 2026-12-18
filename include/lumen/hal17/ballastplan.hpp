#pragma once
// LUMEN hal17 -- ground-support ballast / wind-stability planning.
//
// hal16 planned hanging the truss from hoists; a ground-supported
// tower, goalpost or outdoor video wall instead stands on its base
// and is held down by ballast. This module plans that arithmetic:
// wind pressure/force on the sail area, overturning vs restoring
// moment, sliding resistance from friction, ballast mass actually
// required for a target safety factor, and ground bearing pressure.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here
// erects, ballasts, anchors or certifies a structure, measures wind,
// opens a device/socket, transmits DMX/RF/network traffic, or
// enables output. Drag, gust and friction figures are labelled
// planning heuristics, not a structural engineer's design or a
// substitute for the structure manufacturer's ballast tables and
// wind action plan. An unknown mass, sail area, wind speed or
// friction coefficient never passes silently. No wall clock.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal17 {

// Dynamic wind pressure q = 0.613 * v^2 (Pa, v in m/s, sea-level
// density heuristic). Invalid (negative/non-finite) -> 0.
[[nodiscard]] double windPressurePa(double windMs);
// Wind force q * sailArea * dragCoefficient (N). Drag in (0,3].
// Invalid -> 0.
[[nodiscard]] double windForceN(double windMs, double sailAreaM2,
                                double dragCoefficient = 1.2);
// Overturning moment: force * height of its centre of pressure.
[[nodiscard]] double overturningMomentNm(double forceN, double heightM);
// Restoring moment of a mass on a base: m*g*(baseWidth/2), i.e. the
// weight acting about the leeward edge. Invalid -> 0.
[[nodiscard]] double restoringMomentNm(double massKg, double baseWidthM);
// Ballast (kg, >= 0) so restoring/overturning reaches the target
// safety factor, given the structure's own mass. Invalid -> 0.
[[nodiscard]] double requiredBallastForOverturnKg(
    double overturningNm, double structureMassKg, double baseWidthM,
    double targetSafetyFactor = 1.5);
// Ballast (kg, >= 0) so friction resistance mu*m*g reaches the
// target safety factor over the wind force. Invalid -> 0.
[[nodiscard]] double requiredBallastForSlidingKg(
    double forceN, double frictionCoefficient, double structureMassKg,
    double targetSafetyFactor = 1.5);
// Ground bearing pressure m*g/footprint, kPa. Invalid -> 0.
[[nodiscard]] double groundPressureKPa(double massKg, double footprintM2);
// Whole blocks of blockKg needed to reach requiredKg (ceil).
// Invalid -> 0.
[[nodiscard]] int ballastBlocksNeeded(double requiredKg, double blockKg);

struct BallastItem {
    std::string id;
    double massKg = 0.0;  // per block, 0 = unknown (never silent)
    int count = 1;
    bool secured = false;  // strapped/bolted so it cannot walk or lift
};

struct StructureSpec {
    std::string id;
    double structureMassKg = 0.0;  // tower/truss/wall itself, 0 = unknown
    double sailAreaM2 = 0.0;       // wind-exposed area, 0 = unknown
    double centreHeightM = 0.0;    // centre of pressure height
    double baseWidthM = 0.0;       // base dimension in the wind direction
    double footprintM2 = 0.0;      // ground contact area (pads/plates)
    double designWindMs = 0.0;     // planned action-plan wind, 0 = unknown
    double gustFactor = 1.2;       // >= 1 heuristic multiplier on wind
    double dragCoefficient = 1.2;  // (0,3] heuristic
    double frictionCoefficient = 0.0;  // base/ground mu, 0 = unknown
    double targetSafetyFactor = 1.5;   // planning heuristic, not a code
    double maxGroundPressureKPa = 0.0; // venue/ground limit, 0 = unknown
    bool publicArea = false;  // audience can reach the base/ballast
};

enum class BallastVerdict { Stable, Tight, Unstable, Unsafe };
[[nodiscard]] const char* ballastVerdictName(BallastVerdict v);

struct BallastEvaluation {
    double ballastMassKg = 0.0;
    double totalMassKg = 0.0;
    double effectiveWindMs = 0.0;  // design wind * gust factor
    double windPressurePa = 0.0;
    double windForceN = 0.0;
    double overturningMomentNm = 0.0;
    double restoringMomentNm = 0.0;
    double overturnSafetyFactor = 0.0;  // restoring / overturning
    double slidingSafetyFactor = 0.0;   // mu*m*g / wind force
    double requiredBallastKg = 0.0;     // max(overturn, sliding) need
    double groundPressureKPa = 0.0;
    int items = 0;
    BallastVerdict verdict = BallastVerdict::Stable;
    std::vector<hal2::Issue> issues;
};

class BallastPlan {
public:
    void setStructure(const StructureSpec& s) { structure_ = s; }
    [[nodiscard]] const StructureSpec& structure() const { return structure_; }

    bool addItem(const BallastItem& item, std::string* error = nullptr);
    bool removeItem(const std::string& id);
    [[nodiscard]] const std::vector<BallastItem>& items() const { return items_; }
    [[nodiscard]] const BallastItem* findItem(const std::string& id) const;

    [[nodiscard]] BallastEvaluation evaluate() const;

    // What-ifs (copies): add secured ballast, widen the base, shrink
    // the sail (e.g. drop scrims/banners), or plan for stronger wind.
    [[nodiscard]] BallastPlan withExtraBallastKg(double extraKg) const;
    [[nodiscard]] BallastPlan withBaseWidthM(double widthM) const;
    [[nodiscard]] BallastPlan withSailAreaM2(double areaM2) const;
    [[nodiscard]] BallastPlan withDesignWindMs(double windMs) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    StructureSpec structure_;
    std::vector<BallastItem> items_;
};

}  // namespace lumen::hal17
