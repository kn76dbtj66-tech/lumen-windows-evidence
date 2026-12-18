#pragma once
// LUMEN fixture depth-20: clamp / fastener preload and friction-slip
// planning (lumen::fix20). fix10 planned span statics from entered
// ratings and fix17 the gravity torque on a tilt axis; neither plans
// the bolted joint that holds a clamp on a tube: torque -> preload,
// friction slip capacity, and the torque a declared load with a
// declared safety factor demands. This does, and nothing earlier.
//
// Declared short-form torque arithmetic only: preload F = T/(K*d)
// with caller-entered nut factor K, slip capacity mu * (total
// preload) * interfaces with caller-entered friction coefficient mu.
// No K, mu, bolt grade, tube material or safety factor is built in
// or defaulted: unknown K leaves preload unknown, unknown mu leaves
// capacity unknown, and zero friction honestly cannot hold a load
// by friction (required preload is nullopt, never a faked huge
// number). Preload scatter, relaxation/embedment, thread stripping,
// tube crushing, prying/bending of the joint and temperature are
// not modelled. Bolt stress is on the nominal shank area, labelled
// as such, not a thread stress area.
//
// Demo mode only: preloads, capacities and verdicts are data;
// nothing clamps, torques or powers a fixture or enables output.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix20 {

inline constexpr const char* kClampDisclaimer =
    "PLANNING ESTIMATE ONLY - short-form torque/preload and friction "
    "arithmetic from entered K/mu/geometry; NOT a joint design and "
    "not a claim that a real clamp holds or is safe. Use the clamp "
    "manufacturer's ratings and a qualified rigger.";

struct ClampIssue {
    std::string code;
    std::string detail;
};

// One clamped joint as entered. nutFactorK / frictionCoeff absent =
// unknown, never defaulted. Domains are declared planning bounds,
// not material data: K in (0, 2], mu in [0, 2].
struct ClampCase {
    double boltDiameterM = 0.0;              // > 0, nominal
    double torqueNm = 0.0;                   // >= 0, per bolt (0 = honestly no preload)
    std::optional<double> nutFactorK;        // (0, 2] if present
    std::optional<double> frictionCoeff;     // [0, 2] if present
    int boltCount = 1;                       // >= 1
    int frictionInterfaces = 1;              // >= 1
};
[[nodiscard]] std::vector<ClampIssue> validateClampCase(const ClampCase& c);
[[nodiscard]] bool isValidClampCase(const ClampCase& c);

// Preload per bolt T/(K*d), N; nullopt when K unknown. Zero torque
// is honestly 0. Total normal force over all bolts, N.
[[nodiscard]] std::optional<double> preloadPerBoltN(const ClampCase& c);
[[nodiscard]] std::optional<double> totalNormalForceN(const ClampCase& c);
// Friction slip capacity mu * totalNormal * interfaces, N; nullopt
// when K or mu unknown. Zero mu or zero torque is honestly 0.
[[nodiscard]] std::optional<double> slipCapacityN(const ClampCase& c);
// Nominal bolt stress preload / (pi*d^2/4), Pa (shank area, not
// thread stress area). Nullopt when K unknown.
[[nodiscard]] std::optional<double> nominalBoltStressPa(const ClampCase& c);
// Mean contact pressure totalNormal / entered contact area, Pa.
// Area must be > 0. Nullopt when K unknown.
[[nodiscard]] std::optional<double> contactPressurePa(const ClampCase& c,
                                                      double contactAreaM2);

// Load side. Load >= 0; safety factor is caller-declared and must
// be >= 1 (below 1 is refused: it is not a safety factor).
// Required preload per bolt so capacity meets load*factor, N:
// nullopt when mu unknown or zero (friction cannot hold it).
[[nodiscard]] std::optional<double> requiredPreloadPerBoltN(const ClampCase& c,
                                                            double loadN,
                                                            double safetyFactor);
// Torque per bolt that preload demands, K*d*F, N*m: nullopt when
// K or mu unknown or mu zero.
[[nodiscard]] std::optional<double> requiredTorqueNm(const ClampCase& c, double loadN,
                                                     double safetyFactor);
// Utilisation load*factor / capacity (1 = exactly at capacity).
// Nullopt when capacity unknown, or capacity 0 with a real factored
// load (unbounded, never faked); 0 load on 0 capacity is honestly 0.
[[nodiscard]] std::optional<double> utilisation(const ClampCase& c, double loadN,
                                                double safetyFactor);
// Signed margin capacity - load*factor, N (negative = slips under
// the factored load). Nullopt when capacity unknown.
[[nodiscard]] std::optional<double> slipMarginN(const ClampCase& c, double loadN,
                                                double safetyFactor);

// ---------------------------------------------------------------- fleet
struct ClampEntry {
    std::string name;
    std::optional<ClampCase> clamp;       // unknown if absent
    std::optional<double> loadN;          // unknown if absent, >= 0
    std::optional<double> safetyFactor;   // unknown if absent, >= 1
};
enum class ClampVerdict { WithinCapacity, ExceedsCapacity, Unknown, Invalid };
[[nodiscard]] const char* toString(ClampVerdict v);

struct ClampFleetReport {
    ClampVerdict verdict = ClampVerdict::Unknown;
    std::size_t knownCount = 0; // entries fully known incl. K and mu
    std::vector<std::string> unknownNames;
    std::vector<std::string> exceedsNames; // margin < 0 (boundary passes)
    std::string worstName;                 // smallest margin among known
    std::optional<double> worstMarginN;
    std::vector<ClampIssue> issues;
    std::string disclaimer = kClampDisclaimer;
};
// Precedence Invalid > ExceedsCapacity > Unknown > WithinCapacity.
// An entry whose K or mu is unknown is Unknown, never counted as
// holding; a known slip is never masked by an unknown neighbour;
// empty fleet is Unknown. Present-but-invalid is Invalid even if a
// partner field is absent. Boundary: margin exactly 0 passes.
[[nodiscard]] ClampFleetReport clampFleetReport(const std::vector<ClampEntry>& entries);

} // namespace lumen::fix20
