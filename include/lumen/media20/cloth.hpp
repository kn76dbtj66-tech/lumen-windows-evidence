#pragma once
// LUMEN media20 — Verlet cloth MOCK: a deterministic spring-constraint
// grid (structural / shear / bend) with pins, gravity, mock wind and
// sphere-collider push-out, strain/energy diagnostics and a
// suggest-only iteration-count choice. A preview toy for virtual
// drapes/banners only: it makes no physical-fabric claim and drives
// no motor, display/projector/LED/DMX or other physical output.
#include <cstddef>
#include <string>
#include <vector>

namespace lumen::media20 {

inline constexpr bool kClothMockOnly = true;
std::string clothMockDisclaimer();

struct ClothVec3 {
    double x = 0, y = 0, z = 0;
    bool operator==(const ClothVec3&) const = default;
};
struct ClothSphere {
    ClothVec3 center{};
    double radius = 0;
};

struct ClothConfig {
    int nx = 11;              // particles across (x), 2..128
    int ny = 11;              // particles down (y), 2..128, nx*ny <= 16384
    double spacing = 0.1;     // metres between neighbours, > 0
    ClothVec3 origin{0, 0, 0};  // top-left particle; grid hangs in -y
    ClothVec3 gravity{0, -9.81, 0};
    double damping = 0.01;    // velocity retention loss per step, [0,1)
    double stiffness = 1.0;   // constraint correction factor, (0,1]
    bool shearConstraints = true;
    bool bendConstraints = true;
    bool pinTopRow = true;
};

enum class ClothConstraintKind { Structural, Shear, Bend };
struct ClothConstraint {
    std::size_t a = 0, b = 0;
    double restLength = 0;
    ClothConstraintKind kind = ClothConstraintKind::Structural;
};

struct ClothStrainStats {
    double meanAbsStrain = 0;   // |len-rest|/rest over structural links
    double maxAbsStrain = 0;
    double maxStretch = 1.0;    // max len/rest over structural links
    std::size_t structuralCount = 0;
};

class ClothSim {
public:
    explicit ClothSim(const ClothConfig& config);
    bool valid() const { return valid_; }
    const ClothConfig& config() const { return config_; }
    std::size_t particleCount() const { return pos_.size(); }
    std::size_t index(int ix, int iy) const {
        return static_cast<std::size_t>(iy) * static_cast<std::size_t>(config_.nx) +
               static_cast<std::size_t>(ix);
    }
    const std::vector<ClothVec3>& positions() const { return pos_; }
    const std::vector<ClothConstraint>& constraints() const { return cons_; }
    bool pinned(std::size_t i) const;
    void setPinned(std::size_t i, bool pin);
    void setVelocity(ClothVec3 v);          // uniform initial velocity
    void displace(std::size_t i, ClothVec3 delta);  // move pos+prev
    void reset();

    // One fixed step: Verlet integrate, then `iterations` relaxation
    // passes (clamped 1..64) interleaved with collider push-out.
    // dt <= 0 or non-finite is a no-op. Wind is a mock acceleration.
    void step(double dt, int iterations = 8, ClothVec3 wind = {},
              const std::vector<ClothSphere>& colliders = {});

    ClothVec3 centerOfMass() const;
    ClothVec3 velocityOf(std::size_t i) const;  // (pos-prev)/lastDt
    double kineticEnergyApprox() const;   // unit mass per particle
    double potentialEnergyApprox() const; // -sum m * g . pos
    ClothStrainStats strainStats() const;
    std::size_t stepsTaken() const { return steps_; }

private:
    ClothConfig config_;
    bool valid_ = false;
    std::vector<ClothVec3> pos_, prev_, initial_;
    std::vector<char> pinned_;
    std::vector<ClothConstraint> cons_;
    double lastDt_ = 0;
    std::size_t steps_ = 0;
};

struct ClothIterationSuggestion {
    int suggestedIterations = 8;
    std::vector<int> iterationsTried;
    std::vector<double> maxStrainByIterations;  // parallel
    bool meetsTarget = false;
    bool suggestOnly = true;
    std::string disclaimer;
};
// Suggest-only: run private mock copies of the config for `steps`
// fixed steps at iteration counts {1,2,4,8,16,32} and report the
// smallest whose final max structural strain meets the target.
// The caller's sim (if any) is untouched; nothing is auto-applied.
ClothIterationSuggestion suggestClothIterations(const ClothConfig& config,
                                                double targetMaxStrain,
                                                int steps = 60,
                                                double dt = 1.0 / 60.0);

}  // namespace lumen::media20
