#pragma once
// LUMEN media20 — stable-fluids smoke MOCK on a staggered MAC grid:
// semi-Lagrangian advection of velocity and dye, optional explicit
// dye diffusion, and a Jacobi pressure projection that drives the
// discrete divergence toward zero. Diagnostics (divergence, kinetic
// energy, dye mass, CFL) plus a suggest-only step/iteration choice.
// A virtual preview effect only: no physical-fluid claim and no
// fogger, fan, display/projector/LED/DMX or other physical output.
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace lumen::media20 {

inline constexpr bool kFluidMockOnly = true;
std::string fluidMockDisclaimer();

struct FluidConfig {
    int nx = 32;            // cells across, 4..256
    int ny = 32;            // cells up, 4..256, nx*ny <= 65536
    double dx = 1.0;        // cell size, > 0
    double dyeDiffusion = 0.0;  // explicit coefficient, clamped stable
    double dyeDecay = 0.0;      // fraction of dye lost per second, [0,1]
};

struct FluidDivergenceStats {
    double maxAbs = 0;
    double meanAbs = 0;
    double rms = 0;
};

class StableFluid {
public:
    explicit StableFluid(const FluidConfig& config);
    bool valid() const { return valid_; }
    const FluidConfig& config() const { return config_; }
    int nx() const { return config_.nx; }
    int ny() const { return config_.ny; }

    void reset();
    // Cell-indexed dye injection (out-of-range is ignored).
    void addDye(int ix, int iy, double amount);
    // Gaussian dye puff centred at domain coordinates (x, y).
    void addDyePuff(double x, double y, double radius, double amount);
    // Set cell-centred velocity from an analytic field u(x,y), v(x,y)
    // sampled onto the staggered faces (boundary faces forced to 0).
    void setVelocityField(const std::function<double(double, double)>& u,
                          const std::function<double(double, double)>& v);
    // Add a uniform mock body force over a cell rectangle (inclusive).
    void addForceRect(int x0, int y0, int x1, int y1, double fx, double fy,
                      double dt);

    // One step: advect velocity + dye, diffuse/decay dye, project.
    // pressureIterations clamped to [0, 2000]; 0 skips projection.
    // dt <= 0 or non-finite is a no-op.
    void step(double dt, int pressureIterations = 60);
    // Projection alone (also used by step); returns divergence after.
    FluidDivergenceStats project(int pressureIterations);

    double dyeAt(int ix, int iy) const;             // 0 out of range
    double uFace(int i, int j) const;  // i in [0,nx], j in [0,ny)
    double vFace(int i, int j) const;  // i in [0,nx), j in [0,ny]
    // Bilinear cell-centred velocity at domain coordinates.
    void velocityAt(double x, double y, double& u, double& v) const;
    double sampleDye(double x, double y) const;

    FluidDivergenceStats divergenceStats() const;
    double totalDye() const;
    double maxDye() const;
    double kineticEnergy() const;  // 0.5 * sum |u_cell|^2 * dx^2
    double maxSpeed() const;       // max cell-centred speed
    double cfl(double dt) const;   // maxSpeed * dt / dx
    std::size_t stepsTaken() const { return steps_; }

private:
    FluidConfig config_;
    bool valid_ = false;
    std::vector<double> u_, v_, dye_, pressure_;
    std::size_t steps_ = 0;
    std::size_t uIdx(int i, int j) const {
        return static_cast<std::size_t>(j) *
                   static_cast<std::size_t>(config_.nx + 1) +
               static_cast<std::size_t>(i);
    }
    std::size_t vIdx(int i, int j) const {
        return static_cast<std::size_t>(j) *
                   static_cast<std::size_t>(config_.nx) +
               static_cast<std::size_t>(i);
    }
    std::size_t cIdx(int i, int j) const {
        return static_cast<std::size_t>(j) *
                   static_cast<std::size_t>(config_.nx) +
               static_cast<std::size_t>(i);
    }
    double sampleU(double x, double y) const;
    double sampleV(double x, double y) const;
    void enforceBoundaries();
};

struct FluidStepSuggestion {
    double suggestedDt = 0;
    int suggestedPressureIterations = 60;
    double cflAtSuggestedDt = 0;
    bool suggestOnly = true;
    std::string disclaimer;
};
// Suggest-only: dt from a CFL target of 0.9 at the given speed, and a
// Jacobi iteration count scaled with grid size. Never auto-applied.
FluidStepSuggestion suggestFluidStep(const FluidConfig& config,
                                     double maxSpeed);

}  // namespace lumen::media20
