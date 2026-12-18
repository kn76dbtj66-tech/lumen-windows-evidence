#pragma once
// Energy curve: short-term level + band balance + onset density over time,
// percentile-normalised to [0,1], smoothed, with slope, build/drop/
// breakdown event detection, per-beat/per-bar aggregation, resampling,
// curve comparison and CSV/JSON round-trip. This is the signal the AI
// Director rides for intensity; it is descriptive only (no DMX output).
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "lumen/audio3/beat_grid.hpp"

namespace lumen::audio3 {

struct EnergyPoint {
    double timeSec = 0.0;
    double rmsDb = -80.0;
    double norm = 0.0;        // percentile-normalised level [0,1]
    double lowRatio = 0.0;    // < 200 Hz energy fraction
    double midRatio = 0.0;    // 200 Hz - 4 kHz
    double highRatio = 0.0;   // > 4 kHz
    double onsetDensity = 0.0;  // flux peaks per second around the point
    double slopePerSec = 0.0;   // d(norm)/dt, smoothed
};

struct EnergyOptions {
    double hopSec = 0.05;        // 20 points/sec
    double smoothSec = 0.5;      // moving-average window for norm/slope
    double floorPercentile = 5.0;
    double ceilPercentile = 95.0;
};

struct EnergyCurve {
    std::vector<EnergyPoint> points;
    double durationSec = 0.0;
    double floorDb = -60.0, ceilDb = 0.0;  // normalisation anchors used

    bool empty() const { return points.empty(); }
    double normAt(double timeSec) const;   // interpolated, clamped at ends
    double rmsDbAt(double timeSec) const;
    double slopeAt(double timeSec) const;
    double meanNorm(double startSec, double endSec) const;
    double maxNorm(double startSec, double endSec) const;
    // Resample norm onto a fixed rate (for UI plots / ML features).
    std::vector<double> resampleNorm(double rateHz) const;
    // Mean norm per interval (beats, bars, phrases...).
    std::vector<double> aggregate(const std::vector<std::pair<double, double>>& spans) const;
    std::vector<double> perBeat(const BeatGrid& grid) const;
};

EnergyCurve extractEnergyCurve(std::span<const float> mono, int sampleRate,
                               EnergyOptions opt = {});
// Build a curve from precomputed onset frames (live / shared analysis).
EnergyCurve energyCurveFromFrames(const std::vector<OnsetFrame>& frames,
                                  EnergyOptions opt = {});

// ---- Events ----------------------------------------------------------------
enum class EnergyEventKind { Build, Drop, Breakdown, Peak, Valley, Plateau };
const char* toString(EnergyEventKind k);
struct EnergyEvent {
    EnergyEventKind kind = EnergyEventKind::Peak;
    double startSec = 0.0, endSec = 0.0;
    double fromNorm = 0.0, toNorm = 0.0;
    double confidence = 0.0;
    std::string provenance;
};
// Rule-based, provenance-carrying: sustained rise = Build; sharp rise to a
// high level = Drop; sharp fall = Breakdown; local extrema = Peak/Valley.
std::vector<EnergyEvent> detectEnergyEvents(const EnergyCurve& curve);

// Level bands for Director intensity mapping.
enum class EnergyLevel { Silent, Low, Medium, High, Peak };
EnergyLevel levelAt(const EnergyCurve& curve, double timeSec);

// ---- Comparison / serialisation ---------------------------------------------
struct CurveComparison {
    double correlation = 0.0;    // Pearson over common resampled grid
    double meanAbsDiff = 0.0;    // mean |a-b| of norm
    double energyRatio = 0.0;    // mean(a)/mean(b)
};
CurveComparison compareEnergyCurves(const EnergyCurve& a, const EnergyCurve& b,
                                    double rateHz = 10.0);
std::string energyCurveToCsv(const EnergyCurve& curve);
bool energyCurveFromCsv(const std::string& csv, EnergyCurve& out, std::string* error = nullptr);
std::string energyCurveToJson(const EnergyCurve& curve, double rateHz = 10.0);
std::string explainEnergyCurve(const EnergyCurve& curve);

}  // namespace lumen::audio3
