#pragma once
// LUMEN led16 -- LED-wall fire & egress planning (demo only).
// Models: t-squared design fire (slow/medium/fast/ultrafast growth),
// Zukoski plume mass flow feeding a constant-HRR smoke-filling ASET
// estimate, RSET = detection + alarm + pre-movement + travel with
// SFPE density-dependent walking speed, exit flow through effective
// width (boundary layer deducted), occupant load / exit count,
// cable fire load by jacket, extinguisher coverage, emergency-light
// point illuminance, exit-sign letter-height legibility and battery
// duration. Planning estimate only: NOT a fire-engineering
// certification, NOT an evacuation simulation (no agent model, no
// CFD, no tenability species/temperature criteria); never replaces a
// qualified fire engineer and the local fire code.
#include "lumen/led16/common.hpp"

namespace lumen::led16 {

enum class FireGrowth { Slow, Medium, Fast, Ultrafast };
const char* toString(FireGrowth g);
// t-squared growth coefficient alpha (kW/s^2): 0.00293 / 0.0117 /
// 0.0469 / 0.1876 (time to 1 MW ~ 584 / 292 / 146 / 73 s).
double growthAlphaKwPerS2(FireGrowth g);
// Heat release rate (kW): alpha*t^2. 0 on invalid input.
double hrrKw(FireGrowth g, double timeS);
// Inverse: seconds for the design fire to reach targetKw.
// nullopt on invalid input.
std::optional<double> timeToHrrS(FireGrowth g, double targetKw);
// Zukoski plume mass flow (kg/s): 0.071*Qc^(1/3)*z^(5/3), Qc =
// convective HRR (kW), z = height above fire base (m). 0 invalid.
double plumeMassFlowKgS(double convectiveKw, double heightM);
// Smoke-filling ASET estimate (s): time for the layer to descend
// from ceiling to clearHeightM in a room of floorAreaM2, at constant
// design HRR (convective fraction 0.7, smoke density 1.0 kg/m3
// planning value). nullopt when geometry/HRR invalid or the clear
// height is not below the ceiling.
std::optional<double> smokeFillingAsetS(double floorAreaM2, double ceilingM,
                                        double clearHeightM, double hrrKwValue);
// SFPE walking speed (m/s): 1.4*(1-0.266*density), floored at
// 0.1 m/s in a crush; density in persons/m2. 0 on invalid input.
double walkingSpeedMps(double densityPerM2);
// Travel time (s) over a distance at a density. 0 on invalid input.
double travelTimeS(double distanceM, double densityPerM2);
// RSET (s): detection + alarm + pre-movement + travel. 0 invalid.
double rsetS(double detectionS, double alarmS, double preMovementS,
             double travelDistanceM, double densityPerM2);
// Effective exit width (m): clear width minus 0.15 m boundary layer
// each side, floored at 0. 0 on invalid input.
double effectiveWidthM(double clearWidthM);
// Exit flow (persons/s): effective width * specific flow
// (default SFPE maximum 1.3 persons/s/m). 0 on invalid input.
double exitFlowPersonsPerS(double clearWidthM,
                           double specificFlowPerSM = 1.3);
// Time (s) for N persons to pass one exit of the given clear width.
// nullopt when the exit passes nobody / input invalid.
std::optional<double> flowTimeS(double persons, double clearWidthM,
                                double specificFlowPerSM = 1.3);
// Inverse: clear width (m) needed to pass N persons in targetS
// (boundary layer added back). nullopt on invalid input.
std::optional<double> requiredExitWidthM(double persons, double targetS,
                                         double specificFlowPerSM = 1.3);
// Occupant load (persons, rounded up): area / m2-per-person.
// 0 on invalid input.
double occupantLoad(double floorAreaM2, double m2PerPerson);
// Planning exit count: 1 up to 50 persons, 2 up to 500, 3 up to
// 1000, 4 above. 0 on invalid input.
int exitsRequired(double persons);

enum class CableJacket { Pvc, Lszh, Rubber, Silicone };
const char* toString(CableJacket j);
// Planning heat of combustion (MJ/kg of cable): PVC 17, LSZH 24,
// rubber 30, silicone 15. (PVC's hazard is smoke/toxicity, below.)
double jacketHeatMjPerKg(CableJacket j);
// Relative smoke/toxicity advisory factor 0..1 (planning only):
// PVC 1.0, rubber 0.7, silicone 0.35, LSZH 0.2.
double jacketSmokeFactor01(CableJacket j);
// Cable fire load (MJ): length * mass-per-metre * heat. 0 invalid.
double cableFireLoadMj(double lengthM, double kgPerM, CableJacket j);
// Fire load density (MJ/m2 of floor). 0 on invalid input.
double fireLoadDensityMjM2(double totalMj, double floorAreaM2);
// Extinguishers required: max(area coverage, travel-distance grid)
// rounded up; defaults 200 m2/unit and 20 m max travel on a square
// grid (spacing = travel*sqrt(2)). 0 on invalid input.
int extinguishersRequired(double floorAreaM2, double coverageM2PerUnit = 200.0,
                          double maxTravelM = 20.0);
// Emergency-light illuminance (lux) on the floor from a point source
// of intensityCd at heightM, horizontal offsetM away:
// E = I*cos^3(theta)/h^2. 0 on invalid input.
double emergencyLuxAt(double intensityCd, double heightM, double offsetM);
// Exit-sign viewing distance (m): letterHeightMm * factor / 1000
// (factor 200 internally-illuminated planning value). 0 invalid.
double signViewingDistanceM(double letterHeightMm, double factor = 200.0);
// Inverse: letter height (mm) needed for a viewing distance.
// nullopt on invalid input.
std::optional<double> requiredLetterHeightMm(double distanceM,
                                             double factor = 200.0);
// Battery duration (h): Ah*V*efficiency / loadW. 0 on invalid input.
double batteryDurationH(double capacityAh, double voltageV, double loadW,
                        double efficiency01 = 0.85);
// Inverse: capacity (Ah) for a target duration. nullopt invalid.
std::optional<double> requiredBatteryAh(double targetH, double voltageV,
                                        double loadW,
                                        double efficiency01 = 0.85);

struct EgressZone {
    std::string id = "HALL1";
    double floorAreaM2 = 400.0;
    double m2PerPerson = 2.0;        // occupant-load factor
    double ceilingM = 6.0;
    double clearHeightM = 2.5;       // smoke layer must stay above
    FireGrowth growth = FireGrowth::Fast;
    double designHrrKw = 1000.0;     // HRR at which ASET is judged
    double detectionS = 30.0;
    double alarmS = 10.0;
    double preMovementS = 60.0;
    double travelDistanceM = 30.0;
    double maxTravelM = 45.0;        // caller/code limit
    double crowdDensityPerM2 = 0.5;  // along the escape route
    int exitCount = 2;
    double totalExitWidthM = 3.2;    // summed clear width
    double targetFlowS = 150.0;      // desired flow-through time
    double cableLengthM = 300.0;
    double cableKgPerM = 0.4;
    CableJacket jacket = CableJacket::Lszh;
    int extinguishersInstalled = 3;
    double emergencyIntensityCd = 120.0;
    double emergencyHeightM = 3.0;
    double emergencyOffsetM = 6.0;   // worst point from a fitting
    double minEmergencyLux = 1.0;    // escape-route planning floor
    double signLetterMm = 150.0;
    double signDistanceM = 25.0;     // farthest viewer of the sign
    double batteryAh = 17.0;
    double batteryV = 24.0;
    double emergencyLoadW = 60.0;
    double requiredBatteryH = 3.0;
};
IssueList validateEgressZone(const EgressZone& z);

struct EgressZonePlan {
    std::string id;
    bool ok = false;
    double occupants = 0.0;
    int exitsRequiredCount = 0;
    double timeToDesignFireS = 0.0;
    std::optional<double> asetS;
    double rsetSValue = 0.0;
    std::optional<double> marginS;       // ASET - RSET
    std::optional<double> flowTimeSValue;
    std::optional<double> requiredWidthM;
    double fireLoadMj = 0.0;
    double fireLoadDensityMjM2Value = 0.0;
    int extinguishersRequiredCount = 0;
    double emergencyLux = 0.0;
    double signViewingM = 0.0;
    double batteryH = 0.0;
    IssueList issues;
};

struct EgressPlan {
    bool ok = false;
    std::vector<EgressZonePlan> zones;  // input order, invalid excluded
    double worstMarginS = 0.0;          // smallest ASET-RSET margin
    std::string worstZoneId;
    double totalOccupants = 0.0;
    double totalFireLoadMj = 0.0;
    IssueList issues;  // aggregated (zone issues + plan-level)
};
EgressPlan planEgress(const std::vector<EgressZone>& zones);

std::string egressCsv(const EgressPlan& plan);
std::string egressJson(const EgressPlan& plan);
std::string egressReportText(const EgressPlan& plan);
std::string explainEgressAI(const EgressPlan& plan);

}  // namespace lumen::led16
