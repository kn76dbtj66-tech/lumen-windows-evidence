#pragma once
// Signal-integrity planning (demo-mode arithmetic): optical/copper link
// budget, jitter/eye budget, Gaussian Q-factor BER, repeater placement
// and redundant-path diversity. Losses and powers are caller-supplied
// planning values; nothing is transmitted, measured or switched.
#include "lumen/led11/common.hpp"

namespace lumen::led11 {

// -------------------------------------------------------------- link budget
struct LinkSpec {
    std::string id;
    double lengthM = 300.0;
    double attenuationDbPerKm = 0.35;  // e.g. single-mode fibre ~0.35, OM4 ~3
    int connectors = 4;
    double connectorLossDb = 0.5;
    int splices = 2;
    double spliceLossDb = 0.1;
    double txPowerDbm = -2.0;
    double rxSensitivityDbm = -14.0;   // at the target BER
    double requiredMarginDb = 3.0;     // ageing/repair reserve demanded
};
struct LinkBudget {
    bool ok = false;
    double fiberLossDb = 0.0, fixedLossDb = 0.0, totalLossDb = 0.0;
    double receivedDbm = 0.0;
    double marginDb = 0.0;             // received - sensitivity
    double spareDb = 0.0;              // margin - requiredMargin
    bool meetsMargin = false;
    IssueList issues;
};
IssueList validateLink(const LinkSpec& link);
LinkBudget analyzeLink(const LinkSpec& link);
// Longest run that still holds requiredMarginDb:
// (tx - sensitivity - requiredMargin - fixedLoss) / attenuation.
// nullopt when fixed losses alone bust the budget or attenuation <= 0
// with a finite budget already exceeded; infinite-length media
// (attenuation 0, budget met) -> nullopt too (unbounded, not a number).
std::optional<double> maxLinkLengthM(const LinkSpec& link);
// dBm <-> mW (invalid/non-finite -> 0; mW <= 0 -> -inf sentinel avoided: 0
// only via dbmToMw of very low power; mwToDbm(<=0) returns quiet NaN-free
// -300 floor documented here).
double dbmToMw(double dbm);
double mwToDbm(double mw);

// ------------------------------------------------------------ jitter / eye
struct JitterSpec {
    double bitrateGbps = 10.3125;      // e.g. 10G Ethernet line rate
    std::vector<double> randomPs;      // RMS random-jitter contributors
    std::vector<double> deterministicPs;  // peak-to-peak DJ contributors
    double berQ = 7.034;               // Q at BER 1e-12 (see qForBer)
};
struct JitterBudget {
    bool ok = false;
    double unitIntervalPs = 0.0;       // 1000 / Gbps
    double randomRmsPs = 0.0;          // RSS of random contributors
    double deterministicPpPs = 0.0;    // linear sum of DJ
    double totalPpPs = 0.0;            // DJ + 2*Q*RJ (dual-Dirac model)
    double totalUi01 = 0.0;            // totalPp / UI
    double eyeOpening01 = 0.0;         // 1 - totalUi (can go negative)
    IssueList issues;
};
JitterBudget analyzeJitter(const JitterSpec& spec);
// Fastest bitrate whose eye stays >= minEye01 with this absolute jitter:
// UI >= totalPp/(1-minEye). Invalid -> nullopt.
std::optional<double> maxBitrateGbps(double totalJitterPpPs, double minEye01);

// ------------------------------------------------------------------- BER/Q
// BER = 0.5*erfc(Q/sqrt(2)) for a Gaussian eye. Q < 0 -> 0.5+ symmetry
// handled by erfc directly; invalid -> 0.
double berForQ(double q);
// Inverse by bisection on Q in [0, 15]; target must be in (0, 0.5).
std::optional<double> qForBer(double ber);

// --------------------------------------------------------------- repeaters
struct RepeaterPlan {
    bool ok = false;
    int segments = 0;
    int repeaters = 0;                 // segments - 1
    double segmentLengthM = 0.0;       // evenly spaced
    std::vector<double> positionsM;    // distance of each repeater from source
    IssueList issues;
};
// Minimum repeaters so no segment exceeds maxSegmentM, evenly spaced.
RepeaterPlan planRepeaters(double totalLengthM, double maxSegmentM);

// --------------------------------------------------------- redundant paths
struct PathPair {
    LinkSpec primary{};
    LinkSpec secondary{};
    double sharedLengthM = 0.0;        // common conduit/route portion
};
struct DiversityReport {
    bool ok = false;
    LinkBudget primary, secondary;
    double disjoint01 = 0.0;           // 1 - shared/min(lenA,lenB)
    double worstMarginDb = 0.0;
    bool bothMeetMargin = false;
    IssueList issues;                  // warns on shared route / weak leg
};
DiversityReport analyzeDiversity(const PathPair& pair);

std::string linkCsv(const std::vector<LinkSpec>& links);
std::string signalJson(const LinkSpec& link, const LinkBudget& budget,
                       const JitterBudget& jitter);
std::string signalReport(const LinkSpec& link, const LinkBudget& budget,
                         const JitterBudget& jitter,
                         const RepeaterPlan& repeaters);
std::string explainSignalAI(const LinkBudget& budget, const JitterBudget& jitter);

}  // namespace lumen::led11
