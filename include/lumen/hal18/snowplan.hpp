#pragma once
// LUMEN hal18 -- snow / ice accretion load planning.
//
// hal17 planned wind on a ground-supported structure and hal16 the
// hoists above it; winter adds a gravity load neither counted.
// This module plans that arithmetic: ground snow load reduced by a
// slope shape factor, drift surcharge against upstands, radial ice
// accretion mass on cables/members, ponded meltwater on flat
// surfaces, and the total added mass against the structure's spare
// (reserve) capacity, plus snow-shedding risk over the public.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here
// clears snow, heats a surface, de-ices a cable, opens a
// device/socket, transmits DMX/RF/network traffic, or enables
// output. Shape factors, densities and utilisation ceilings are
// labelled planning heuristics, not a structural design, a snow
// code calculation, or a substitute for the structure/hoist
// manufacturer's winter limits and a competent person's call to
// clear, heat or close. An unknown ground snow load, area or
// reserve capacity never passes silently. No wall clock.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal18 {

// Slope shape factor heuristic: 0.8 up to 30 deg, falling linearly
// to 0 at 60 deg and above (snow slides off). Invalid -> 0.
[[nodiscard]] double snowShapeFactor(double slopeDeg);
// Roof/surface snow load: ground * shape * exposure * thermal (kPa).
// Factors must be in (0,2]. Invalid -> 0.
[[nodiscard]] double snowLoadKPa(double groundSnowKPa, double shapeFactor,
                                 double exposureFactor = 1.0,
                                 double thermalFactor = 1.0);
// Mass of a distributed load: kPa * 1000 * area / g (kg).
[[nodiscard]] double snowMassKg(double loadKPa, double areaM2);
// Drift surcharge pressure rho*g*h (kPa) for a drift of height h.
[[nodiscard]] double driftLoadKPa(double driftHeightM, double densityKgM3);
// Drift mass over its drift area: rho * h * area (kg).
[[nodiscard]] double driftMassKg(double driftHeightM, double densityKgM3,
                                 double driftAreaM2);
// Radial ice mass per metre on a round cable/member:
// pi*((r+t)^2 - r^2) * rho (kg/m), rho default 900.
[[nodiscard]] double iceMassPerMKg(double diameterM, double radialIceM,
                                   double densityKgM3 = 900.0);
// Radial ice load per metre (N/m).
[[nodiscard]] double iceLoadNPerM(double diameterM, double radialIceM,
                                  double densityKgM3 = 900.0);
// Ponded meltwater mass: 1000 * area * depth (kg).
[[nodiscard]] double pondedMassKg(double areaM2, double depthM);
// Added mass as a fraction of reserve capacity. Invalid -> 0.
[[nodiscard]] double reserveUtilisation(double addedKg, double reserveKg);

struct SnowItem {
    std::string id;
    double areaM2 = 0.0;        // snow-collecting surface, 0 = none/cable only
    double slopeDeg = 0.0;      // surface slope, 0..90
    double driftHeightM = 0.0;  // drift against an upstand, 0 = none
    double driftAreaM2 = 0.0;   // area the drift covers
    double cableLengthM = 0.0;  // iced cable/member length, 0 = none
    double cableDiameterM = 0.0;  // 0 = unknown when a length is given
    double radialIceM = 0.0;    // planned radial ice thickness
    bool heated = false;        // trace heating / heated surface planned
    bool drainageClear = false;  // meltwater path kept clear
    bool snowGuards = false;    // guards/retention against shedding
};

struct SnowSpec {
    std::string id;
    double groundSnowKPa = 0.0;   // site ground snow load, 0 = unknown
    double snowDensityKgM3 = 300.0;  // drift density heuristic
    double exposureFactor = 1.0;  // (0,2] heuristic
    double thermalFactor = 1.0;   // (0,2] heuristic
    double reserveCapacityKg = 0.0;  // spare structural/hoist capacity
    double maxUtilisation = 0.8;  // planning ceiling on reserve use
    double pondingDepthM = 0.0;   // meltwater depth on flat (<5 deg) areas
    bool publicBelow = false;     // audience under/near shedding surfaces
};

enum class SnowVerdict { WithinReserve, Tight, Overloaded, Unsafe };
[[nodiscard]] const char* snowVerdictName(SnowVerdict v);

struct SnowEvaluation {
    int items = 0;
    double snowMassKg = 0.0;
    double driftMassKg = 0.0;
    double iceMassKg = 0.0;
    double pondedMassKg = 0.0;
    double totalAddedKg = 0.0;
    double utilisation = 0.0;  // totalAdded / reserveCapacity
    SnowVerdict verdict = SnowVerdict::WithinReserve;
    std::vector<hal2::Issue> issues;
};

class SnowPlan {
public:
    void setSpec(const SnowSpec& s) { spec_ = s; }
    [[nodiscard]] const SnowSpec& spec() const { return spec_; }

    bool addItem(const SnowItem& item, std::string* error = nullptr);
    bool removeItem(const std::string& id);
    [[nodiscard]] const std::vector<SnowItem>& items() const { return items_; }
    [[nodiscard]] const SnowItem* findItem(const std::string& id) const;

    [[nodiscard]] SnowEvaluation evaluate() const;

    // What-ifs (copies): heavier site snow, more reserve capacity,
    // thicker radial ice, or heating+guards+drainage everywhere.
    [[nodiscard]] SnowPlan withGroundSnowKPa(double kPa) const;
    [[nodiscard]] SnowPlan withReserveCapacityKg(double kg) const;
    [[nodiscard]] SnowPlan withRadialIceScale(double factor) const;
    [[nodiscard]] SnowPlan withWinterised() const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    SnowSpec spec_;
    std::vector<SnowItem> items_;
};

}  // namespace lumen::hal18
