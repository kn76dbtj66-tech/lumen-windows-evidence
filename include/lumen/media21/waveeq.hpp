#pragma once
// LUMEN media21 — 2D wave-equation ripple-tank MOCK: leapfrog
// integration of u_tt = c^2 laplacian(u) on a virtual grid with
// damping, reflecting / fixed / absorbing (sponge) boundaries,
// obstacle masks, point probes, energy diagnostics and a suggest-only
// CFL-safe step / wave-speed choice. Distinct from media20's MAC-grid
// fluid: this is the scalar wave equation. No audio, transducer,
// display/projector/LED/DMX or other physical output is driven.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::media21 {

inline constexpr bool kWaveEqMockOnly = true;
std::string waveEqMockDisclaimer();

enum class WaveBoundary { Reflect, Fixed, Absorb };

struct WaveConfig {
    int nx = 64;               // 4..256
    int ny = 64;               // 4..256, nx*ny <= 65536
    double dx = 1.0;           // cell size, > 0
    double waveSpeed = 8.0;    // cells per second (in dx units), > 0
    double damping = 0.05;     // 1/s velocity damping, >= 0
    WaveBoundary boundary = WaveBoundary::Reflect;
};

// Largest stable leapfrog step: dt <= dx / (c * sqrt(2)) in 2D.
// Returns 0 for non-positive / non-finite inputs.
double waveCflLimit(double waveSpeed, double dx);
bool waveStepStable(double waveSpeed, double dx, double dt);

struct WaveStats {
    double maxAbs = 0;
    double rms = 0;
    double mean = 0;
    double kinetic = 0;        // sum of ((u-uPrev)/dt)^2 / 2, last step
    double potential = 0;      // c^2/2 * sum |grad u|^2 (discrete)
    double energy = 0;         // kinetic + potential
    std::uint64_t steps = 0;
    double time = 0;           // simulated seconds
};

struct WaveSuggestion {
    double dt = 0;             // CFL-safe step at the safety factor
    double waveSpeed = 0;      // speed crossing the tank in target time
    double confidence = 0;     // 0..1
    std::string rationale;
};

class WaveTank {
public:
    explicit WaveTank(const WaveConfig& config);
    [[nodiscard]] bool valid() const { return valid_; }
    [[nodiscard]] const WaveConfig& config() const { return config_; }
    [[nodiscard]] std::uint64_t steps() const { return steps_; }
    [[nodiscard]] double time() const { return time_; }
    [[nodiscard]] double lastDt() const { return lastDt_; }

    void reset(); // flat surface, obstacles kept
    // Gaussian displacement drop (also seeds uPrev so it starts at rest).
    void drop(double cx, double cy, double radius, double amplitude);
    // Instantaneous velocity impulse over a Gaussian footprint.
    void impulse(double cx, double cy, double radius, double velocity);
    // Continuous sinusoidal source applied on each step while enabled.
    void setSource(double cx, double cy, double frequencyHz, double amplitude);
    void clearSource() { srcAmp_ = 0; }

    void addObstacleRect(int x0, int y0, int x1, int y1); // inclusive, clipped
    void addObstacleDisc(double cx, double cy, double radius);
    void clearObstacles();
    [[nodiscard]] bool obstacleAt(int x, int y) const;
    [[nodiscard]] std::size_t obstacleCount() const;

    // Advance one leapfrog step. Returns false (state untouched) when
    // invalid or dt violates the CFL limit / is non-positive.
    bool step(double dt);
    // Advance with the suggested CFL-safe step (safety factor 0.9).
    bool stepStable();
    int stepStable(int count); // returns steps actually taken

    [[nodiscard]] double heightAt(int x, int y) const; // 0 outside/obstacle
    [[nodiscard]] double sampleHeight(double x, double y) const; // bilinear
    [[nodiscard]] const std::vector<double>& heights() const { return u_; }
    [[nodiscard]] WaveStats stats() const;

    // Diverging blue-white-red virtual preview frame. Never output.
    [[nodiscard]] ledvideo::Frame render(double scale = 1.0) const;

    // Suggest-only: CFL-safe dt, and the wave speed that would cross
    // the longer tank axis in `crossingSeconds`. Nothing is applied.
    [[nodiscard]] WaveSuggestion suggest(double crossingSeconds = 2.0,
                                         double safety = 0.9) const;

private:
    WaveConfig config_;
    bool valid_ = false;
    std::vector<double> u_, uPrev_, uNext_;
    std::vector<char> obstacle_;
    std::uint64_t steps_ = 0;
    double time_ = 0, lastDt_ = 0;
    double srcX_ = 0, srcY_ = 0, srcFreq_ = 0, srcAmp_ = 0;
    [[nodiscard]] std::size_t idx(int x, int y) const {
        return std::size_t(y) * std::size_t(config_.nx) + std::size_t(x);
    }
    [[nodiscard]] double neighbour(int x, int y, double centre) const;
};

std::string toString(WaveBoundary b);

} // namespace lumen::media21
