#pragma once
// LUMEN hal17 -- overhead cable-span (catenary) planning.
//
// hal9 planned cable runs on the ground and hal15 the floor
// crossing; a loom flown between towers, across a stage, or picked
// from a truss instead hangs in a catenary. This module plans that
// hang with the parabolic approximation: tension from cable weight,
// span and sag, mid-span clearance over heads/vehicles, support
// resultant, and the longest span a tension rating allows at a
// given sag ratio. Lateral wind load per metre can be folded into
// the effective weight.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here
// rigs, tensions or certifies a span, measures sag, opens a
// device/socket, transmits DMX/RF/network traffic, or enables
// output. The parabolic approximation and allowable-tension
// fraction are labelled planning heuristics, not a rigger's design
// or a substitute for cable/steel ratings and a competent person's
// sign-off. An unknown cable mass, sag or tension rating never
// passes silently. No wall clock.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal17 {

// Total cable mass of a run: length * kg/m * cable count.
// Invalid -> 0.
[[nodiscard]] double spanCableMassKg(double lengthM, double kgPerM,
                                     int cableCount = 1);
// Weight per metre of span (N/m) from kg/m and count. Invalid -> 0.
[[nodiscard]] double spanWeightNPerM(double kgPerM, int cableCount = 1);
// Effective load per metre combining vertical weight and lateral
// wind: sqrt(w^2 + wind^2). Invalid -> 0.
[[nodiscard]] double effectiveLoadNPerM(double weightNPerM,
                                        double windNPerM);
// Horizontal tension, parabolic approximation T = w*L^2/(8*sag).
// Invalid (incl. sag <= 0: a bar-tight span) -> 0.
[[nodiscard]] double spanTensionN(double loadNPerM, double lengthM,
                                  double sagM);
// Inverse: sag a given tension produces, w*L^2/(8*T). Invalid -> 0.
[[nodiscard]] double sagForTensionM(double loadNPerM, double lengthM,
                                    double tensionN);
// Sag as a fraction of span. Invalid -> 0.
[[nodiscard]] double sagRatio(double sagM, double lengthM);
// Lowest point height: attach height - sag. Invalid -> 0.
[[nodiscard]] double midspanHeightM(double attachHeightM, double sagM);
// Resultant a support feels: sqrt(T^2 + (w*L/2)^2) (horizontal
// tension plus its half of the vertical load). Invalid -> 0.
[[nodiscard]] double supportResultantN(double tensionN, double loadNPerM,
                                       double lengthM);
// Longest span whose tension stays at the rating when sag is held
// at sagRatio of span: L = 8*ratio*T/w. Invalid -> 0.
[[nodiscard]] double maxSpanForTensionM(double loadNPerM, double ratio,
                                        double tensionRatingN);

struct SpanRun {
    std::string id;
    double lengthM = 0.0;        // support to support, 0 = unknown
    double cableKgPerM = 0.0;    // per cable, 0 = unknown
    int cableCount = 1;
    double attachHeightM = 0.0;  // lower support height, 0 = unknown
    double sagM = 0.0;           // planned mid-span sag, 0 = unknown
    double tensionRatingN = 0.0; // weakest element, 0 = unknown
    double requiredClearanceM = 0.0;  // over heads/vehicles, 0 = unstated
    double windNPerM = 0.0;      // lateral wind load heuristic
    bool critical = false;       // show stops / hazard if it comes down
    bool safetyBond = false;     // secondary retention planned
};

struct SpanSpec {
    std::string id;
    double maxSagRatio = 0.06;        // planning heuristic ceiling
    double allowableTensionFraction = 0.5;  // of rating, heuristic
};

enum class SpanVerdict { Ready, Tight, Overloaded, Unsafe };
[[nodiscard]] const char* spanVerdictName(SpanVerdict v);

struct SpanEvaluation {
    double totalCableMassKg = 0.0;
    double maxTensionN = 0.0;
    double worstTensionUtilization = 0.0;  // tension / rating
    double worstSagRatio = 0.0;
    double lowestClearanceM = 0.0;  // min mid-span height (0 if none)
    int runs = 0;
    SpanVerdict verdict = SpanVerdict::Ready;
    std::vector<hal2::Issue> issues;
};

class SpanPlan {
public:
    void setSpec(const SpanSpec& s) { spec_ = s; }
    [[nodiscard]] const SpanSpec& spec() const { return spec_; }

    bool addRun(const SpanRun& run, std::string* error = nullptr);
    bool removeRun(const std::string& id);
    [[nodiscard]] const std::vector<SpanRun>& runs() const { return runs_; }
    [[nodiscard]] const SpanRun* findRun(const std::string& id) const;

    [[nodiscard]] SpanEvaluation evaluate() const;

    // What-ifs (copies): re-sag one run (more sag = less tension,
    // less clearance), fit safety bonds everywhere, drop a run, or
    // tighten/loosen the allowable tension fraction.
    [[nodiscard]] SpanPlan withSagForRun(const std::string& id,
                                         double sagM) const;
    [[nodiscard]] SpanPlan withSafetyBonds() const;
    [[nodiscard]] SpanPlan withoutRun(const std::string& id) const;
    [[nodiscard]] SpanPlan withAllowableTensionFraction(double f) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    SpanSpec spec_;
    std::vector<SpanRun> runs_;
};

}  // namespace lumen::hal17
