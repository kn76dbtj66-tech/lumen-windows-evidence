#pragma once
// LUMEN media21 — Physarum (slime-mould agent) MOCK: deterministic
// sense/rotate/move/deposit agents over a diffusing, decaying trail
// field on a toroidal virtual grid, with optional attractant ("food")
// points, coverage/entropy/coherence diagnostics and a suggest-only
// parameter choice for a target coverage. A preview toy only: no
// biological claim, no camera/sensor input and no display/projector/
// LED/DMX or other physical output is driven.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::media21 {

inline constexpr bool kPhysarumMockOnly = true;
std::string physarumMockDisclaimer();

struct PhysarumConfig {
    int width = 64;              // 8..256
    int height = 64;             // 8..256, width*height <= 65536
    int agents = 2000;           // 1..100000
    std::uint64_t seed = 1;
    double sensorAngle = 0.45;   // rad, (0, pi]
    double sensorDistance = 6.0; // cells, (0, 64]
    double turnAngle = 0.45;     // rad, (0, pi]
    double stepLength = 1.0;     // cells/step, (0, 8]
    double deposit = 5.0;        // trail added per agent-step, >= 0
    double decay = 0.08;         // fraction of trail lost per step, [0,1)
    double diffusion = 0.25;     // 3x3 blur mix per step, [0,1]
    double jitter = 0.02;        // rad of deterministic heading noise, [0,1]
};

struct PhysarumAgent {
    double x = 0, y = 0;       // cell coordinates, toroidal
    double heading = 0;        // rad
    bool operator==(const PhysarumAgent&) const = default;
};

struct PhysarumFood {
    double x = 0, y = 0;       // cell coordinates
    double radius = 4.0;       // cells, > 0
    double strength = 20.0;    // sensed bonus at the centre
};

struct PhysarumStats {
    double totalTrail = 0;
    double maxTrail = 0;
    double meanTrail = 0;
    double coverage = 0;       // fraction of cells above threshold
    double entropy = 0;        // normalised histogram entropy, 0..1
    double coherence = 0;      // heading resultant length, 0..1
    double centroidX = 0, centroidY = 0; // trail-weighted, cell coords
    std::uint64_t steps = 0;
};

struct PhysarumSuggestion {
    double sensorAngle = 0.45;
    double sensorDistance = 6.0;
    double decay = 0.08;
    double deposit = 5.0;
    double confidence = 0;     // 0..1, heuristic
    std::string rationale;
};

class Physarum {
public:
    explicit Physarum(const PhysarumConfig& config);
    [[nodiscard]] bool valid() const { return valid_; }
    [[nodiscard]] const PhysarumConfig& config() const { return config_; }
    [[nodiscard]] const std::vector<PhysarumAgent>& agents() const { return agents_; }
    [[nodiscard]] const std::vector<double>& trail() const { return trail_; }
    [[nodiscard]] const std::vector<PhysarumFood>& food() const { return food_; }
    [[nodiscard]] std::uint64_t steps() const { return steps_; }

    // Re-seed agents uniformly (deterministic for a given seed) and
    // clear the trail. Food points are kept.
    void reset(std::uint64_t seed);
    void reset() { reset(config_.seed); }
    // Seed agents on a ring / filled disc instead of uniformly.
    void seedRing(double cx, double cy, double radius);
    void seedDisc(double cx, double cy, double radius);

    bool addFood(const PhysarumFood& food); // false if invalid
    void clearFood() { food_.clear(); }
    // Direct trail deposit (Gaussian puff), toroidal wrap.
    void addTrailPuff(double cx, double cy, double radius, double amount);

    void step(int count = 1); // no-op when invalid or count <= 0

    [[nodiscard]] double trailAt(int x, int y) const; // wraps; 0 if invalid
    [[nodiscard]] double sampleTrail(double x, double y) const; // bilinear, wraps
    [[nodiscard]] PhysarumStats stats(double coverageThreshold = 1.0) const;
    [[nodiscard]] std::uint64_t trailChecksum() const; // quantised FNV-1a

    // Virtual preview frame: trail mapped through a dark->cyan->white
    // ramp, food points marked amber. Never sent to any output.
    [[nodiscard]] ledvideo::Frame render(double exposure = 1.0) const;

    // Suggest-only parameters nudging coverage toward `target` (0..1).
    // Pure advice: nothing is applied to this simulation.
    [[nodiscard]] PhysarumSuggestion suggestForCoverage(double target) const;

private:
    PhysarumConfig config_;
    bool valid_ = false;
    std::vector<PhysarumAgent> agents_;
    std::vector<double> trail_;
    std::vector<PhysarumFood> food_;
    std::uint64_t rngState_ = 1;
    std::uint64_t steps_ = 0;
    double nextUnit(); // deterministic splitmix64, [0,1)
    double sense(double x, double y, double heading) const;
};

} // namespace lumen::media21
