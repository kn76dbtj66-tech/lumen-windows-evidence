#pragma once
// LUMEN fixture depth-19: secondary-retention drop-arrest planning
// (lumen::fix19). fix10 planned simply-supported span statics and
// explicitly left "secondary safety" unmodelled; this layer plans the
// drop a secondary retention (safety cable / lanyard, as entered by
// the caller) would have to arrest, which no earlier layer does.
//
// Declared work-energy arithmetic only, from caller-entered mass,
// free-drop height before the retention engages, arrest distance
// (elongation / travel over which the load is brought to rest) and
// gravity: weight, kinetic energy and speed at engagement, the
// distance-averaged arrest force F = m*g*(h+d)/d (gravity keeps doing
// work during the arrest, so even a zero-height drop averages one
// weight), the peak force under a declared linear-spring model
// (exactly twice that average), dynamic factors, and the inverses
// (arrest distance / drop height a declared force limit would need).
// No cable, rating, force limit, drop allowance or regulation is
// built in: limits are caller-declared, and a force within a declared
// limit is not a claim that a real retention is adequate, compliant
// or safe. Connector slip, anchor movement, load rotation, cable
// construction and rate effects are not modelled.
//
// Demo mode only: forces, energies and verdicts are data; nothing
// suspends, drops, catches or powers a fixture or enables physical
// output. Unknown mass, drop, arrest distance or limit stay unknown
// and are named as such, never counted as within limit.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix19 {

inline constexpr const char* kRetentionDisclaimer =
    "PLANNING ESTIMATE ONLY - work-energy arithmetic from entered "
    "mass/drop/arrest distance; NOT a secondary-retention design and "
    "not a claim of adequacy, compliance or safety. Follow the "
    "fixture/retention manufacturers' instructions and a qualified "
    "rigger before suspending anything.";

struct RetentionIssue {
    std::string code;   // stable machine code
    std::string detail; // human-readable, names the offending value
};

// One drop-arrest case as entered. gravityMps2 defaults to the
// conventional standard gravity (9.80665 m/s^2, a defined constant,
// not a policy); the caller may enter another value.
struct RetentionCase {
    double massKg = 0.0;          // > 0
    double dropHeightM = 0.0;     // >= 0, free fall before engagement
    double arrestDistanceM = 0.0; // > 0, travel while coming to rest
    double gravityMps2 = 9.80665; // > 0
};
[[nodiscard]] std::vector<RetentionIssue> validateRetentionCase(const RetentionCase& c);
[[nodiscard]] bool isValidRetentionCase(const RetentionCase& c);

// Weight m*g, N.
[[nodiscard]] std::optional<double> weightN(const RetentionCase& c);
// Kinetic energy at engagement m*g*h, J (air resistance ignored, as
// declared). Zero drop is honestly 0 J.
[[nodiscard]] std::optional<double> dropEnergyJ(const RetentionCase& c);
// Speed at engagement sqrt(2*g*h), m/s.
[[nodiscard]] std::optional<double> speedAtEngagementMps(const RetentionCase& c);
// Distance-averaged arrest force m*g*(h+d)/d, N. Always >= weight,
// with equality only at zero drop height.
[[nodiscard]] std::optional<double> averageArrestForceN(const RetentionCase& c);
// Peak arrest force under the declared linear-spring model (force
// rising linearly from 0 over the arrest distance): 2*m*g*(h+d)/d.
// A model figure, not a measured or guaranteed peak.
[[nodiscard]] std::optional<double> linearSpringPeakForceN(const RetentionCase& c);
// Average / peak force as a multiple of weight (dimensionless).
[[nodiscard]] std::optional<double> averageDynamicFactor(const RetentionCase& c);
[[nodiscard]] std::optional<double> peakDynamicFactor(const RetentionCase& c);

// Arrest distance at which the average force equals a declared limit
// exactly: d = m*g*h / (limit - m*g). Nullopt when the limit is at or
// below weight and h > 0 (no finite distance suffices -- the average
// only approaches weight), and when limit < weight even at h = 0.
// At h = 0 with limit >= weight the honest minimum is 0.
[[nodiscard]] std::optional<double> requiredArrestDistanceM(const RetentionCase& c,
                                                            double forceLimitN);
// Drop height at which the average force equals a declared limit
// exactly: h = d*(limit/(m*g) - 1). Nullopt when limit < weight
// (even a zero drop would exceed it); limit == weight gives h = 0.
// The entered dropHeightM is ignored (it is the unknown solved for).
[[nodiscard]] std::optional<double> maxDropHeightM(const RetentionCase& c, double forceLimitN);
// Mass at which the average force equals a declared limit exactly.
// The entered massKg is ignored (it is the unknown solved for).
[[nodiscard]] std::optional<double> maxMassKg(const RetentionCase& c, double forceLimitN);

// ---------------------------------------------------------------- fleet
struct RetentionEntry {
    std::string name;
    std::optional<RetentionCase> drop;      // unknown if absent
    std::optional<double> forceLimitN;      // unknown if absent, > 0
};
enum class RetentionVerdict { WithinLimit, ExceedsLimit, Unknown, Invalid };
[[nodiscard]] const char* toString(RetentionVerdict v);

struct RetentionFleetReport {
    RetentionVerdict verdict = RetentionVerdict::Unknown;
    std::size_t knownCount = 0; // entries with case + limit
    std::vector<std::string> unknownNames;
    std::vector<std::string> exceedsNames; // avg force > limit (boundary passes)
    std::string worstName;                 // highest avg-force/limit among known
    std::optional<double> worstUtilisation; // avg force / limit, dimensionless
    std::vector<RetentionIssue> issues;
    std::string disclaimer = kRetentionDisclaimer;
};
// Precedence Invalid > ExceedsLimit > Unknown > WithinLimit: a known
// excess is never masked by an unknown neighbour, and an unknown
// never lets the fleet pass. Empty fleet is Unknown, not a pass. A
// present-but-invalid field is Invalid even if its partner is absent.
// Boundary: average force exactly equal to the limit passes.
[[nodiscard]] RetentionFleetReport retentionFleetReport(const std::vector<RetentionEntry>& entries);

} // namespace lumen::fix19
