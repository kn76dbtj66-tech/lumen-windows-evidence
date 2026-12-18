#pragma once
// LUMEN fixture depth-10: rigging load planning (lumen::fix10).
//
// *** PLANNING MODEL ONLY — NOT A STRUCTURAL / RIGGING DESIGN. ***
// Simple statics for one simply-supported span (truss between two supports,
// or a bar on two points): reactions, shear/moment from entered point and
// distributed loads, utilisation against caller-entered ratings, and two-leg
// bridle tensions. It knows nothing about truss chord/diagonal capacity,
// deflection, dynamics, wind, connections, secondary safety, venue steel or
// local regulations. "Within entered ratings" must NEVER be read as "safe".
// A qualified rigger / structural engineer governs real rigging. Every
// report carries kRiggingDisclaimer. Demo mode only: data, no output.
//
// Unknown stays unknown: a load without entered mass is never counted as
// zero; reactions/moment are then "known loads only" and status is Unknown
// unless the known loads alone already exceed an entered rating.
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix10 {

inline constexpr const char* kRiggingDisclaimer =
    "PLANNING ESTIMATE ONLY - simple statics from user-entered masses/ratings; "
    "NOT a structural or rigging design. Verify with a qualified rigger / "
    "structural engineer and venue data before suspending anything.";

struct PointLoad {
    std::string id;
    std::string label;
    double positionM = 0.0;              // from left support, [0, span]
    std::optional<double> massKg;        // per unit; absent = unknown
    int quantity = 1;
    double dynamicFactor = 1.0;          // caller policy multiplier (>=1 typical)
};

struct DistributedLoad {
    std::string id;
    double fromM = 0.0, toM = 0.0;       // within [0, span], from < to
    std::optional<double> kgPerM;        // absent = unknown
};

struct Span {
    std::string id;
    double lengthM = 0.0;                          // support to support; >0
    std::optional<double> selfMassKg;              // truss/bar own mass (UDL)
    std::optional<double> ratedUdlKgPerM;          // caller-entered rating
    std::optional<double> ratedPointKg;            // max single point load
    std::optional<double> ratedTotalKg;            // max total suspended
    double warnFraction = 0.9;                     // of rating: >= = Warning
};

struct RiggingIssue {
    std::string code;
    std::string detail;
};
[[nodiscard]] std::vector<RiggingIssue> validateRigging(
    const Span& span, const std::vector<PointLoad>& points,
    const std::vector<DistributedLoad>& distributed);

enum class RiggingStatus { Ok, Warning, Over, Unknown };
[[nodiscard]] const char* toString(RiggingStatus s);

struct SpanReport {
    bool valid = false;
    double knownTotalKg = 0.0;       // factored, known loads + known self mass
    int unknownLoads = 0;            // point/distributed/self with unknown mass
    double reactionLeftKg = 0.0;     // known loads only
    double reactionRightKg = 0.0;
    double maxMomentKgM = 0.0;       // known loads only, sampled (see note)
    double maxMomentAtM = 0.0;
    double maxShearKg = 0.0;         // known loads only, absolute
    std::optional<double> heaviestPointKg; // factored, known points only
    // Utilisations vs entered ratings; absent when rating undeclared.
    // With unknown loads these are lower bounds ("at least").
    std::optional<double> udlUtilization;    // (known total/length)/rated UDL
    std::optional<double> pointUtilization;
    std::optional<double> totalUtilization;
    RiggingStatus status = RiggingStatus::Unknown;
    std::vector<RiggingIssue> issues;
    std::string disclaimer = kRiggingDisclaimer;
    std::string modelNote =
        "simply-supported span, static point+UDL loads, moment sampled on a "
        "fine grid; deflection/dynamics/connections not modelled";
};

// Moment (kg·m, sagging positive) and shear (kg) at x from known loads only.
// nullopt when span invalid or x outside [0, length].
[[nodiscard]] std::optional<double> momentAtKgM(
    const Span& span, const std::vector<PointLoad>& points,
    const std::vector<DistributedLoad>& distributed, double xM);
[[nodiscard]] std::optional<double> shearAtKg(
    const Span& span, const std::vector<PointLoad>& points,
    const std::vector<DistributedLoad>& distributed, double xM);

[[nodiscard]] SpanReport evaluateSpan(const Span& span,
                                      const std::vector<PointLoad>& points,
                                      const std::vector<DistributedLoad>& distributed);

// ------------------------------------------------------------- two-leg bridle
struct BridleResult {
    double tensionLeftKg = 0.0;   // leg tension expressed as kg-force
    double tensionRightKg = 0.0;
    double horizontalKg = 0.0;    // inward horizontal component magnitude
};
// Load hung from two legs at angles from vertical (degrees, [0,80] each,
// not both zero-horizontal degenerate). Equilibrium:
//   TL*sin(aL) = TR*sin(aR);  TL*cos(aL)+TR*cos(aR) = mass.
// Symmetric a: T = mass/(2*cos a). nullopt on invalid input. Angles near
// horizontal explode tension — that is the point of showing it.
[[nodiscard]] std::optional<BridleResult> bridleTensions(double massKg,
                                                         double angleLeftDeg,
                                                         double angleRightDeg);
// Sling/leg length for a vertical drop at an angle from vertical.
[[nodiscard]] std::optional<double> legLengthM(double verticalDropM, double angleDeg);

} // namespace lumen::fix10
