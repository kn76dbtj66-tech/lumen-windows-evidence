#pragma once
// Power-quality planning (demo-mode arithmetic): harmonic distortion,
// true power factor, triplen neutral current, inrush staggering, UPS
// runtime and generator sizing. Currents/loads are caller-supplied
// planning values; nothing is switched, measured or energised. This is
// sizing arithmetic, not an electrical-design substitute.
#include "lumen/led11/common.hpp"

namespace lumen::led11 {

// --------------------------------------------------------------- harmonics
// One harmonic order's per-phase RMS current (order 1 = fundamental).
struct Harmonic { int order = 1; double amps = 0.0; };
struct HarmonicReport {
    bool ok = false;
    double fundamentalA = 0.0;
    double rmsA = 0.0;                 // sqrt(sum Ih^2), all orders
    double thd01 = 0.0;                // sqrt(sum_{h>1} Ih^2) / I1
    double distortionPf01 = 0.0;       // 1/sqrt(1+THD^2)
    double triplenRmsA = 0.0;          // per-phase RSS of orders 3,9,15,...
    double neutralA = 0.0;             // balanced 3-phase: 3 * triplenRms
    IssueList issues;                  // duplicates/invalid excluded+counted
};
HarmonicReport analyzeHarmonics(const std::vector<Harmonic>& harmonics);
// True PF = displacement PF * distortion PF. Inputs clamped to [0,1].
double truePowerFactor(double displacementPf01, double thd01);
// Apparent power for a balanced three-phase load: sqrt(3)*Vll*I.
double threePhaseKva(double voltsLineLine, double ampsPerPhase);
double threePhaseKw(double voltsLineLine, double ampsPerPhase, double pf01);
// Per-phase current for a kW load; invalid (V<=0, pf<=0) -> 0.
double threePhaseAmps(double kw, double voltsLineLine, double pf01);

// ------------------------------------------------------------------ inrush
struct InrushSpec {
    double peakAmpsPerCabinet = 60.0;  // cold-start peak, one cabinet
    double decayTauMs = 5.0;           // exponential decay time constant
    double limitAmps = 400.0;          // breaker/feeder peak budget
    int cabinets = 40;
};
struct InrushPlan {
    bool ok = false;
    double i2tPerCabinet = 0.0;        // A^2 s = Ipeak^2 * tau/2
    int maxSimultaneous = 0;           // floor(limit / peak)
    int staggerGroups = 0;             // ceil(cabinets / maxSimultaneous)
    double groupPeakAmps = 0.0;        // largest group's summed peak
    bool singleCabinetExceeds = false; // even one cabinet busts the limit
    IssueList issues;
};
InrushPlan planInrush(const InrushSpec& spec);
// Minimum stagger delay between groups so the previous group's inrush
// has decayed to residual01 of peak: tau * ln(1/residual). Invalid -> 0.
double staggerDelayMs(double decayTauMs, double residual01);

// --------------------------------------------------------------------- UPS
struct UpsSpec {
    double batteryWh = 10000.0;        // nameplate stored energy
    double depthOfDischarge01 = 0.8;  // usable fraction
    double inverterEfficiency01 = 0.92;
    double loadW = 5000.0;
};
IssueList validateUps(const UpsSpec& ups);
double upsUsableWh(const UpsSpec& ups);          // Wh*DoD*efficiency
double upsRuntimeHours(const UpsSpec& ups);      // usable / load
// Nameplate Wh needed for targetHours at this load/DoD/efficiency.
std::optional<double> upsBatteryWhForRuntime(const UpsSpec& ups,
                                             double targetHours);
// Battery blocks in series for a DC bus: ceil(busV / blockV).
std::optional<int> batteryBlocksInSeries(double busVolts, double blockVolts);

// --------------------------------------------------------------- generator
struct GeneratorSpec {
    double loadKw = 80.0;
    double loadPf01 = 0.9;
    double maxLoading01 = 0.8;         // don't size to run at 100%
    double altitudeDerate01 = 1.0;     // multiplier <= 1 (e.g. 0.94)
    double temperatureDerate01 = 1.0;  // multiplier <= 1
    double fuelLitresPerKwh = 0.27;    // at planned load
    double tankLitres = 200.0;
};
struct GeneratorPlan {
    bool ok = false;
    double loadKva = 0.0;
    double requiredNameplateKva = 0.0; // loadKva / (loading*derates)
    double fuelLitresPerHour = 0.0;    // loadKw * L/kWh
    double runtimeHours = 0.0;         // tank / consumption
    IssueList issues;
};
GeneratorPlan planGenerator(const GeneratorSpec& spec);
// Fuel for a show of showHours plus reserve01 extra; invalid -> 0.
double fuelForShowLitres(const GeneratorSpec& spec, double showHours,
                         double reserve01);

std::string harmonicsCsv(const std::vector<Harmonic>& harmonics);
std::string powerJson(const HarmonicReport& harmonics, const InrushPlan& inrush,
                      const UpsSpec& ups, const GeneratorPlan& generator);
std::string powerReport(const HarmonicReport& harmonics, const InrushPlan& inrush,
                        const UpsSpec& ups, const GeneratorPlan& generator);
std::string explainPowerAI(const HarmonicReport& harmonics,
                           const InrushPlan& inrush,
                           const GeneratorPlan& generator);

}  // namespace lumen::led11
