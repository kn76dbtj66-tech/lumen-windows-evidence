#pragma once
// LUMEN hal8 -- rack / enclosure thermal planning (depth layer).
//
// hal6 checked PoE budgets and cable lengths; this module plans the heat
// side of a node/adapter rack: duty-cycle heat load, airflow needed for a
// target temperature rise (with altitude air-density derating), per-device
// ambient margin and output derating above a knee temperature, fan-failure
// what-if (N-1), and BTU/h for venue HVAC hand-off. Planning heuristics
// (well-mixed air model), labelled as estimates.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here reads a
// sensor, drives a fan, opens a device, or enables output.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal8 {

[[nodiscard]] double wattsToBtuPerHour(double watts);
// Relative air density vs sea level (barometric approximation), 0..~1.1.
[[nodiscard]] double airDensityFactor(double altitudeM);
// Airflow (CFM) to remove `watts` with `deltaTC` rise at `altitudeM`:
// CFM = 1.76 * W / deltaT at sea level, scaled by 1/density.
// Non-positive deltaT returns +inf.
[[nodiscard]] double requiredAirflowCfm(double watts, double deltaTC, double altitudeM);
// Inverse: temperature rise for a given airflow. Zero airflow -> +inf.
[[nodiscard]] double temperatureRiseC(double watts, double cfm, double altitudeM);

struct HeatSource {
    std::string id;
    double watts = 10.0;            // nameplate / measured draw
    double dutyCycle = 1.0;         // 0..1 average fraction
    double maxAmbientC = 50.0;      // rated ambient ceiling
    double derateStartC = 40.0;     // above this, capacity derates
    double deratePerC = 0.02;       // capacity fraction lost per degC
    [[nodiscard]] double effectiveWatts() const { return watts * dutyCycle; }
};

// Remaining capacity fraction 0..1 at an ambient temperature.
[[nodiscard]] double deratedCapacity(const HeatSource& s, double ambientC);

struct Enclosure {
    double ambientC = 25.0;         // room / venue air outside the rack
    double altitudeM = 0.0;
    double fanCfmEach = 50.0;       // per-fan rated airflow
    int fanCount = 2;
    double targetInternalC = 40.0;  // planning target inside the rack
};

enum class ThermalVerdict { Cool, Warm, Hot, Overheated };
[[nodiscard]] const char* thermalVerdictName(ThermalVerdict v);

struct SourceThermal {
    std::string id;
    double effectiveWatts = 0.0;
    double marginC = 0.0;           // maxAmbientC - internalC (negative = over)
    double capacity = 1.0;          // deratedCapacity at internalC
};

struct ThermalReport {
    double totalHeatW = 0.0;
    double totalBtuPerHour = 0.0;
    double airflowCfm = 0.0;        // fans actually counted in this report
    double internalC = 0.0;         // ambient + rise (capped reporting at +inf-safe)
    double requiredCfmForTarget = 0.0;
    ThermalVerdict verdict = ThermalVerdict::Cool;
    std::vector<SourceThermal> sources;  // worst margin first
    std::vector<hal2::Issue> issues;
};

class ThermalPlan {
public:
    bool addSource(const HeatSource& s, std::string* error = nullptr);
    bool removeSource(const std::string& id);
    [[nodiscard]] const std::vector<HeatSource>& sources() const { return sources_; }
    void setEnclosure(const Enclosure& e) { enclosure_ = e; }
    [[nodiscard]] const Enclosure& enclosure() const { return enclosure_; }
    [[nodiscard]] double totalHeatW() const;
    [[nodiscard]] double peakHeatW() const;  // dutyCycle ignored (all full on)

    // Evaluate with `fansRunning` fans (default: all). N-1 what-if is
    // evaluate(fanCount-1); a verdict that only holds with every fan is
    // flagged in validate() as no fan redundancy.
    [[nodiscard]] ThermalReport evaluate() const;
    [[nodiscard]] ThermalReport evaluateWithFans(int fansRunning) const;
    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    std::vector<HeatSource> sources_;
    Enclosure enclosure_;
};

}  // namespace lumen::hal8
