#pragma once
// LUMEN hal12 -- low-voltage DC distribution planning (nodes/adapters).
//
// hal9 planned the mains feed; the last metres to a network node, splitter
// or adapter are usually 12/24/48 V DC, where voltage drop, not current,
// is what bites. This module plans that hop: AWG resistance vs temperature,
// loop drop and voltage at the load, the gauge a drop budget actually
// needs, heuristic ampacity, standard fuse sizing, upstream/downstream
// selectivity margin, battery runtime with Peukert correction, input-
// capacitor inrush, and reverse-polarity protection drop.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here
// energises a bus, blows or selects a real fuse, charges a battery,
// switches a load, transmits, or enables output. Ampacity/fuse figures
// are labelled planning heuristics, not an electrical design or a
// substitute for the equipment manuals and a qualified electrician.
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal12 {

enum class ConductorMaterial { Copper, Aluminium };
[[nodiscard]] const char* conductorMaterialName(ConductorMaterial m);

// AWG conductor diameter/area from the defining geometric series
// (d = 0.127 mm * 92^((36-AWG)/39)). Supported AWG 0..30; else 0.
[[nodiscard]] double awgDiameterMm(int awg);
[[nodiscard]] double awgAreaMm2(int awg);
// Resistance of ONE conductor. Temperature-corrected resistivity
// (Cu 1.724e-8 ohm*m @20C, alpha 0.00393; Al 2.82e-8, alpha 0.00403).
[[nodiscard]] double wireResistanceOhm(int awg, double lengthM,
                                       double tempC = 20.0,
                                       ConductorMaterial m = ConductorMaterial::Copper);
// Out-and-back loop resistance (the drop a DC load actually sees).
[[nodiscard]] double loopResistanceOhm(int awg, double lengthM,
                                       double tempC = 20.0,
                                       ConductorMaterial m = ConductorMaterial::Copper);
// Heuristic ampacity table (free-air-ish planning values, interpolated
// geometrically between tabulated gauges). Not a wiring-code rating.
[[nodiscard]] double ampacityA(int awg);

[[nodiscard]] double voltageDropV(double loadA, double loopResistanceOhm,
                                  double extraSeriesOhm = 0.0);
[[nodiscard]] double voltageAtLoadV(double supplyV, double loadA, int awg,
                                    double lengthM, double tempC = 20.0,
                                    double extraSeriesOhm = 0.0,
                                    ConductorMaterial m = ConductorMaterial::Copper);
// Thinnest gauge (largest AWG number) whose loop drop keeps the load at
// or above minLoadV; nullopt when even AWG 0 cannot, or inputs invalid.
[[nodiscard]] std::optional<int> requiredAwg(double supplyV, double minLoadV,
                                             double loadA, double lengthM,
                                             double tempC = 20.0,
                                             double extraSeriesOhm = 0.0,
                                             ConductorMaterial m = ConductorMaterial::Copper);

// Next standard fuse rating at or above the requirement (heuristic
// preferred-value series); 0 when beyond the table / invalid.
[[nodiscard]] double nextStandardFuseA(double requiredA);
// Recommended fuse for a continuous load: 1.25x headroom, rounded up to
// the standard series.
[[nodiscard]] double recommendedFuseA(double loadA, double headroomFactor = 1.25);
// Selectivity (discrimination) margin: upstream/downstream rating ratio.
// >= ~1.6 is a common planning heuristic for same-family fuses; the real
// answer needs time-current curves, which this module does not have.
[[nodiscard]] double selectivityRatio(double upstreamFuseA, double downstreamFuseA);

// Battery runtime with Peukert correction: capacity is rated over
// ratedHours; faster discharge delivers less. depthOfDischarge 0..1.
[[nodiscard]] double batteryRuntimeH(double capacityAh, double loadA,
                                     double peukertExponent = 1.15,
                                     double depthOfDischarge = 0.8,
                                     double ratedHours = 20.0);
// Input-capacitor inrush: peak I = C * dV/dt, energy = 0.5*C*V^2.
[[nodiscard]] double capacitorInrushPeakA(double capacitanceUf, double supplyV,
                                          double riseTimeUs);
[[nodiscard]] double capacitorEnergyJ(double capacitanceUf, double supplyV);

enum class ReverseProtection { None, SiliconDiode, SchottkyDiode, IdealFet };
[[nodiscard]] const char* reverseProtectionName(ReverseProtection r);
// Series voltage lost to reverse-polarity protection at a load current
// (diode drops are heuristics; ideal FET uses rdsOnOhm).
[[nodiscard]] double reverseProtectionDropV(ReverseProtection r, double loadA,
                                            double rdsOnOhm = 0.01);

struct DcFeed {
    std::string id;
    double supplyV = 24.0;
    double loadA = 2.0;
    double minLoadV = 21.6;   // load browns out below this
    double maxLoadV = 26.4;   // load is over-voltaged above this
    int awg = 18;
    double lengthM = 10.0;    // one-way
    double ambientTempC = 30.0;
    double connectorResistanceOhm = 0.02;  // whole loop, both ends
    ConductorMaterial material = ConductorMaterial::Copper;
    ReverseProtection reverseProtection = ReverseProtection::IdealFet;
    double fuseA = 0.0;          // 0 = not specified (unknown, never passes)
    double upstreamFuseA = 0.0;  // 0 = unknown selectivity
    double batteryAh = 0.0;      // 0 = no battery in the plan
    double peukertExponent = 1.15;
    double requiredRuntimeH = 0.0;  // 0 = no runtime requirement
    bool critical = false;
};

enum class DcVerdict { Healthy, Tight, Starved, Unsafe };
[[nodiscard]] const char* dcVerdictName(DcVerdict v);

struct DcEvaluation {
    double loopResistanceOhm = 0.0;
    double protectionDropV = 0.0;
    double voltageDropV = 0.0;
    double voltageAtLoadV = 0.0;
    double dropPercent = 0.0;         // of supply
    double headroomV = 0.0;           // voltage at load - minLoadV
    double ampacityA = 0.0;
    double wireUtilisation = 0.0;     // load / ampacity
    double recommendedFuseA = 0.0;
    double selectivityRatio = 0.0;    // 0 = unknown
    double runtimeH = -1.0;           // -1 = no battery modelled
    std::optional<int> requiredAwg;   // thinnest gauge meeting minLoadV
    DcVerdict verdict = DcVerdict::Healthy;
    std::vector<hal2::Issue> issues;
};

[[nodiscard]] DcEvaluation evaluateFeed(const DcFeed& feed);

class DcBusPlan {
public:
    bool addFeed(const DcFeed& feed, std::string* error = nullptr);
    bool removeFeed(const std::string& id);
    [[nodiscard]] const std::vector<DcFeed>& feeds() const { return feeds_; }
    [[nodiscard]] const DcFeed* findFeed(const std::string& id) const;

    [[nodiscard]] std::vector<DcEvaluation> evaluateAll() const;
    [[nodiscard]] std::string worstFeedId() const;
    [[nodiscard]] double totalLoadA() const;
    [[nodiscard]] double totalLoadW() const;  // at supply voltage
    [[nodiscard]] int countVerdict(DcVerdict v) const;

    // What-ifs (copies): re-gauge every feed, or move the whole bus to
    // another supply voltage (min/max load window scaled proportionally).
    [[nodiscard]] DcBusPlan withAwg(int awg) const;
    [[nodiscard]] DcBusPlan withSupplyV(double supplyV) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    std::vector<DcFeed> feeds_;
};

}  // namespace lumen::hal12
