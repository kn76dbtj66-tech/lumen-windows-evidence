#pragma once
// LUMEN media22 — gravitational N-body MOCK: direct O(n^2) summation
// with Plummer softening, kick-drift-kick leapfrog integration,
// energy / momentum / virial diagnostics, binary/ring/disc presets
// and a suggest-only timestep from the closest pair. A preview toy
// only: no ephemeris, astrodynamics or physics-engine claim and no
// display/projector/LED/DMX or other physical output is driven.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::media22 {

inline constexpr bool kNBodyMockOnly = true;
std::string nbodyMockDisclaimer();

struct NBodyVec2 {
    double x = 0, y = 0;
    bool operator==(const NBodyVec2&) const = default;
};

struct NBodyBody {
    NBodyVec2 position;
    NBodyVec2 velocity;
    double mass = 1.0; // > 0
    bool operator==(const NBodyBody&) const = default;
};

struct NBodyConfig {
    double gravitationalConstant = 1.0; // G, (0, 100]
    double softening = 0.01;            // Plummer epsilon, [0, 10]
    double timeStep = 0.001;            // dt, (0, 1]
    std::size_t maxBodies = 1024;       // 2..1024 (direct summation)
};

struct NBodyDiagnostics {
    double kineticEnergy = 0;
    double potentialEnergy = 0;   // softened, <= 0 for >= 2 bodies
    double totalEnergy = 0;
    double angularMomentum = 0;   // about the origin, z-component
    NBodyVec2 linearMomentum;
    NBodyVec2 centerOfMass;
    NBodyVec2 centerOfMassVelocity;
    double totalMass = 0;
    double virialRatio = 0;       // 2K / |U| (0 when U == 0)
    double minPairDistance = 0;   // 0 when fewer than 2 bodies
    double maxSpeed = 0;
    double rmsRadius = 0;         // mass-weighted, about the COM
    double time = 0;
    std::uint64_t steps = 0;
    std::size_t bodies = 0;
};

struct NBodySuggestion {
    double timeStep = 0.001;
    double confidence = 0; // 0..1, heuristic
    std::string rationale;
};

class NBodySystem {
public:
    explicit NBodySystem(const NBodyConfig& config);
    [[nodiscard]] bool valid() const { return valid_; }
    [[nodiscard]] const NBodyConfig& config() const { return config_; }
    [[nodiscard]] const std::vector<NBodyBody>& bodies() const { return bodies_; }
    [[nodiscard]] double time() const { return time_; }
    [[nodiscard]] std::uint64_t steps() const { return steps_; }

    // Body management (validated, finite values, mass > 0, cap honoured).
    bool addBody(const NBodyBody& body);
    bool removeBody(std::size_t index);
    void clear();
    bool setTimeStep(double dt); // explicit caller change only

    // Presets replace the body list and reset time/steps. All return
    // false (state untouched) on invalid arguments.
    // Two equal masses on a circular orbit about their COM.
    bool loadBinaryPreset(double separation, double massEach);
    // Central mass + `count` light bodies on a ring, tangential
    // circular speed; central velocity cancels total momentum.
    bool loadRingPreset(int count, double radius, double centralMass,
                        double bodyMass);
    // Central mass + deterministic random disc (sqrt radius law),
    // tangential circular speeds.
    bool loadDiscPreset(int count, double radius, double centralMass,
                        double bodyMass, std::uint64_t seed);

    // Shift positions/velocities so COM sits at origin at rest.
    void recenter();

    // Kick-drift-kick leapfrog. False when invalid/empty or count
    // outside 1..1000000.
    bool step(int count = 1);

    [[nodiscard]] std::vector<NBodyVec2> accelerations() const;
    [[nodiscard]] NBodyDiagnostics diagnostics() const;
    [[nodiscard]] std::uint64_t checksum() const; // quantised FNV-1a

    // Virtual preview: bodies as discs (radius grows with mass) over a
    // world square of half-width `worldRadius`, amber COM cross.
    // Size clamped to 16..1024. Never sent to any output.
    [[nodiscard]] ledvideo::Frame render(int width = 160, int height = 160,
                                         double worldRadius = 2.0) const;

    // Suggest-only dt from the closest pair's dynamical / crossing
    // time. Pure advice: the configured dt is never changed here.
    [[nodiscard]] NBodySuggestion suggestTimeStep() const;

private:
    NBodyConfig config_;
    bool valid_ = false;
    std::vector<NBodyBody> bodies_;
    double time_ = 0;
    std::uint64_t steps_ = 0;
};

} // namespace lumen::media22
