#pragma once
// LUMEN fixture depth-19: span deflection planning (lumen::fix19).
// fix10 planned simply-supported span statics (reactions, shear,
// moment) and explicitly left "deflection" unmodelled; this layer
// plans how far such a span sags, which no earlier layer does.
//
// Declared Euler-Bernoulli arithmetic only, from caller-entered span,
// flexural rigidity EI (N*m^2 -- no material, section or truss
// catalogue is built in, so EI is whatever the caller declares),
// a central point load and a uniform load: centre deflection by
// exact superposition (both maxima sit at mid-span), end slopes,
// centre stiffness, deflection at a point under an off-centre point
// load and under uniform load, and the inverses (EI a declared
// deflection limit would need, central load a limit leaves room
// for). Shear deflection, joint slip, chord/diagonal behaviour,
// dynamics and support settlement are not modelled, and a deflection
// within a declared limit is not a claim that a real span is
// adequate, compliant or safe. No deflection limit (span/200 or
// any other) is built in: limits are caller-declared.
//
// Demo mode only: deflections and verdicts are data; nothing loads,
// suspends or powers a fixture or enables physical output. Unknown
// span, rigidity, load or limit stay unknown and are named as such,
// never counted as within limit.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix19 {

inline constexpr const char* kDeflectionDisclaimer =
    "PLANNING ESTIMATE ONLY - Euler-Bernoulli deflection from entered "
    "span/EI/loads; NOT a structural or rigging design and not a "
    "claim of adequacy, compliance or safety. Verify with a "
    "qualified rigger / structural engineer and venue data before "
    "suspending anything.";

struct DeflectionIssue {
    std::string code;   // stable machine code
    std::string detail; // human-readable, names the offending value
};

// One simply-supported span as entered. Loads are magnitudes >= 0;
// an unloaded span is data (zero deflection), not an error.
struct BeamCase {
    double spanM = 0.0;                 // > 0
    double flexuralRigidityNm2 = 0.0;   // > 0, caller-declared EI
    double centralPointLoadN = 0.0;     // >= 0, at mid-span
    double uniformLoadNPerM = 0.0;      // >= 0, over the whole span
};
[[nodiscard]] std::vector<DeflectionIssue> validateBeamCase(const BeamCase& c);
[[nodiscard]] bool isValidBeamCase(const BeamCase& c);

// Centre deflection P*L^3/(48*EI) + 5*w*L^4/(384*EI), m (downward
// positive). Exact superposition: both terms peak at mid-span.
[[nodiscard]] std::optional<double> centreDeflectionM(const BeamCase& c);
// End slope magnitude P*L^2/(16*EI) + w*L^3/(24*EI), radians.
[[nodiscard]] std::optional<double> endSlopeRad(const BeamCase& c);
// Centre point-load stiffness 48*EI/L^3, N/m.
[[nodiscard]] std::optional<double> centreStiffnessNPerM(const BeamCase& c);
// Deflection as a fraction of span (dimensionless); 0 when unloaded.
[[nodiscard]] std::optional<double> deflectionSpanFraction(const BeamCase& c);
// Span/deflection ratio (the "L/x" figure). Nullopt when deflection
// is zero: the ratio is unbounded there, refused rather than faked
// as a huge number.
[[nodiscard]] std::optional<double> spanDeflectionRatio(const BeamCase& c);

// Deflection at position xM in [0, span] under a single point load
// of loadN >= 0 at position aM in [0, span] (EI/span from the case;
// its entered loads are ignored). Zero at both supports and for a
// load sitting on a support, as the model honestly gives.
[[nodiscard]] std::optional<double> pointLoadDeflectionAtM(const BeamCase& c, double loadN,
                                                           double aM, double xM);
// Deflection under that load itself, P*a^2*b^2/(3*EI*L), b = span-a.
[[nodiscard]] std::optional<double> pointLoadDeflectionUnderLoadM(const BeamCase& c, double loadN,
                                                                  double aM);
// Deflection at xM under the case's uniform load alone,
// w*x/(24*EI) * (L^3 - 2*L*x^2 + x^3). At mid-span this equals the
// uniform term of centreDeflectionM.
[[nodiscard]] std::optional<double> uniformDeflectionAtM(const BeamCase& c, double xM);

// Inverse: EI at which centre deflection equals a declared limit
// (> 0) exactly. The entered EI is ignored (it is the unknown solved
// for). An unloaded span needs no rigidity: honest 0.
[[nodiscard]] std::optional<double> requiredFlexuralRigidityNm2(const BeamCase& c, double limitM);
// Inverse: central point load at which centre deflection equals a
// declared limit exactly, given the entered uniform load. Nullopt
// when the uniform load alone already exceeds the limit (never a
// faked negative load); exactly at the limit gives 0.
[[nodiscard]] std::optional<double> maxCentralPointLoadN(const BeamCase& c, double limitM);

// ---------------------------------------------------------------- fleet
struct DeflectionEntry {
    std::string name;
    std::optional<BeamCase> beam;    // unknown if absent
    std::optional<double> limitM;    // unknown if absent, > 0
};
enum class DeflectionVerdict { WithinLimit, ExceedsLimit, Unknown, Invalid };
[[nodiscard]] const char* toString(DeflectionVerdict v);

struct DeflectionFleetReport {
    DeflectionVerdict verdict = DeflectionVerdict::Unknown;
    std::size_t knownCount = 0; // entries with case + limit
    std::vector<std::string> unknownNames;
    std::vector<std::string> exceedsNames; // deflection > limit (boundary passes)
    std::string worstName;                 // highest deflection/limit among known
    std::optional<double> worstUtilisation; // deflection / limit, dimensionless
    std::vector<DeflectionIssue> issues;
    std::string disclaimer = kDeflectionDisclaimer;
};
// Precedence Invalid > ExceedsLimit > Unknown > WithinLimit: a known
// excess is never masked by an unknown neighbour, and an unknown
// never lets the fleet pass. Empty fleet is Unknown, not a pass. A
// present-but-invalid field is Invalid even if its partner is absent.
// Boundary: deflection exactly equal to the limit passes.
[[nodiscard]] DeflectionFleetReport
deflectionFleetReport(const std::vector<DeflectionEntry>& entries);

} // namespace lumen::fix19
