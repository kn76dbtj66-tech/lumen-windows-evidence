#pragma once
// LUMEN media23 — Lorenz attractor MOCK: deterministic RK4 integration
// of the Lorenz system with a perturbed twin trajectory (finite-time
// divergence / Lyapunov-style estimate), analytic fixed points, the
// Hopf threshold rho_H and regime classification, plus a suggest-only
// timestep. A preview toy only: no weather/climate forecast claim and
// no display/projector/LED/DMX or other physical output is produced.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::media23 {

inline constexpr bool kLorenzMockOnly = true;
std::string lorenzMockDisclaimer();

struct LorenzVec3 {
    double x = 0, y = 0, z = 0;
    bool operator==(const LorenzVec3&) const = default;
};

enum class LorenzRegime {
    StableOrigin,       // rho < 1: origin attracts
    StableFixedPoints,  // 1 <= rho < rho_H: C+ / C- attract
    ChaoticCandidate,   // rho >= rho_H (classic params: strange attractor)
};

struct LorenzConfig {
    double sigma = 10.0;          // (0, 50]
    double rho = 28.0;            // [0, 200]
    double beta = 8.0 / 3.0;      // (0, 20]
    double dt = 0.005;            // (0, 0.05]
    LorenzVec3 initial{1.0, 1.0, 1.0};  // finite, |.| <= 100 each
    double twinPerturbation = 1e-6;     // [0, 1e-2], added to twin x
    int historyCapacity = 8192;         // 16..65536 recorded points
};

struct LorenzStats {
    double radius = 0;          // |state|
    double speed = 0;           // |derivative(state)|
    double meanZ = 0;           // over recorded history (current if none)
    double minZ = 0, maxZ = 0;  // over recorded history
    double twinDistance = 0;    // |state - twin|
    double lyapunovEstimate = 0;  // ln(dist/pert)/t, 0 if undefined
    std::uint64_t lobeSwitches = 0;  // sign(x) changes
    int lobe = 0;               // -1 / 0 / +1 by sign(x)
    double time = 0;
    std::uint64_t steps = 0;
};

struct LorenzSuggestion {
    double dt = 0;
    double hopfRho = 0;     // rho_H for the current sigma/beta (inf-safe)
    double confidence = 0;  // 0..1, heuristic
    std::string rationale;
};

class LorenzAttractor {
public:
    explicit LorenzAttractor(const LorenzConfig& config);
    [[nodiscard]] bool valid() const { return valid_; }
    [[nodiscard]] const LorenzConfig& config() const { return config_; }
    [[nodiscard]] LorenzVec3 state() const { return state_; }
    [[nodiscard]] LorenzVec3 twinState() const { return twin_; }
    [[nodiscard]] const std::vector<LorenzVec3>& history() const {
        return history_;
    }
    [[nodiscard]] double time() const { return time_; }
    [[nodiscard]] std::uint64_t steps() const { return steps_; }

    // Back to the configured initial state (and its perturbed twin);
    // clears time, history and lobe switches.
    void reset();

    // Explicit, validated caller changes. Suggestions never call these.
    bool setRho(double rho);
    bool setDt(double dt);
    bool setState(LorenzVec3 s);  // also re-seeds the twin from s

    // Advance n RK4 steps (n clamped to 1'000'000 per call); returns
    // the number of steps actually taken (0 when invalid).
    std::uint64_t step(std::uint64_t n = 1);

    [[nodiscard]] LorenzVec3 derivative(LorenzVec3 s) const;
    [[nodiscard]] LorenzStats stats() const;
    [[nodiscard]] LorenzRegime regime() const;
    // Origin always; C+/- appended when rho > 1.
    [[nodiscard]] std::vector<LorenzVec3> fixedPoints() const;

    // Analytic references (0 / +inf-safe values for invalid inputs).
    static double hopfRho(double sigma, double beta);
    static LorenzRegime regimeFor(double sigma, double rho, double beta);

    // Suggest-only: a dt scaled to the current speed/parameters.
    // Never applied automatically.
    [[nodiscard]] LorenzSuggestion suggestTimestep() const;

    // Virtual x-z trail preview (indigo fading to cyan, fixed points
    // marked, head white). Empty frame when invalid or size out of
    // [16, 1024]. No physical output.
    [[nodiscard]] ledvideo::Frame render(int width, int height) const;
    [[nodiscard]] std::uint64_t checksum() const;

private:
    LorenzVec3 rk4(LorenzVec3 s) const;
    void record();

    LorenzConfig config_;
    bool valid_ = false;
    LorenzVec3 state_{}, twin_{};
    std::vector<LorenzVec3> history_;
    double time_ = 0;
    std::uint64_t steps_ = 0;
    std::uint64_t lobeSwitches_ = 0;
    int lastLobe_ = 0;
};

std::string toString(LorenzRegime r);

} // namespace lumen::media23
