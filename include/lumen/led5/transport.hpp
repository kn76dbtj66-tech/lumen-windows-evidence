#pragma once
// Signal transport & distribution planning: video-format bandwidth, medium
// rate/length limits, end-to-end chain analysis (bottleneck, headroom,
// latency), redundancy graph analysis (paths, single points of failure,
// diverse pair), stock-cable selection and fiber optical power budget.
// Planning arithmetic only -- nothing is transmitted (demo mode).
#include "lumen/led5/common.hpp"

namespace lumen::led5 {

enum class Chroma { Rgb444, Yuv422, Yuv420 };
const char* toString(Chroma c);
// Bits carried per pixel at the given component depth (8/10/12/16).
double bitsPerPixel(Chroma c, int bitDepth);

struct VideoFormat {
    int width = 1920;
    int height = 1080;
    double fps = 60.0;
    int bitDepth = 8;
    Chroma chroma = Chroma::Rgb444;
};
// Active-video bit rate. `overheadPct` covers blanking/encoding overhead
// (e.g. ~10% is a common planning allowance); returns 0 for invalid input.
double rawBitrateGbps(const VideoFormat& f, double overheadPct = 0.0);
IssueList validateFormat(const VideoFormat& f);
// Highest fps of `f` that fits `linkGbps` (0 if the link/format is invalid).
double maxFpsForLink(const VideoFormat& f, double linkGbps,
                     double overheadPct = 0.0);
// Least-subsampled chroma (444 -> 422 -> 420) that fits, if any.
std::optional<Chroma> suggestChroma(const VideoFormat& f, double linkGbps,
                                    double overheadPct = 0.0);

enum class Medium {
    HdmiCopper,
    HdmiActiveOptical,
    DisplayPortCopper,
    SdiCoax,        // 12G-SDI class coax
    Cat5e,          // HDBaseT / 1G-class twisted pair
    Cat6a,          // 10G-class twisted pair
    FiberMultiMode,
    FiberSingleMode,
};
const char* toString(Medium m);
struct MediumSpec {
    double maxGbps = 0.0;
    double maxLengthM = 0.0;        // at maxGbps
    double propagationNsPerM = 5.0;
};
MediumSpec mediumSpec(Medium m);
// Planning length limit at a required rate: copper derates steeply with
// rate, fiber barely. 0 when the rate exceeds the medium outright.
double maxLengthAtRateM(Medium m, double requiredGbps);

// ------------------------------------------------------------------- chain
struct Hop {
    std::string id;
    std::string from;
    std::string to;
    Medium medium = Medium::FiberSingleMode;
    double lengthM = 0.0;
    double capacityGbps = 0.0;   // 0 = use the medium's maximum
    double deviceLatencyMs = 0.0;  // converter/processor latency at this hop
};
struct HopResult {
    std::string id;
    double requiredGbps = 0.0;
    double capacityGbps = 0.0;
    double utilisation = 0.0;    // required / capacity (0..>1)
    double maxLengthM = 0.0;
    bool lengthOk = false;
    bool rateOk = false;
    double latencyMs = 0.0;      // device + propagation
};
struct ChainReport {
    std::vector<HopResult> hops;  // input order
    double requiredGbps = 0.0;
    double totalLatencyMs = 0.0;
    double latencyFrames = 0.0;   // at the format fps
    std::string bottleneckHopId;  // highest utilisation (first on ties)
    double worstUtilisation = 0.0;
    double minHeadroomPct = 0.0;  // (1 - worstUtilisation) * 100
    bool ok = false;              // no errors
    IssueList issues;
};
// Analyse a linear chain source -> ... -> wall for one video format.
// `warnUtilisation` flags hops running hot (default 85%).
ChainReport analyzeChain(const std::vector<Hop>& hops, const VideoFormat& f,
                         double overheadPct = 10.0,
                         double warnUtilisation = 0.85);

// -------------------------------------------------------------- redundancy
struct RedundancyReport {
    std::size_t pathCount = 0;       // simple source->sink paths (capped)
    bool pathCountCapped = false;
    double shortestLatencyMs = 0.0;  // device+propagation of the best path
    std::vector<std::string> shortestPath;  // hop ids
    // Interior nodes / hops whose removal disconnects source from sink.
    std::vector<std::string> spofNodes;
    std::vector<std::string> spofHops;
    // True when two paths share no interior node and no hop.
    bool diversePairExists = false;
    IssueList issues;
};
// Directed-graph redundancy between `source` and `sink`. Enumeration is
// capped (default 256 paths) so pathological graphs stay bounded; SPOF
// detection is exact (removal + reachability) regardless of the cap.
RedundancyReport analyzeRedundancy(const std::vector<Hop>& hops,
                                   const std::string& source,
                                   const std::string& sink,
                                   std::size_t maxPaths = 256);

// ------------------------------------------------------------------- cables
struct CableRun {
    std::string id;
    double routeLengthM = 0.0;  // measured route, before slack/service loop
};
struct CableChoice {
    std::string runId;
    double neededM = 0.0;   // route * (1+slack) + service loop
    double stockM = 0.0;    // chosen stock length (0 = nothing long enough)
    double wasteM = 0.0;
};
struct CablePlan {
    std::vector<CableChoice> choices;  // input order
    // (stock length, count) sorted by length; only lengths actually used.
    std::vector<std::pair<double, std::size_t>> shoppingList;
    double totalStockM = 0.0;
    double totalWasteM = 0.0;
    IssueList issues;
};
// Pick the shortest stock cable covering each run plus slack/service loop.
CablePlan planCables(const std::vector<CableRun>& runs,
                     std::vector<double> stockLengthsM, double slackPct = 10.0,
                     double serviceLoopM = 1.0);

// -------------------------------------------------------------------- fiber
struct FiberBudgetInput {
    double txPowerDbm = -3.0;
    double rxSensitivityDbm = -14.0;
    double attenuationDbPerKm = 0.35;  // single-mode @1310nm planning value
    double lengthKm = 0.3;
    int connectorPairs = 4;
    double connectorLossDb = 0.3;
    int splices = 0;
    double spliceLossDb = 0.1;
    double requiredMarginDb = 3.0;
};
struct FiberBudget {
    double totalLossDb = 0.0;
    double receivedDbm = 0.0;
    double marginDb = 0.0;        // received - sensitivity
    double maxLengthKm = 0.0;     // length at which margin == required
    bool ok = false;              // margin >= requiredMarginDb
    IssueList issues;
};
FiberBudget fiberBudget(const FiberBudgetInput& in);

// ------------------------------------------------------------------- export
std::string chainToCsv(const ChainReport& r);
std::string chainToJson(const ChainReport& r);
std::string cablePlanToCsv(const CablePlan& p);
std::string transportReportText(const ChainReport& chain,
                                const RedundancyReport& redundancy);
// AI hook (read/suggest/explain only): plain-language summary + next steps.
std::string explainTransport(const ChainReport& chain,
                             const RedundancyReport& redundancy);

}  // namespace lumen::led5
