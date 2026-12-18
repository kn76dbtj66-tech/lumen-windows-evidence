#include "lumen/media20/fluid.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::media20 {
namespace {
double bilinear(const std::vector<double>& grid, int gw, int gh, double fx,
                double fy) {
    fx = std::clamp(fx, 0.0, static_cast<double>(gw - 1));
    fy = std::clamp(fy, 0.0, static_cast<double>(gh - 1));
    const int x0 = static_cast<int>(std::floor(fx));
    const int y0 = static_cast<int>(std::floor(fy));
    const int x1 = std::min(x0 + 1, gw - 1);
    const int y1 = std::min(y0 + 1, gh - 1);
    const double tx = fx - x0, ty = fy - y0;
    auto at = [&](int x, int y) {
        return grid[static_cast<std::size_t>(y) * static_cast<std::size_t>(gw) +
                    static_cast<std::size_t>(x)];
    };
    return (at(x0, y0) * (1 - tx) + at(x1, y0) * tx) * (1 - ty) +
           (at(x0, y1) * (1 - tx) + at(x1, y1) * tx) * ty;
}
}  // namespace

std::string fluidMockDisclaimer() {
    return "stable-fluid mock only: virtual MAC-grid preview, no "
           "physical-fluid claim and no fogger/fan or other physical "
           "output; suggested step is never auto-applied";
}

StableFluid::StableFluid(const FluidConfig& config) : config_(config) {
    config_.nx = std::clamp(config_.nx, 4, 256);
    config_.ny = std::clamp(config_.ny, 4, 256);
    if (config_.nx * config_.ny > 65536) config_.ny = 65536 / config_.nx;
    valid_ = std::isfinite(config_.dx) && config_.dx > 0;
    if (!std::isfinite(config_.dyeDiffusion) || config_.dyeDiffusion < 0)
        config_.dyeDiffusion = 0;
    config_.dyeDecay = std::clamp(
        std::isfinite(config_.dyeDecay) ? config_.dyeDecay : 0.0, 0.0, 1.0);
    u_.assign(static_cast<std::size_t>((config_.nx + 1) * config_.ny), 0.0);
    v_.assign(static_cast<std::size_t>(config_.nx * (config_.ny + 1)), 0.0);
    dye_.assign(static_cast<std::size_t>(config_.nx * config_.ny), 0.0);
    pressure_.assign(dye_.size(), 0.0);
}

void StableFluid::reset() {
    std::fill(u_.begin(), u_.end(), 0.0);
    std::fill(v_.begin(), v_.end(), 0.0);
    std::fill(dye_.begin(), dye_.end(), 0.0);
    std::fill(pressure_.begin(), pressure_.end(), 0.0);
    steps_ = 0;
}
void StableFluid::addDye(int ix, int iy, double amount) {
    if (ix < 0 || iy < 0 || ix >= config_.nx || iy >= config_.ny ||
        !std::isfinite(amount))
        return;
    dye_[cIdx(ix, iy)] += amount;
}
void StableFluid::addDyePuff(double x, double y, double radius,
                             double amount) {
    if (!(radius > 0) || !std::isfinite(x + y + amount)) return;
    for (int j = 0; j < config_.ny; ++j)
        for (int i = 0; i < config_.nx; ++i) {
            const double cx = (i + 0.5) * config_.dx;
            const double cy = (j + 0.5) * config_.dx;
            const double d2 = (cx - x) * (cx - x) + (cy - y) * (cy - y);
            dye_[cIdx(i, j)] +=
                amount * std::exp(-d2 / (radius * radius));
        }
}
void StableFluid::setVelocityField(
    const std::function<double(double, double)>& u,
    const std::function<double(double, double)>& v) {
    if (!u || !v) return;
    for (int j = 0; j < config_.ny; ++j)
        for (int i = 0; i <= config_.nx; ++i) {
            const double val = u(i * config_.dx, (j + 0.5) * config_.dx);
            u_[uIdx(i, j)] = std::isfinite(val) ? val : 0.0;
        }
    for (int j = 0; j <= config_.ny; ++j)
        for (int i = 0; i < config_.nx; ++i) {
            const double val = v((i + 0.5) * config_.dx, j * config_.dx);
            v_[vIdx(i, j)] = std::isfinite(val) ? val : 0.0;
        }
    enforceBoundaries();
}
void StableFluid::addForceRect(int x0, int y0, int x1, int y1, double fx,
                               double fy, double dt) {
    if (!std::isfinite(fx + fy + dt) || dt <= 0) return;
    x0 = std::clamp(x0, 0, config_.nx - 1);
    x1 = std::clamp(x1, 0, config_.nx - 1);
    y0 = std::clamp(y0, 0, config_.ny - 1);
    y1 = std::clamp(y1, 0, config_.ny - 1);
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    for (int j = y0; j <= y1; ++j)
        for (int i = x0; i <= x1; ++i) {
            u_[uIdx(i, j)] += fx * dt;
            u_[uIdx(i + 1, j)] += fx * dt;
            v_[vIdx(i, j)] += fy * dt;
            v_[vIdx(i, j + 1)] += fy * dt;
        }
    enforceBoundaries();
}
void StableFluid::enforceBoundaries() {
    for (int j = 0; j < config_.ny; ++j) {
        u_[uIdx(0, j)] = 0;
        u_[uIdx(config_.nx, j)] = 0;
    }
    for (int i = 0; i < config_.nx; ++i) {
        v_[vIdx(i, 0)] = 0;
        v_[vIdx(i, config_.ny)] = 0;
    }
}
double StableFluid::sampleU(double x, double y) const {
    // u faces sit at (i*dx, (j+0.5)*dx).
    return bilinear(u_, config_.nx + 1, config_.ny, x / config_.dx,
                    y / config_.dx - 0.5);
}
double StableFluid::sampleV(double x, double y) const {
    return bilinear(v_, config_.nx, config_.ny + 1, x / config_.dx - 0.5,
                    y / config_.dx);
}
void StableFluid::velocityAt(double x, double y, double& u, double& v) const {
    u = sampleU(x, y);
    v = sampleV(x, y);
}
double StableFluid::sampleDye(double x, double y) const {
    return bilinear(dye_, config_.nx, config_.ny, x / config_.dx - 0.5,
                    y / config_.dx - 0.5);
}

void StableFluid::step(double dt, int pressureIterations) {
    if (!valid_ || !std::isfinite(dt) || dt <= 0) return;
    const int nx = config_.nx, ny = config_.ny;
    const double dx = config_.dx;
    std::vector<double> uNew = u_, vNew = v_, dyeNew = dye_;
    // Semi-Lagrangian advection of the staggered velocity faces.
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i <= nx; ++i) {
            const double x = i * dx, y = (j + 0.5) * dx;
            double uu = 0, vv = 0;
            velocityAt(x, y, uu, vv);
            uNew[uIdx(i, j)] = sampleU(x - dt * uu, y - dt * vv);
        }
    for (int j = 0; j <= ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const double x = (i + 0.5) * dx, y = j * dx;
            double uu = 0, vv = 0;
            velocityAt(x, y, uu, vv);
            vNew[vIdx(i, j)] = sampleV(x - dt * uu, y - dt * vv);
        }
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const double x = (i + 0.5) * dx, y = (j + 0.5) * dx;
            double uu = 0, vv = 0;
            velocityAt(x, y, uu, vv);
            dyeNew[cIdx(i, j)] = sampleDye(x - dt * uu, y - dt * vv);
        }
    u_.swap(uNew);
    v_.swap(vNew);
    dye_.swap(dyeNew);
    // Explicit dye diffusion, coefficient clamped to the stable range.
    if (config_.dyeDiffusion > 0) {
        const double a = std::min(config_.dyeDiffusion * dt / (dx * dx), 0.2);
        std::vector<double> diffused = dye_;
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                const double c = dye_[cIdx(i, j)];
                const double l = dye_[cIdx(std::max(i - 1, 0), j)];
                const double r = dye_[cIdx(std::min(i + 1, nx - 1), j)];
                const double b = dye_[cIdx(i, std::max(j - 1, 0))];
                const double t = dye_[cIdx(i, std::min(j + 1, ny - 1))];
                diffused[cIdx(i, j)] = c + a * (l + r + b + t - 4.0 * c);
            }
        dye_.swap(diffused);
    }
    if (config_.dyeDecay > 0) {
        const double keep = std::max(0.0, 1.0 - config_.dyeDecay * dt);
        for (double& d : dye_) d *= keep;
    }
    enforceBoundaries();
    if (pressureIterations > 0) project(pressureIterations);
    ++steps_;
}

FluidDivergenceStats StableFluid::project(int pressureIterations) {
    pressureIterations = std::clamp(pressureIterations, 0, 2000);
    const int nx = config_.nx, ny = config_.ny;
    const double dx = config_.dx;
    std::vector<double> div(dye_.size(), 0.0);
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i)
            div[cIdx(i, j)] = (u_[uIdx(i + 1, j)] - u_[uIdx(i, j)] +
                               v_[vIdx(i, j + 1)] - v_[vIdx(i, j)]) /
                              dx;
    std::fill(pressure_.begin(), pressure_.end(), 0.0);
    std::vector<double> pNew = pressure_;
    for (int it = 0; it < pressureIterations; ++it) {
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                // Neumann boundaries: missing neighbour mirrors centre,
                // which drops it from both sides of the stencil.
                double sum = 0;
                int neighbours = 0;
                if (i > 0) { sum += pressure_[cIdx(i - 1, j)]; ++neighbours; }
                if (i + 1 < nx) { sum += pressure_[cIdx(i + 1, j)]; ++neighbours; }
                if (j > 0) { sum += pressure_[cIdx(i, j - 1)]; ++neighbours; }
                if (j + 1 < ny) { sum += pressure_[cIdx(i, j + 1)]; ++neighbours; }
                pNew[cIdx(i, j)] =
                    (sum - dx * dx * div[cIdx(i, j)]) / neighbours;
            }
        pressure_.swap(pNew);
    }
    // Subtract the pressure gradient at interior faces.
    for (int j = 0; j < ny; ++j)
        for (int i = 1; i < nx; ++i)
            u_[uIdx(i, j)] -=
                (pressure_[cIdx(i, j)] - pressure_[cIdx(i - 1, j)]) / dx;
    for (int j = 1; j < ny; ++j)
        for (int i = 0; i < nx; ++i)
            v_[vIdx(i, j)] -=
                (pressure_[cIdx(i, j)] - pressure_[cIdx(i, j - 1)]) / dx;
    enforceBoundaries();
    return divergenceStats();
}

double StableFluid::dyeAt(int ix, int iy) const {
    if (ix < 0 || iy < 0 || ix >= config_.nx || iy >= config_.ny) return 0;
    return dye_[cIdx(ix, iy)];
}
double StableFluid::uFace(int i, int j) const {
    if (i < 0 || i > config_.nx || j < 0 || j >= config_.ny) return 0;
    return u_[uIdx(i, j)];
}
double StableFluid::vFace(int i, int j) const {
    if (i < 0 || i >= config_.nx || j < 0 || j > config_.ny) return 0;
    return v_[vIdx(i, j)];
}
FluidDivergenceStats StableFluid::divergenceStats() const {
    FluidDivergenceStats s;
    double sum = 0, sq = 0;
    for (int j = 0; j < config_.ny; ++j)
        for (int i = 0; i < config_.nx; ++i) {
            const double d = (u_[uIdx(i + 1, j)] - u_[uIdx(i, j)] +
                              v_[vIdx(i, j + 1)] - v_[vIdx(i, j)]) /
                             config_.dx;
            s.maxAbs = std::max(s.maxAbs, std::abs(d));
            sum += std::abs(d);
            sq += d * d;
        }
    const double n = static_cast<double>(config_.nx * config_.ny);
    s.meanAbs = sum / n;
    s.rms = std::sqrt(sq / n);
    return s;
}
double StableFluid::totalDye() const {
    double sum = 0;
    for (double d : dye_) sum += d;
    return sum;
}
double StableFluid::maxDye() const {
    return dye_.empty() ? 0 : *std::max_element(dye_.begin(), dye_.end());
}
double StableFluid::kineticEnergy() const {
    double ke = 0;
    for (int j = 0; j < config_.ny; ++j)
        for (int i = 0; i < config_.nx; ++i) {
            const double uc = 0.5 * (u_[uIdx(i, j)] + u_[uIdx(i + 1, j)]);
            const double vc = 0.5 * (v_[vIdx(i, j)] + v_[vIdx(i, j + 1)]);
            ke += 0.5 * (uc * uc + vc * vc) * config_.dx * config_.dx;
        }
    return ke;
}
double StableFluid::maxSpeed() const {
    double best = 0;
    for (int j = 0; j < config_.ny; ++j)
        for (int i = 0; i < config_.nx; ++i) {
            const double uc = 0.5 * (u_[uIdx(i, j)] + u_[uIdx(i + 1, j)]);
            const double vc = 0.5 * (v_[vIdx(i, j)] + v_[vIdx(i, j + 1)]);
            best = std::max(best, std::sqrt(uc * uc + vc * vc));
        }
    return best;
}
double StableFluid::cfl(double dt) const {
    return maxSpeed() * dt / config_.dx;
}

FluidStepSuggestion suggestFluidStep(const FluidConfig& config,
                                     double maxSpeed) {
    FluidStepSuggestion s;
    s.disclaimer = fluidMockDisclaimer();
    const double dx = (std::isfinite(config.dx) && config.dx > 0)
                          ? config.dx
                          : 1.0;
    const double speed =
        (std::isfinite(maxSpeed) && maxSpeed > 0) ? maxSpeed : 1.0;
    s.suggestedDt = 0.9 * dx / speed;
    s.cflAtSuggestedDt = speed * s.suggestedDt / dx;
    const int grid = std::max(std::clamp(config.nx, 4, 256),
                              std::clamp(config.ny, 4, 256));
    s.suggestedPressureIterations = std::clamp(2 * grid, 40, 400);
    return s;
}

}  // namespace lumen::media20
