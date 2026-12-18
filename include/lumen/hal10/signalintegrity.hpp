#pragma once
// LUMEN hal10 -- DMX/RS-485 signal-integrity planning (depth layer).
//
// hal3 modelled frame timing on the wire; this module models whether the
// waveform survives the cable: propagation delay, termination reflection
// coefficient / VSWR / return loss, stub-length limit from driver rise
// time, cable-capacitance RC rise-time degradation vs the bit period,
// attenuation accumulation, and whole-chain checks (mixed characteristic
// impedance, missing/double termination).
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here opens
// a device, drives a transceiver, measures a waveform, transmits, or
// enables output. Thresholds are documented planning heuristics, not a
// substitute for an oscilloscope / eye measurement on the real rig.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal10 {

// One-way propagation delay. velocityFactor is clamped to (0.1, 1];
// non-positive length -> 0.
[[nodiscard]] double propagationDelayNs(double lengthM, double velocityFactor);
// Reflection coefficient Gamma = (Zload - Z0) / (Zload + Z0).
// Degenerate impedances (either <= 0, except a 0-ohm short) -> 1 (open).
[[nodiscard]] double reflectionCoefficient(double loadOhms, double characteristicOhms);
// (1+|Gamma|)/(1-|Gamma|); +infinity when |Gamma| >= 1.
[[nodiscard]] double vswr(double gamma);
// -20*log10|Gamma| dB; +infinity for a perfect match, 0 for |Gamma| >= 1.
[[nodiscard]] double returnLossDb(double gamma);
// Planning stub limit: a stub is "short" while its round trip stays well
// inside the driver rise time; heuristic limit = riseTime * v / 10.
[[nodiscard]] double stubLimitM(double driverRiseNs, double velocityFactor);
// 10-90% RC rise time 2.2*R*C for total cable capacitance.
[[nodiscard]] double rcRiseTimeNs(double sourceOhms, double capacitancePf);

struct SignalSegment {
    std::string id;
    double lengthM = 50.0;
    double characteristicOhms = 120.0;  // DMX cable nominal
    double terminationOhms = 120.0;     // <= 0 means unterminated (open end)
    double stubM = 0.0;                 // longest unterminated branch
    double capacitancePfPerM = 45.0;
    double velocityFactor = 0.66;
    double driverRiseNs = 100.0;
    double sourceOhms = 60.0;           // effective driver source resistance
    double baud = 250000.0;             // DMX512
    double attenuationDbPer100m = 3.0;  // planning estimate at signal freq
};

enum class SignalVerdict { Clean, Marginal, Degraded, Unusable };
[[nodiscard]] const char* signalVerdictName(SignalVerdict v);

struct SegmentEvaluation {
    double delayNs = 0.0;
    double gamma = 0.0;
    double vswr = 1.0;
    double returnLossDb = 0.0;
    double totalCapacitancePf = 0.0;
    double rcRiseNs = 0.0;
    double effectiveRiseNs = 0.0;   // RSS of driver and RC rise times
    double bitPeriodNs = 0.0;
    double riseFraction = 0.0;      // effectiveRise / bitPeriod
    double stubLimitM = 0.0;
    double stubFraction = 0.0;      // stub / stubLimit (0 when no stub)
    double attenuationDb = 0.0;
    SignalVerdict verdict = SignalVerdict::Clean;
    std::vector<hal2::Issue> issues;
};

// Verdict heuristics: unterminated or |Gamma| > 0.5, rise fraction > 0.5,
// or stub > 2x limit -> Unusable; any other error -> Degraded; any
// warning -> Marginal; else Clean.
[[nodiscard]] SegmentEvaluation evaluateSegment(const SignalSegment& segment);

// One daisy chain: an ordered set of segments expected to carry exactly
// one termination, at the far end.
class SignalPlan {
public:
    bool addSegment(const SignalSegment& segment, std::string* error = nullptr);
    bool removeSegment(const std::string& id);
    [[nodiscard]] const std::vector<SignalSegment>& segments() const { return segments_; }
    [[nodiscard]] const SignalSegment* findSegment(const std::string& id) const;

    [[nodiscard]] double totalLengthM() const;
    [[nodiscard]] double totalDelayNs() const;
    [[nodiscard]] std::size_t terminatedCount() const;
    // Worst verdict first, then highest rise fraction; nullopt when empty.
    [[nodiscard]] std::optional<std::string> worstSegmentId() const;
    // What-if copy: termination only on the final segment (plan unchanged).
    [[nodiscard]] SignalPlan withProperTermination(double ohms = 120.0) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    std::vector<SignalSegment> segments_;
};

}  // namespace lumen::hal10
